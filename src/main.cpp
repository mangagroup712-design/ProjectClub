// ProjectClub - Windows native audio-reactive laser show
// C++17 / Win32 / Direct3D11 / HLSL / WASAPI loopback
// Double-click the exe: it captures the default playback device (no dialog)
// and goes borderless-fullscreen on the non-primary display (the projector).
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi.h>
#include <mmdeviceapi.h>
#include <commctrl.h>
#include <audioclient.h>
#include <endpointvolume.h>
#include <shellapi.h>
#include <cmath>
#include <cstdint>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <deque>
#include <algorithm>
#include <mutex>
#include <thread>
#include <atomic>
#include <chrono>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shell32.lib")

static const double PI = 3.14159265358979323846;
static float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
static float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static float frand() { return (float)rand() / (float)RAND_MAX; }

// ---------------------------------------------------------------- logging
static std::string g_logPath;
static FILE* g_logFile = nullptr;
static std::mutex g_logMutex; // main / audio / device-notify threads all log
static void logf_(const char* fmt, ...) {
    std::lock_guard<std::mutex> lock(g_logMutex);
    char buf[1024];
    static auto t0 = std::chrono::steady_clock::now();
    double el = std::chrono::duration<double>(
        std::chrono::steady_clock::now() - t0).count();
    int pre = snprintf(buf, sizeof(buf), "[%8.2fs] ", el);
    va_list ap; va_start(ap, fmt);
    vsnprintf(buf + pre, sizeof(buf) - pre, fmt, ap);
    va_end(ap);
    OutputDebugStringA(buf);
    OutputDebugStringA("\n");
    if (!g_logFile && !g_logPath.empty()) g_logFile = fopen(g_logPath.c_str(), "a");
    if (g_logFile) { fprintf(g_logFile, "%s\n", buf); fflush(g_logFile); }
}
static void initLogPath() {
    char path[MAX_PATH] = {0};
    GetModuleFileNameA(nullptr, path, MAX_PATH);
    std::string p = path;
    size_t pos = p.find_last_of("\\/");
    g_logPath = (pos == std::string::npos ? std::string("projectclub.log")
                                         : p.substr(0, pos + 1) + "projectclub.log");
    // cap log growth across long runs: start fresh past ~1 MB
    FILE* f = fopen(g_logPath.c_str(), "rb");
    if (f) {
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fclose(f);
        if (sz > 1024 * 1024) { FILE* w = fopen(g_logPath.c_str(), "w"); if (w) fclose(w); }
    }
}

// ---------------------------------------------------------------- audio ring
static const int RING_SIZE = 32768;
static float g_ring[RING_SIZE] = {0};
static std::atomic<uint64_t> g_ringWrite{0};
static std::atomic<bool> g_audioOk{false};
static std::atomic<bool> g_quit{false};
static std::atomic<bool> g_demoActive{false};
static std::atomic<int> g_sampleRate{48000};

static void ringPush(const float* samples, int n) {
    uint64_t w = g_ringWrite.load(std::memory_order_relaxed);
    for (int i = 0; i < n; i++) g_ring[(w + i) & (RING_SIZE - 1)] = samples[i];
    g_ringWrite.store(w + n, std::memory_order_release);
}
// copy latest n samples (oldest..newest); returns RMS
static float ringSnapshot(float* out, int n) {
    // Writer (audio thread) may lap the reader if it bursts after a stall;
    // detect a torn copy and retry once with the freshest window.
    for (int attempt = 0; attempt < 2; attempt++) {
        uint64_t w = g_ringWrite.load(std::memory_order_acquire);
        double sum = 0;
        for (int i = 0; i < n; i++) {
            uint64_t idx = w - (uint64_t)(n - i);
            float s = (w >= (uint64_t)n) ? g_ring[idx & (RING_SIZE - 1)] : 0.0f;
            out[i] = s; sum += (double)s * s;
        }
        uint64_t w2 = g_ringWrite.load(std::memory_order_acquire);
        if (w2 - w < (uint64_t)(RING_SIZE - n)) return (float)sqrt(sum / n);
    }
    double sum = 0;
    for (int i = 0; i < n; i++) sum += (double)out[i] * out[i];
    return (float)sqrt(sum / n);
}

// ---------------------------------------------------------------- WASAPI loopback
// v16 bug fixes (user report 2026-12-20):
//  1) Switching the Windows output device after launch killed capture:
//     the session stayed bound to the device that was default at start.
//     Now an IMMNotificationClient flags default-device changes (plus a
//     1 s poll comparing the current default device ID as a fallback),
//     the session ends immediately and reconnects to the new default.
//  2) Bars shrank when the Windows volume was low: loopback captures
//     post-endpoint-volume audio. We read the master volume scalar via
//     IAudioEndpointVolume and divide it back out (capped), so the
//     analysis sees source level regardless of the Windows slider.
//     Track-internal dynamics are untouched (constant gain per slider
//     position); true digital silence stays zero after compensation.
static std::atomic<bool> g_deviceChanged{false};
static std::atomic<float> g_endpointVol{1.0f};   // Windows master scalar 0..1
static std::atomic<bool> g_endpointMute{false};
static std::atomic<float> g_volCompGain{1.0f};   // gain applied to capture
static std::atomic<float> g_preCompRms{0.0f};    // packet RMS before comp
static std::mutex g_devIdMutex;
static std::wstring g_currentDeviceId;
static const float VOL_COMP_FLOOR = 0.04f; // below 4% slider: stop boosting
static const float VOL_COMP_CAP = 25.0f;   // max +28 dB of compensation

static float volCompTarget(float scalar, bool mute) {
    if (mute) return 1.0f; // muted loopback is digital zero; nothing to save
    return clampf(1.0f / std::max(scalar, VOL_COMP_FLOOR), 1.0f, VOL_COMP_CAP);
}
static bool isCurrentDevice(LPCWSTR id) {
    if (!id) return false;
    std::lock_guard<std::mutex> lock(g_devIdMutex);
    return !g_currentDeviceId.empty() && g_currentDeviceId == id;
}

class DeviceNotify : public IMMNotificationClient {
    LONG ref_ = 1;
public:
    ULONG STDMETHODCALLTYPE AddRef() override {
        return (ULONG)InterlockedIncrement(&ref_);
    }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG r = InterlockedDecrement(&ref_);
        if (r == 0) delete this;
        return (ULONG)r;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IMMNotificationClient)) {
            *ppv = static_cast<IMMNotificationClient*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow, ERole role,
                                                     LPCWSTR id) override {
        if (flow == eRender && (role == eConsole || role == eMultimedia)) {
            logf_("default output device changed (role=%d) -> reconnecting",
                  (int)role);
            g_deviceChanged.store(true);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR id,
                                                   DWORD newState) override {
        if (newState != DEVICE_STATE_ACTIVE && isCurrentDevice(id)) {
            logf_("current output device state -> %lu (gone/disabled) "
                  "-> reconnecting", newState);
            g_deviceChanged.store(true);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR id) override {
        if (isCurrentDevice(id)) {
            logf_("current output device removed -> reconnecting");
            g_deviceChanged.store(true);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR,
                                                     const PROPERTYKEY) override {
        return S_OK;
    }
};

enum WasapiResult { WS_RAN, WS_DEVICE_CHANGED, WS_INIT_FAILED };
static WasapiResult wasapiSession(IMMDeviceEnumerator* en) {
    g_deviceChanged.store(false); // this session picks the current default
    IMMDevice* dev = nullptr;
    IAudioClient* client = nullptr;
    IAudioCaptureClient* capture = nullptr;
    IAudioEndpointVolume* epVol = nullptr;
    WAVEFORMATEX* fmt = nullptr;
    auto cleanup = [&]() {
        if (fmt) CoTaskMemFree(fmt);
        if (capture) capture->Release();
        if (client) { client->Stop(); client->Release(); }
        if (epVol) epVol->Release();
        if (dev) dev->Release();
    };
    HRESULT hr = en->GetDefaultAudioEndpoint(eRender, eConsole, &dev);
    if (FAILED(hr)) { logf_("GetDefaultAudioEndpoint failed 0x%08lx", hr); cleanup(); return WS_INIT_FAILED; }
    {
        LPWSTR id = nullptr;
        if (SUCCEEDED(dev->GetId(&id)) && id) {
            {
                std::lock_guard<std::mutex> lock(g_devIdMutex);
                g_currentDeviceId = id;
            }
            logf_("WASAPI default output device id: %ls", id);
            CoTaskMemFree(id);
        }
    }
    hr = dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&client);
    if (FAILED(hr)) { logf_("IAudioClient Activate failed 0x%08lx", hr); cleanup(); return WS_INIT_FAILED; }
    // endpoint volume for compensation (failure is non-fatal: gain stays 1)
    hr = dev->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                       (void**)&epVol);
    if (FAILED(hr)) {
        logf_("IAudioEndpointVolume Activate failed 0x%08lx "
              "(volume compensation off)", hr);
        epVol = nullptr;
    }
    float gainTarget = 1.0f, gainCur = 1.0f, lastLoggedScalar = -1.0f;
    bool lastLoggedMute = false;
    auto pollVolume = [&](bool force) {
        if (!epVol) return;
        float scalar = 1.0f; BOOL mute = FALSE;
        if (FAILED(epVol->GetMasterVolumeLevelScalar(&scalar))) return;
        epVol->GetMute(&mute);
        scalar = clampf(scalar, 0.0f, 1.0f);
        gainTarget = volCompTarget(scalar, mute != FALSE);
        g_endpointVol.store(scalar);
        g_endpointMute.store(mute != FALSE);
        if (force || fabsf(scalar - lastLoggedScalar) >= 0.01f
            || (mute != FALSE) != lastLoggedMute) {
            lastLoggedScalar = scalar;
            lastLoggedMute = (mute != FALSE);
            logf_("endpoint volume %.0f%%%s -> compensation x%.2f",
                  scalar * 100.0f, mute ? " (muted)" : "", gainTarget);
        }
    };
    pollVolume(true);
    gainCur = gainTarget; // start compensated, no ramp from unity
    g_volCompGain.store(gainCur);
    hr = client->GetMixFormat(&fmt);
    if (FAILED(hr) || !fmt) { logf_("GetMixFormat failed 0x%08lx", hr); cleanup(); return WS_INIT_FAILED; }
    g_sampleRate.store((int)fmt->nSamplesPerSec);
    bool isFloat = false; int bits = fmt->wBitsPerSample;
    if (fmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) isFloat = true;
    else if (fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE && fmt->cbSize >= 22) {
        WAVEFORMATEXTENSIBLE* ext = (WAVEFORMATEXTENSIBLE*)fmt;
        if (ext->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT) isFloat = true;
    }
    logf_("WASAPI mix format: %lu Hz, %d ch, %d bits, float=%d",
          fmt->nSamplesPerSec, fmt->nChannels, bits, isFloat ? 1 : 0);
    hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED,
                            AUDCLNT_STREAMFLAGS_LOOPBACK, 0, 0, fmt, nullptr);
    if (FAILED(hr)) { logf_("IAudioClient::Initialize(loopback) failed 0x%08lx", hr); cleanup(); return WS_INIT_FAILED; }
    hr = client->GetService(__uuidof(IAudioCaptureClient), (void**)&capture);
    if (FAILED(hr)) { logf_("GetService(capture) failed 0x%08lx", hr); cleanup(); return WS_INIT_FAILED; }
    hr = client->Start();
    if (FAILED(hr)) { logf_("IAudioClient::Start failed 0x%08lx", hr); cleanup(); return WS_INIT_FAILED; }
    g_audioOk.store(true);
    logf_("WASAPI loopback capturing default playback device.");

    std::vector<float> mono;
    mono.reserve(8192);
    WasapiResult result = WS_RAN;
    auto lastVolPoll = std::chrono::steady_clock::now();
    auto lastDevCheck = lastVolPoll;
    while (!g_quit.load()) {
        if (g_deviceChanged.load()) { result = WS_DEVICE_CHANGED; break; }
        auto nowTp = std::chrono::steady_clock::now();
        if (std::chrono::duration<double>(nowTp - lastVolPoll).count() > 0.02) {
            lastVolPoll = nowTp;
            pollVolume(false);
        }
        // Fallback if a notification is ever missed: compare the current
        // default device ID once a second.
        if (std::chrono::duration<double>(nowTp - lastDevCheck).count() > 1.0) {
            lastDevCheck = nowTp;
            IMMDevice* cur = nullptr;
            if (SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &cur))
                && cur) {
                LPWSTR id = nullptr;
                if (SUCCEEDED(cur->GetId(&id)) && id) {
                    if (!isCurrentDevice(id)) {
                        logf_("default output device differs on poll "
                              "-> reconnecting");
                        g_deviceChanged.store(true);
                    }
                    CoTaskMemFree(id);
                }
                cur->Release();
            }
            if (g_deviceChanged.load()) { result = WS_DEVICE_CHANGED; break; }
        }
        UINT32 packet = 0;
        hr = capture->GetNextPacketSize(&packet);
        if (FAILED(hr)) { logf_("GetNextPacketSize failed 0x%08lx (device changed?)", hr); break; }
        if (packet == 0) { Sleep(4); continue; }
        bool sessionDead = false;
        while (packet > 0) {
            BYTE* data = nullptr; UINT32 frames = 0; DWORD flags = 0;
            hr = capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
            if (FAILED(hr)) {
                logf_("GetBuffer failed 0x%08lx", hr);
                sessionDead = true;
                break;
            }
            mono.clear();
            int ch = fmt->nChannels;
            if (flags & AUDCLNT_BUFFERFLAGS_SILENT) {
                mono.assign(frames, 0.0f);
            } else if (isFloat && bits == 32) {
                const float* s = (const float*)data;
                for (UINT32 i = 0; i < frames; i++) {
                    double acc = 0; for (int c = 0; c < ch; c++) acc += s[i * ch + c];
                    mono.push_back((float)(acc / ch));
                }
            } else if (bits == 16) {
                const int16_t* s = (const int16_t*)data;
                for (UINT32 i = 0; i < frames; i++) {
                    double acc = 0; for (int c = 0; c < ch; c++) acc += s[i * ch + c] / 32768.0;
                    mono.push_back((float)(acc / ch));
                }
            } else if (bits == 32) {
                const int32_t* s = (const int32_t*)data;
                for (UINT32 i = 0; i < frames; i++) {
                    double acc = 0; for (int c = 0; c < ch; c++) acc += s[i * ch + c] / 2147483648.0;
                    mono.push_back((float)(acc / ch));
                }
            } else if (bits == 24) {
                for (UINT32 i = 0; i < frames; i++) {
                    double acc = 0;
                    for (int c = 0; c < ch; c++) {
                        const BYTE* b = data + (i * ch + c) * 3;
                        int32_t v = (int32_t)(b[0] | (b[1] << 8) | (b[2] << 16));
                        if (v & 0x800000) v |= ~0xFFFFFF;
                        acc += v / 8388608.0;
                    }
                    mono.push_back((float)(acc / ch));
                }
            } else {
                mono.assign(frames, 0.0f);
            }
            // pre-compensation RMS (silence gate digital-zero guard)
            {
                double acc = 0;
                for (float s : mono) acc += (double)s * s;
                float pr = mono.empty() ? 0.0f
                                        : (float)sqrt(acc / mono.size());
                float prev = g_preCompRms.load(std::memory_order_relaxed);
                g_preCompRms.store(prev + (pr - prev) * 0.25f,
                                   std::memory_order_relaxed);
            }
            // divide the Windows volume back out; ~30 ms gain smoothing
            // only to avoid zipper noise between 20 ms volume polls
            {
                float pktSec = fmt->nSamplesPerSec
                    ? (float)frames / (float)fmt->nSamplesPerSec : 0.01f;
                float k = 1.0f - expf(-pktSec / 0.03f);
                gainCur += (gainTarget - gainCur) * k;
                g_volCompGain.store(gainCur);
                if (gainCur != 1.0f)
                    for (float& s : mono)
                        s = clampf(s * gainCur, -1.5f, 1.5f);
            }
            if (!mono.empty() && !g_demoActive.load()) ringPush(mono.data(), (int)mono.size());
            capture->ReleaseBuffer(frames);
            if (FAILED(capture->GetNextPacketSize(&packet))) packet = 0;
        }
        if (sessionDead) break;
    }
    g_audioOk.store(false);
    cleanup();
    return result;
}
static void wasapiThread() {
    // One COM apartment + enumerator for the thread's life, so the
    // device-change notification stays registered across sessions.
    // Manual demo selection still wins: capture keeps running and
    // reconnecting, it just does not push into the ring while demo
    // is active (see g_demoActive check in the packet loop).
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(hr)) { logf_("CoInitializeEx failed 0x%08lx", hr); return; }
    while (!g_quit.load()) {
        IMMDeviceEnumerator* en = nullptr;
        hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                              __uuidof(IMMDeviceEnumerator), (void**)&en);
        if (FAILED(hr) || !en) {
            logf_("MMDeviceEnumerator failed 0x%08lx; retrying in 2 s", hr);
            for (int i = 0; i < 20 && !g_quit.load(); i++) Sleep(100);
            continue;
        }
        DeviceNotify* notify = new DeviceNotify();
        hr = en->RegisterEndpointNotificationCallback(notify);
        if (FAILED(hr))
            logf_("RegisterEndpointNotificationCallback failed 0x%08lx "
                  "(1 s default-device poll still active)", hr);
        else
            logf_("device-change notification registered");
        while (!g_quit.load()) {
            WasapiResult r = wasapiSession(en);
            if (g_quit.load()) break;
            int delayMs = r == WS_DEVICE_CHANGED ? 250
                        : r == WS_RAN ? 500 : 2000;
            logf_("WASAPI session ended (%s); reconnecting in %d ms",
                  r == WS_DEVICE_CHANGED ? "output device changed"
                  : r == WS_RAN ? "capture error" : "init failed",
                  delayMs);
            for (int i = 0; i < delayMs / 50 && !g_quit.load(); i++) Sleep(50);
        }
        en->UnregisterEndpointNotificationCallback(notify);
        notify->Release();
        en->Release();
    }
    CoUninitialize();
}

// ---------------------------------------------------------------- FFT
static void fft(float* re, float* im, int n) {
    for (int i = 1, j = 0; i < n; i++) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); }
    }
    for (int len = 2; len <= n; len <<= 1) {
        double ang = -2.0 * PI / len;
        float wr = (float)cos(ang), wi = (float)sin(ang);
        for (int i = 0; i < n; i += len) {
            float cwr = 1, cwi = 0;
            for (int k = 0; k < len / 2; k++) {
                int a = i + k, b = i + k + len / 2;
                float vr = re[b] * cwr - im[b] * cwi;
                float vi = re[b] * cwi + im[b] * cwr;
                re[b] = re[a] - vr; im[b] = im[a] - vi;
                re[a] += vr; im[a] += vi;
                float nwr = cwr * wr - cwi * wi;
                cwi = cwr * wi + cwi * wr; cwr = nwr;
            }
        }
    }
}

// ---------------------------------------------------------------- demo synth
// 32-bar loop at 150 BPM (hardstyle structure), synthesized as PCM into the
// same ring buffer so analysis/detection see exactly the real-audio path:
//   bars  0- 3 INTRO   kick + sparse sub, no hats (reserve)
//   bars  4- 7 GROOVE  kick + bassline + hats + clap
//   bars  8-11 BREAK   pad + melody, no kick
//   bars 12-15 BUILD   kick + riser sweep + snare roll, last beat muted (gap)
//   bars 16-23 DROP    full kick/bass/hats/clap
//   bars 24-27 ANTI    half-time kick + screech lead (2-4 kHz)
//   bars 28-31 BREAK   pad, then loop
static float demoSample(double t) {
    const double bpm = 150.0;
    double beat = t * bpm / 60.0;
    int bar = (int)(beat / 4.0) % 32;
    int beatInBar = (int)beat % 4;
    double beatPhase = beat - floor(beat);
    double tau = beatPhase * 60.0 / bpm; // seconds since beat
    float s = 0.0f;
    auto kick = [&](double tt, float amp) {
        if (tt < 0 || tt > 0.35) return 0.0f;
        double f = 42.0 + 110.0 * exp(-tt * 30.0);
        return (float)(sin(2.0 * PI * f * tt) * exp(-tt * 14.0) * amp);
    };
    auto noise = [&](double tt) {
        uint32_t h = (uint32_t)(tt * 48000.0) * 2654435761u;
        h ^= h >> 13; h *= 1274126177u; h ^= h >> 16;
        return (float)((h & 0xFFFF) / 32768.0 - 1.0);
    };
    auto hat = [&](float amp) {
        double eighth = beat * 2.0;
        double eTau = (eighth - floor(eighth)) * 30.0 / bpm;
        return noise(t) * (float)exp(-eTau * 70.0) * amp;
    };
    auto offBass = [&](float note, float amp) {
        double off = beat + 0.5;
        double oTau = (off - floor(off)) * 60.0 / bpm;
        return (float)(sin(2*PI*note*oTau) + 0.4*sin(2*PI*note*2*oTau))
               * (float)exp(-oTau * 9.0) * amp;
    };
    if (bar < 4) { // INTRO
        s += kick(tau, 0.82f);
        s += offBass(55.0f, 0.30f);
        s += (float)sin(2*PI*220.0*t) * 0.020f;
    } else if (bar < 8) { // GROOVE
        s += kick(tau, 0.86f);
        s += offBass((bar % 4 == 3) ? 65.41f : 55.0f, 0.35f);
        s += hat(0.09f);
        if (beatInBar == 2) s += noise(t + 3.0) * (float)exp(-tau * 25.0) * 0.16f;
        s += (float)(sin(2*PI*220.0*t) + sin(2*PI*329.63*t)) * 0.025f;
    } else if (bar < 12 || bar >= 28) { // BREAK: pad + pluck melody, no kick
        s += (float)(sin(2*PI*220.0*t) + sin(2*PI*261.63*t) + sin(2*PI*329.63*t)) * 0.035f;
        static const float mel[4] = {440.0f, 523.25f, 659.25f, 523.25f};
        s += (float)(sin(2*PI*mel[beatInBar]*t) * exp(-tau*3.0)) * 0.035f;
    } else if (bar < 16) { // BUILD
        if (bar == 15 && beatInBar == 3) return 0.0f; // the gap before the drop
        float prog = (bar - 12 + (float)(beat - floor(beat/4.0)*4.0)/4.0f) / 4.0f;
        s += kick(tau, 0.60f + 0.30f * prog);
        s += hat(0.05f + 0.10f * prog);
        // riser: noise + sine sweep 400 -> 2400 Hz across the build
        double bt = (bar - 12) * 4.0 * 60.0 / bpm + (beat - floor(beat/4.0)*4.0) * 60.0 / bpm;
        double sweepF = 400.0 * pow(6.0, prog);
        s += (float)sin(2*PI*sweepF*bt) * 0.05f * prog;
        s += noise(t) * 0.055f * prog * prog;
        if (bar >= 14) { // snare roll: 8ths -> 16ths
            double div = bar == 14 ? 2.0 : 4.0;
            double st = beat * div;
            double sTau = (st - floor(st)) * 60.0 / bpm / div;
            s += noise(t + 7.0) * (float)exp(-sTau * 45.0) * 0.20f;
        }
        s += (float)sin(2*PI*110.0*t) * 0.06f * prog;
    } else if (bar < 24) { // DROP
        s += kick(tau, 0.95f);
        s += offBass((bar % 4 == 3) ? 65.41f : 55.0f, 0.50f);
        s += hat(0.14f);
        if (beatInBar == 2) s += noise(t + 3.0) * (float)exp(-tau * 25.0) * 0.25f;
        s += (float)(sin(2*PI*220.0*t) + sin(2*PI*329.63*t)) * 0.03f;
    } else { // ANTICLIMAX: half-time kick + screech lead
        if (beatInBar % 2 == 0) s += kick(tau, 0.85f);
        // screech: detuned saw-ish stack in the 2-4 kHz band, gated per 8th
        static const float scr[8] = {1567.98f, 1567.98f, 1864.66f, 1567.98f,
                                     2093.0f, 1864.66f, 1567.98f, 1244.51f};
        int eighth = (int)(beat * 2.0) % 8;
        double eTau = (beat * 2.0 - floor(beat * 2.0)) * 30.0 / bpm;
        float f = scr[eighth];
        double gate = exp(-eTau * 14.0);
        s += (float)(sin(2*PI*f*t) + 0.6*sin(2*PI*f*1.5*t) + 0.4*sin(2*PI*f*2.02*t)
                     + 0.25*sin(2*PI*f*2.99*t)) * (float)gate * 0.24f;
        s += hat(0.08f);
        s += offBass(55.0f, 0.18f);
    }
    return clampf(s, -1.0f, 1.0f);
}

// ---------------------------------------------------------------- show state
enum ShowState { ST_BREAK = 0, ST_BUILD = 1, ST_DROP = 2, ST_NORMAL = 3, ST_FINALE = 4 };
// Finer musical section estimate (hardstyle structure), derived from the
// coarse state + band features. Drives reserve/breathing choreography + GUI.
enum Section { SEC_INTRO = 0, SEC_GROOVE = 1, SEC_BREAK = 2, SEC_BUILD = 3,
               SEC_DROP = 4, SEC_ANTI = 5, SEC_FINALE = 6 };
// Genre estimate v12 (RESEARCH.md R13/R25-R32 + ch.12, 1271 tracks /
// 120 genres aggregated): 19 classes + zaag flag.
// BPM band first, then kick/bass character. Scores accumulate with EMA +
// hysteresis; UNKNOWN uses neutral params until the estimate settles.
// House-cluster classes (house/progressive/bigroom/future-bounce/tech-house)
// share ~128 BPM and are separated by contrast/groove/bounce/vocal/melodic,
// not tempo. Half-time classes (dubstep/future-bass) and >190 BPM classes
// (frenchcore/uptempo) also score against the double-time BPM alias, since
// the beat tracker may lock to 70/75 or 100 BPM respectively.
enum Genre { GEN_UNKNOWN = 0, GEN_HOUSE = 1, GEN_PROGRESSIVE = 2,
             GEN_BIGROOM = 3, GEN_FUTURE_BOUNCE = 4, GEN_TECH_HOUSE = 5,
             GEN_TECHNO = 6, GEN_HARD_TECHNO = 7, GEN_INDUSTRIAL = 8,
             GEN_TRANCE = 9, GEN_PSY = 10, GEN_DUBSTEP = 11, GEN_DNB = 12,
             GEN_FUTURE_BASS = 13, GEN_HARDSTYLE = 14, GEN_RAW = 15,
             GEN_GABBER = 16, GEN_FRENCHCORE = 17, GEN_UPTEMPO = 18,
             GEN_LOWTEMPO = 19 };
static const int NGENRE = 20;
struct GenreParams {
    float mono;       // dominant-color fraction (R8/R19: 70/25/5 budget)
    int   swapBeats;  // 2-color swap cue period in beats (R9)
    int   cadDrop;    // pattern cadence in DROP, beats (R2)
    int   cadNorm;    // pattern cadence otherwise, beats
    float breath;     // drop breathing depth, rear-half gain (R7)
    float flash;      // flash amplitude multiplier (R15)
    float chase;      // travelling chase multiplier (R3)
    float bounce;     // Y-bounce multiplier (R4)
    float grooveReserve; // GROOVE reserve target (R1)
    float phaseScale; // pattern oscillation speed vs BPM
};
static GenreParams genreParams(Genre g) {
    switch (g) {
    //                 mono swap cadD cadN breath flash chase bounce gRes phase
    case GEN_HOUSE:         return {0.68f, 16, 4,  8, 0.80f, 0.85f, 0.90f, 1.10f, 0.72f, 0.90f};
    case GEN_PROGRESSIVE:   return {0.66f, 16, 4,  8, 0.72f, 0.95f, 0.85f, 0.85f, 0.66f, 0.85f};
    case GEN_BIGROOM:       return {0.70f, 16, 2,  4, 0.68f, 1.35f, 1.00f, 1.05f, 0.80f, 0.95f};
    case GEN_FUTURE_BOUNCE: return {0.64f,  8, 2,  4, 0.70f, 1.10f, 1.20f, 1.45f, 0.74f, 1.05f};
    case GEN_TECH_HOUSE:    return {0.74f, 16, 4,  8, 0.84f, 0.70f, 1.05f, 1.20f, 0.68f, 0.90f};
    case GEN_TECHNO:        return {0.85f, 32, 4,  8, 0.88f, 0.60f, 0.65f, 0.55f, 0.62f, 0.80f};
    case GEN_HARD_TECHNO:   return {0.82f,  8, 2,  4, 0.86f, 0.95f, 1.10f, 0.75f, 0.80f, 1.05f};
    case GEN_INDUSTRIAL:    return {0.88f,  8, 2,  4, 0.84f, 1.05f, 0.90f, 0.55f, 0.76f, 0.95f};
    case GEN_TRANCE:        return {0.66f, 16, 2,  8, 0.70f, 1.05f, 0.95f, 0.90f, 0.70f, 0.95f};
    case GEN_PSY:           return {0.78f, 16, 2,  4, 0.84f, 0.85f, 1.25f, 0.80f, 0.78f, 1.10f};
    case GEN_DUBSTEP:       return {0.74f,  8, 2,  4, 0.62f, 1.25f, 0.80f, 1.30f, 0.72f, 0.85f};
    case GEN_DNB:           return {0.72f,  8, 2,  4, 0.78f, 1.00f, 1.35f, 0.95f, 0.76f, 1.15f};
    case GEN_FUTURE_BASS:   return {0.62f, 16, 2,  8, 0.66f, 1.05f, 0.85f, 1.25f, 0.68f, 0.85f};
    case GEN_HARDSTYLE:     return {0.70f, 16, 2,  4, 0.76f, 1.30f, 1.25f, 1.25f, 0.80f, 1.05f};
    case GEN_RAW:           return {0.80f,  8, 2,  4, 0.80f, 1.25f, 1.35f, 1.05f, 0.82f, 1.10f};
    case GEN_GABBER:        return {0.80f,  4, 2,  4, 0.85f, 1.20f, 1.45f, 0.90f, 0.85f, 1.05f};
    case GEN_FRENCHCORE:    return {0.72f,  8, 2,  4, 0.78f, 1.20f, 1.30f, 1.50f, 0.84f, 1.10f};
    case GEN_UPTEMPO:       return {0.84f,  4, 2,  4, 0.86f, 1.30f, 1.55f, 0.85f, 0.88f, 1.15f};
    case GEN_LOWTEMPO:      return {0.84f,  4, 2,  4, 0.82f, 1.30f, 1.25f, 1.00f, 0.84f, 0.95f};
    default:                return {0.70f, 16, 2,  4, 0.76f, 1.15f, 1.10f, 1.05f, 0.76f, 1.00f};
    }
}
static const char* genreName(Genre g) {
    switch (g) {
    case GEN_HOUSE: return "HOUSE";
    case GEN_PROGRESSIVE: return "PROGRESSIVE";
    case GEN_BIGROOM: return "BIGROOM";
    case GEN_FUTURE_BOUNCE: return "FUTURE BOUNCE";
    case GEN_TECH_HOUSE: return "TECH HOUSE";
    case GEN_TECHNO: return "TECHNO";
    case GEN_HARD_TECHNO: return "HARD TECHNO";
    case GEN_INDUSTRIAL: return "INDUSTRIAL";
    case GEN_TRANCE: return "TRANCE";
    case GEN_PSY: return "PSY";
    case GEN_DUBSTEP: return "DUBSTEP";
    case GEN_DNB: return "DNB";
    case GEN_FUTURE_BASS: return "FUTURE BASS/TRAP";
    case GEN_HARDSTYLE: return "HARDSTYLE";
    case GEN_RAW: return "RAW";
    case GEN_GABBER: return "GABBER/HARDCORE";
    case GEN_FRENCHCORE: return "FRENCHCORE";
    case GEN_UPTEMPO: return "UPTEMPO";
    case GEN_LOWTEMPO: return "LOWTEMPO";
    default: return "---";
    }
}
// Hypnotic classes keep a slower drop cadence unless aggression is wild.
static bool genreHypnotic(Genre g) {
    return g == GEN_TECHNO || g == GEN_HOUSE || g == GEN_PROGRESSIVE
        || g == GEN_TECH_HOUSE;
}
// Band groups: 0 sub 20-60, 1 kick 60-150, 2 low 150-400, 3 mid 400-2k,
// 4 high/screech 2-6k, 5 air/hat 6-16k
static const int NGROUP = 6;
static const int NLOGBAND = 64;
static float g_logBand[NLOGBAND] = {0};   // log-spaced band levels 20 Hz..16 kHz
static float g_logFlux[NLOGBAND] = {0};   // per-band spectral flux (onsets)
struct Analysis {
    float bass = 0, mid = 0, treble = 0, rms = 0, level = 0;
    float pulse = 0;          // beat pulse 0..1 decaying
    float intensity = 0.3f;   // smoothed show intensity
    float flash = 0;
    int   beatIndex = 0;
    float beatPhase = 0;      // 0..1 since last beat (estimated)
    float bpm = 128.0f;
    ShowState state = ST_BREAK;
    float stateTime = 0;
    int   palette = 0;
    bool  autoPalette = true;
    float sensitivity = 1.0f;
    bool  blackout = false;
    bool  demoMode = false;
    float rawRms = 0;         // pre-EMA RMS of the latest window (silence gate)
    float rawRmsFast = 0;     // RMS of latest ~21 ms (gap detection)
    bool  silent = false;     // true silence (not merely a quiet BREAK)
    // events consumed by renderer/particles each frame
    bool  evBeat = false, evDrop = false, evPhrase16 = false, evBar = false;
    // --- fine analysis (FFT4096, 64 log bands, 6 groups, spectral flux) ---
    float grp[NGROUP] = {0};      // group levels (smoothed)
    float grpFlux[NGROUP] = {0};  // group onset flux, ~0..1 per frame
    float centroid = 0;           // spectral centroid, log-normalized 0..1
    Section section = SEC_BREAK;
    float upDown = 0;             // -1 falling .. +1 rising (energy trajectory)
    float swell = 0;              // slow build meter 0..1
    float riser = 0;              // riser detection 0..1
    float roll = 0;               // snare/kick roll detection 0..1
    float screech = 0;            // screech-band dominance 0..1
    float screechFan = 0;         // decaying fan-open impulse from screech onsets
    float hatPulse = 0;           // decaying hat-band flicker impulse
    // beat choreography (v7): discrete hit envelopes, not continuous sway
    float kickPulse = 0;          // kick hit, hierarchy-weighted, fast decay
    float snarePulse = 0;         // snare/clap-band hit
    // v21 band-separated onset voices (adaptive-threshold flux):
    // low (sub+kick 20-150 Hz) -> beams, mid (150 Hz-2 kHz snare/
    // lead) -> accent color, high (hat 6-16 kHz + screech shoulder)
    // -> side beams + flash ticks. Strength 0..~1.25, fast decay.
    float lowOnset = 0, midOnset = 0, hatOnset = 0;
    float fill = 0;               // fill/roll pressure toward next bar head
    int   beatInBar = 0;          // 0..3, 0 = downbeat
    bool  evKick = false, evSnare = false, evHat = false;
    float kickScore = 0;          // kick presence/periodicity 0..1
    float onsetDensity = 0;       // onsets per beat (last bar)
    float buildProg = 0;          // 0..1 through the current build
    float dropBar = 0;            // bars since drop start
    float reserve = 0.4f;         // choreography reserve 0..1 (1 = full release)
    // loudness dynamics (v9): adaptive-normalized level + dBFS + impulses
    float loud = 0.5f;            // 0 quiet .. 1 loud (adaptive + absolute)
    float loudDb = -60.0f;        // short-term RMS level, dBFS
    float loudImpact = 0;         // sudden-rise impulse (flash/explode)
    float loudDuck = 0;           // sudden-fall impulse (dim toward black)
    bool  evLoudJump = false, evLoudDrop = false;
    Genre genre = GEN_UNKNOWN;    // estimated genre (R13)
    Genre genre2 = GEN_UNKNOWN;   // runner-up (GUI confidence display)
    float genreScore[NGENRE] = {0}; // accumulated scores per genre
    float genreConf = 0;          // top score, 0..1
    float zaag = 0;               // zaag-kick evidence 0..1 (overlay flag)
    float bpmConf = 0;            // beat-interval consistency 0..1
    // genre features (all 0..1, EMA-smoothed; logged on genre change)
    float fKick = 0, fDist = 0, fSub = 0, fOffbeat = 0, fRolling = 0;
    float fHalf = 0, fBackbeat = 0, fOnset = 0, fHat = 0;
    float fVocal = 0, fMelodic = 0, fNoise = 0, fTail = 0, fBounce = 0;
    float fSparseKick = 0;
    bool  evGap = false;          // build-end mute gap just detected
    bool  evScreech = false;
};
static Analysis g_an;
// user controls (GUI sliders / keys)
static float g_brightness = 1.55f; // v8 club default: peaks stab against black // 眩しさ 0.4..2.6
static float g_aggression = 1.35f;   // 激しさ 0.3..2.2; v8 default is club-leaning
static bool  g_autoPattern = true;
static bool g_colorSwap = false;  // 2-color swap cue state (R9)
static float g_contrastEma = 0;   // recent build/drop contrast (genre feature)
static float g_grooveEma = 0;     // sustained-groove evidence (genre feature)
// v11 genre feature accumulators (phase-binned: on-beat vs off-beat)
static float g_lowOn = 0, g_lowOff = 0, g_lowTail = 0, g_lowPeak = 0.01f;
static float g_midOffFlux = 0, g_midOnFlux = 0;
static float g_halfEma = 0, g_backEma = 0, g_noiseEma = 0, g_rollEma = 0;
// silence gate: master gain 1 -> 0 in true silence, so pauses are pitch black
static float g_master = 1.0f;
static float g_silenceTime = 0.0f;
static float renderGain() { return g_master * g_brightness; }

// energy history for drop detection
struct EnergyHist { double t; float e; float bass; };
static std::deque<EnergyHist> g_hist;
static float g_eShort = 0, g_eLong = 0.001f, g_eBase = 0.001f;
static float g_bassAvg = 0.001f;
static double g_lastBeatT = -10, g_lastDropT = -100, g_quietSince = -1, g_buildSince = -1;
static double g_highSince = -1;
static std::deque<float> g_beatIntervals;
// fine-analysis trackers
static float g_grpShort[NGROUP] = {0}, g_grpLong[NGROUP] = {0};
static float g_centShort = 0, g_centLong = 0;
static float g_slopeEma = 0, g_swell = 0, g_secEnergy = 0;
static float g_fluxAvg = 0.01f;
static std::deque<double> g_onsetTimes;
static double g_lastOnsetT = -10;
static double g_lastKickFluxT = -10, g_lastSnareT = -10, g_lastHatT = -10;
static float g_voiceFluxAvg[3] = {0.05f, 0.05f, 0.03f}; // low/mid/hat flux EMA
static int g_buildStartBeat = 0, g_dropStartBeat = 0;
static float g_loudShort = 0, g_loudMid = 0, g_loudLong = 0; // RMS EMAs
static float g_loudRef = 0.02f;      // decaying peak reference (adaptive norm)
static double g_lastLoudJumpT = -10, g_lastLoudDropT = -10;
static float g_rmsPeak = 0;          // recent fast-RMS peak (gap detection)
static float g_rmsPeakLong = 0;      // recent window-RMS peak (gap detection)
static float g_gapDim = 1.0f;        // 1 = normal, ->0.05 during pre-drop gap freeze
// v21: the gap freeze is now a true 1-beat blackout. When the mute
// gap before a drop is detected, the whole picture cuts to black
// for one beat (held while the gap lasts) and releases on the
// downbeat/drop. No predictive blackout without a real gap: a
// wrong guess would blink mid-build, the gap is the arrangement's
// own cue that the drop is one beat away.
static float g_preDropDim = 1.0f;    // 1 = normal, 0 = blackout beat
static double g_preDropUntil = -1;   // blackout holds at least until here
static bool g_gapActive = false;
static double g_lastGapT = -100;
static float g_gapHold = 0;
static bool g_gapFiredThisBuild = false;
static ShowState g_prevState = ST_BREAK;

static float histEnergyAgo(double now, double ago) {
    double target = now - ago;
    float best = g_eShort; double bd = 1e9;
    for (auto& h : g_hist) { double d = fabs(h.t - target); if (d < bd) { bd = d; best = h.e; } }
    return best;
}

static void triggerDrop(double now, bool manual) {
    if (g_an.state == ST_FINALE) return;
    g_an.state = ST_DROP; g_an.stateTime = 0;
    g_an.evDrop = true; g_lastDropT = now;
    logf_("DROP triggered (%s) bpm=%.0f eShort=%.3f eLong=%.3f",
          manual ? "manual" : "auto", g_an.bpm, g_eShort, g_eLong);
}

// Called every frame with fresh band values. dt seconds, now seconds.
static void updateAnalysis(double now, float dt) {
    Analysis& a = g_an;
    // --- silence gate (raw RMS, before any EMA) ---
    // A quiet BREAK still has signal (pad etc.) and stays dimly lit; true
    // silence (pause / between tracks / no packets) must go pitch black.
    {
        // Threshold is deliberately very low (-55 dBFS): a quiet BREAK
        // (pad/vocal only) must never go pitch black. Only a real stop
        // (digital silence / no packets) may fire the gate.
        float thr = 0.0018f / clampf(a.sensitivity, 0.7f, 1.4f);
        // v16: rawRms is volume-compensated, so a quiet BREAK stays lit
        // even at low Windows volume. Digital-zero guard: if the
        // pre-compensation signal is essentially zero (< -94 dBFS:
        // paused app sending silent packets, muted endpoint, dither
        // only), it is true silence no matter how much gain comp adds.
        // Demo mode is exempt (capture RMS says nothing about demo).
        bool digitalZero = !a.demoMode
            && g_preCompRms.load(std::memory_order_relaxed) < 2e-5f;
        if (a.rawRms < thr || digitalZero) g_silenceTime += dt;
        else g_silenceTime = 0.0f;
        float target = (g_silenceTime >= 0.60f) ? 0.0f : 1.0f;
        float rate = target < g_master ? dt / 0.40f : dt / 0.10f; // 0.4s out, 0.1s back
        if (g_master < target) g_master = std::min(target, g_master + rate);
        else if (g_master > target) g_master = std::max(target, g_master - rate);
        bool wasSilent = a.silent;
        a.silent = (g_silenceTime >= 0.60f);
        if (a.silent && !wasSilent) logf_("silence gate: blackout (rawRms=%.5f)", a.rawRms);
        if (!a.silent && wasSilent) logf_("silence gate: signal back (rawRms=%.5f)", a.rawRms);
    }
    a.evBeat = a.evDrop = a.evPhrase16 = a.evBar = false;
    a.evGap = a.evScreech = false;
    a.evKick = a.evSnare = a.evHat = false;
    float sens = a.sensitivity;
    float bass = clampf(a.bass * sens, 0, 1.5f);
    float energy = clampf(0.62f * bass + 0.38f * clampf(a.rms * 2.6f * sens, 0, 1.2f), 0, 1.4f);

    // --- energy trackers (short vs long vs baseline) ---
    auto ema = [&](float cur, float v, float tau) {
        float k = 1.0f - expf(-dt / tau); return cur + (v - cur) * k;
    };
    g_eShort = ema(g_eShort, energy, 0.17f);
    g_eLong  = ema(g_eLong,  energy, 7.0f);
    if (a.state != ST_DROP) g_eBase = ema(g_eBase, energy, 18.0f);
    g_bassAvg = ema(g_bassAvg, bass, 1.6f);
    g_hist.push_back({now, g_eShort, bass});
    while (!g_hist.empty() && now - g_hist.front().t > 6.0) g_hist.pop_front();

    // --- loudness dynamics (v9) ---
    // Short RMS vs a decaying peak reference (adaptive: a quiet track
    // still spans the range) blended with absolute dBFS (a quiet track
    // stays dimmer than a loud one), plus short-vs-long slope so
    // crescendos inside a section read as rising loudness. The silence
    // gate above is untouched: true silence still goes pitch black.
    {
        float rmsSens = a.rawRms * sens;
        g_loudShort = ema(g_loudShort, rmsSens, 0.15f);
        g_loudMid   = ema(g_loudMid,   rmsSens, 1.2f);
        g_loudLong  = ema(g_loudLong,  rmsSens, 6.0f);
        g_loudRef = std::max(g_loudShort, g_loudRef * expf(-dt / 25.0f));
        g_loudRef = std::max(g_loudRef, 0.05f); // -26 dBFS floor
        auto toDb = [](float v) { return 20.0f * log10f(std::max(v, 1e-6f)); };
        float dbShort = toDb(g_loudShort), dbMid = toDb(g_loudMid);
        float dbLong = toDb(g_loudLong), dbRef = toDb(g_loudRef);
        float adaptive = clampf(1.0f + (dbShort - dbRef) / 24.0f, 0.0f, 1.0f);
        float absolute = clampf((dbShort + 42.0f) / 30.0f, 0.0f, 1.0f);
        float slope = clampf(0.5f + (dbShort - dbLong) / 18.0f, 0.0f, 1.0f);
        a.loud = clampf(0.30f * adaptive + 0.50f * absolute + 0.20f * slope,
                        0.0f, 1.0f);
        a.loudDb = dbShort;
        a.evLoudJump = a.evLoudDrop = false;
        if (!a.silent && dbShort - dbMid > 7.0f && dbShort > -30.0f
            && now - g_lastLoudJumpT > 1.5) {
            g_lastLoudJumpT = now;
            a.evLoudJump = true;
            a.loudImpact = 1.0f;
            logf_("loudness jump (%.1f dBFS, mid %.1f)", dbShort, dbMid);
        }
        if (!a.silent && dbMid - dbShort > 8.0f && dbMid > -30.0f
            && now - g_lastLoudDropT > 3.0) {
            g_lastLoudDropT = now;
            a.evLoudDrop = true;
            a.loudDuck = 1.0f;
            logf_("loudness drop (%.1f dBFS, mid %.1f)", dbShort, dbMid);
        }
        a.loudImpact *= expf(-dt / 0.35f);
        a.loudDuck *= expf(-dt / 0.60f);
    }

    // --- beat detection (bass onset vs rolling average) ---
    bool beat = false;
    if (bass > g_bassAvg * 1.22f + 0.035f && bass > 0.14f && now - g_lastBeatT > 0.21) beat = true;
    if (beat) {
        float interval = (float)(now - g_lastBeatT);
        float curBeatDur = 60.0f / a.bpm;
        bool halfTime = interval > 1.7f * curBeatDur && interval < 2.3f * curBeatDur;
        if (interval > 0.24f && interval < 1.1f && bass > 0.22f && !halfTime) {
            g_beatIntervals.push_back(interval);
            if (g_beatIntervals.size() > 12) g_beatIntervals.pop_front();
            std::vector<float> s(g_beatIntervals.begin(), g_beatIntervals.end());
            std::sort(s.begin(), s.end());
            float med = s[s.size() / 2];
            a.bpm = clampf(60.0f / med, 60.0f, 230.0f);
            float mad = 0;
            for (float v : s) mad += fabsf(v - med);
            mad /= (float)s.size();
            a.bpmConf = clampf(1.0f - (mad / std::max(0.05f, med)) * 6.0f,
                               0.0f, 1.0f);
        }
        g_lastBeatT = now;
        a.beatIndex++; a.pulse = 1.0f; a.evBeat = true;
        a.beatInBar = (a.beatIndex - 1) % 4;
        {   // beat hierarchy: downbeat biggest, 3rd beat next, 2/4 lighter
            static const float hier[4] = {1.25f, 0.70f, 1.05f, 0.85f}; // v8: harder hits
            a.kickPulse = hier[a.beatInBar];
        }
        a.lowOnset = 1.0f; // the beat itself is the low voice's anchor
        a.evKick = true;
        if (a.beatIndex % 4 == 0) a.evBar = true;
        if (a.beatIndex % 16 == 0) a.evPhrase16 = true;
        // palette auto-advance is handled in the main loop: on drop fire
        // and on phrase boundaries outside drops only (RESEARCH R10)
    }
    float beatDur = 60.0f / a.bpm;
    a.beatPhase = clampf((float)(now - g_lastBeatT) / beatDur, 0, 1.5f);
    a.pulse *= expf(-dt * 3.2f / beatDur); // decays over one beat at any BPM
    a.flash *= expf(-dt * 10.0f);
    a.stateTime += dt;

    // --- automatic state machine: BREAK -> BUILD -> DROP -> NORMAL ---
    float eAgo12 = histEnergyAgo(now, 1.2);
    float eAgo25 = histEnergyAgo(now, 2.5);
    bool quiet = g_eShort < 0.42f * g_eLong + 0.02f || g_eShort < 0.055f;
    bool loud  = g_eShort > 0.85f * g_eLong && g_eShort > 0.16f;
    if (quiet) { if (g_quietSince < 0) g_quietSince = now; }
    else g_quietSince = -1;
    double quietDur = g_quietSince >= 0 ? now - g_quietSince : 0;
    bool rising = g_eShort > eAgo25 * 1.35f + 0.03f && g_eShort > 0.09f;
    if (rising && g_buildSince < 0) g_buildSince = now;
    if (!rising && a.state != ST_BUILD) g_buildSince = -1;
    double buildDur = g_buildSince >= 0 ? now - g_buildSince : 0;

    // drop cooldown: 32 beats (8 bars) normally; a genuine break+build
    // (>=4 s quiet/build) may re-fire after 16 beats. Hysteresis against
    // double-firing on the same drop.
    double sinceDrop = now - g_lastDropT;
    bool cooldownOver = sinceDrop > 32.0 * beatDur ||
                        (sinceDrop > 16.0 * beatDur && (quietDur > 2.0 || buildDur > 3.0));
    // jump detection: energy now vs 1.2 s ago, plus absolute level
    bool jump = g_eShort > eAgo12 * 1.65f + 0.05f && g_eShort > 0.45f && bass > 0.35f
             && (buildDur > 1.0 || quietDur > 1.0)
             && (a.riser > 0.15f || a.roll > 0.25f || quietDur > 2.0)
             && eAgo12 < 0.34f; // coming from somewhere quieter, not groove entry
    // gap -> downbeat release: after a detected mute gap, the first loud
    // downbeat is the drop, no need to wait for the jump ratio
    bool gapDrop = g_lastGapT > 0 && now - g_lastGapT < 1.6
                && g_eShort > 0.40f && bass > 0.32f;
    // sustained: after a build, energy clearly above long-term average
    if (g_eShort > g_eLong * 1.30f + 0.06f && g_eShort > 0.45f) {
        if (g_highSince < 0) g_highSince = now;
    } else g_highSince = -1;
    bool sustained = g_highSince >= 0 && now - g_highSince > 0.35 && buildDur > 1.5;

    switch (a.state) {
    case ST_BREAK:
        if (cooldownOver && (jump || gapDrop)) triggerDrop(now, false);
        else if (rising || (loud && g_eShort > eAgo25 * 1.15f)) {
            a.state = ST_BUILD; a.stateTime = 0;
            if (g_buildSince < 0) g_buildSince = now;
            logf_("state -> BUILD (eShort=%.3f eLong=%.3f)", g_eShort, g_eLong);
        } else if (loud && a.stateTime > 2.0f) { a.state = ST_NORMAL; a.stateTime = 0; }
        break;
    case ST_BUILD:
        if (cooldownOver && (jump || sustained || gapDrop)) triggerDrop(now, false);
        else if (quiet && a.stateTime > 2.5f && !g_gapActive) { a.state = ST_BREAK; a.stateTime = 0; g_buildSince = -1; }
        else if (a.stateTime > 24.0f && loud) { a.state = ST_NORMAL; a.stateTime = 0; g_buildSince = -1; }
        break;
    case ST_DROP: {
        float minDur = 16.0f * beatDur;
        bool faded = g_eShort < 0.55f * g_eLong && a.stateTime > minDur;
        if (faded || a.stateTime > 40.0f * beatDur) {
            a.state = quiet ? ST_BREAK : ST_NORMAL; a.stateTime = 0;
            g_buildSince = -1;
            logf_("state DROP -> %s", quiet ? "BREAK" : "NORMAL");
        }
        break;
    }
    case ST_NORMAL:
        if (cooldownOver && jump && buildDur > 1.0) triggerDrop(now, false);
        else if (quiet && quietDur > 1.8) { a.state = ST_BREAK; a.stateTime = 0; logf_("state -> BREAK"); }
        else if (rising && g_eShort < g_eLong * 1.1f) {
            a.state = ST_BUILD; a.stateTime = 0;
            if (g_buildSince < 0) g_buildSince = now;
        }
        break;
    case ST_FINALE:
        if (a.stateTime > 30.0f) { a.state = ST_BREAK; a.stateTime = 0; a.blackout = true; }
        break;
    }

    // --- fine features: up/down trajectory, riser/roll/screech, section ---
    {
        auto ema2 = [&](float cur, float v, float tau) {
            float k = 1.0f - expf(-dt / tau); return cur + (v - cur) * k;
        };
        for (int gi = 0; gi < NGROUP; gi++) {
            g_grpShort[gi] = ema2(g_grpShort[gi], a.grp[gi], 0.35f);
            g_grpLong[gi]  = ema2(g_grpLong[gi],  a.grp[gi], 3.5f);
        }
        g_centShort = ema2(g_centShort, a.centroid, 0.5f);
        g_centLong  = ema2(g_centLong,  a.centroid, 5.0f);

        // energy slope (per second) + swell meter (slow positive slope)
        float slope = (g_eShort - eAgo25) / 2.5f;
        g_slopeEma = ema2(g_slopeEma, slope, 0.8f);
        g_swell = ema2(g_swell, clampf(g_slopeEma * 2.2f, 0.0f, 1.0f), 2.5f);
        a.swell = g_swell;

        // riser: high-band energy rising vs its long average + centroid rising
        float highS = g_grpShort[4] + g_grpShort[5];
        float highL = g_grpLong[4] + g_grpLong[5] + 0.01f;
        float riserRaw = clampf((highS / highL - 1.0f) * 1.1f, 0.0f, 1.0f) * 0.7f
                       + clampf((g_centShort - g_centLong) * 3.0f, 0.0f, 1.0f) * 0.3f;
        a.riser = ema2(a.riser, riserRaw, 0.6f);

        // onsets: total weighted flux vs adaptive average
        float fluxTot = a.grpFlux[1] * 1.2f + a.grpFlux[3] + a.grpFlux[4] + a.grpFlux[5] * 0.7f;
        g_fluxAvg = ema2(g_fluxAvg, fluxTot, 2.0f);
        if (fluxTot > g_fluxAvg * 1.55f + 0.04f && now - g_lastOnsetT > 0.05) {
            g_lastOnsetT = now;
            g_onsetTimes.push_back(now);
        }
        while (!g_onsetTimes.empty() && now - g_onsetTimes.front() > 4.0 * beatDur)
            g_onsetTimes.pop_front();
        a.onsetDensity = (float)g_onsetTimes.size() / 4.0f; // per beat, last bar

        // roll: onset intervals shortening while density is high
        float rollRaw = 0;
        int no = (int)g_onsetTimes.size();
        if (no >= 7) {
            auto meanIv = [&](int from, int to) {
                double s = 0; int c = 0;
                for (int i = from + 1; i <= to && i < no; i++) {
                    s += g_onsetTimes[i] - g_onsetTimes[i - 1]; c++;
                }
                return c ? s / c : 1.0;
            };
            double recent = meanIv(no - 4, no - 1);
            double earlier = meanIv(no - 7, no - 4);
            if (earlier > 0.05)
                rollRaw = clampf((float)((earlier - recent) / earlier) * 1.6f, 0.0f, 1.0f)
                        * clampf(a.onsetDensity / 2.0f, 0.0f, 1.0f);
        }
        if (a.state == ST_BUILD)
            rollRaw = std::max(rollRaw, clampf((a.onsetDensity - 2.5f) / 2.0f, 0.0f, 1.0f)
                                        * clampf(a.buildProg + 0.3f, 0.0f, 1.0f));
        a.roll = ema2(a.roll, rollRaw, 0.4f);

        // kick presence: strong bass on beats + kick-band share of the spectrum
        float grpSum = 0.01f;
        for (int gi = 0; gi < NGROUP; gi++) grpSum += g_grpShort[gi];
        float kickShare = (g_grpShort[0] + g_grpShort[1]) / grpSum;
        float kickTarget = clampf(bass * 1.7f, 0.0f, 1.0f)
                         * clampf(kickShare * 3.8f, 0.0f, 1.0f);
        a.kickScore = ema2(a.kickScore, a.evBeat ? kickTarget
                                                 : a.kickScore * 0.92f, 1.2f);

        // screech dominance: 2-6k share + flux; onsets open the fan
        float scrShare = g_grpShort[4] / grpSum;
        float scrRaw = clampf(scrShare * 14.0f, 0.0f, 1.0f)
                     * clampf(g_grpShort[4] * 7.0f, 0.0f, 1.0f);
        a.screech = ema2(a.screech, scrRaw, 0.7f);
        if (a.grpFlux[4] > 0.42f && a.screech > 0.30f) {
            a.screechFan = 1.0f; a.evScreech = true;
        }
        a.screechFan *= expf(-dt * 2.2f);
        // v21 band-separated onsets: each voice gets its own flux
        // mix and an adaptive threshold (floor + 2.2x its recent
        // average), so a dense drop does not fire every voice on
        // every frame and a quiet track still separates. Floors
        // keep the old fixed-threshold sensitivity as the minimum.
        {
            float voiceFlux[3] = {
                a.grpFlux[0] * 0.70f + a.grpFlux[1],          // low
                a.grpFlux[2] * 0.55f + a.grpFlux[3],          // mid
                a.grpFlux[5] + a.grpFlux[4] * 0.30f,          // hat
            };
            static const float voiceFloor[3] = {0.50f, 0.48f, 0.24f};
            float voiceStr[3] = {0, 0, 0};
            bool voiceHit[3] = {false, false, false};
            for (int vi = 0; vi < 3; vi++) {
                float thr = std::max(voiceFloor[vi],
                                     g_voiceFluxAvg[vi] * 2.2f);
                if (voiceFlux[vi] > thr) {
                    voiceHit[vi] = true;
                    voiceStr[vi] = clampf(0.45f + (voiceFlux[vi] - thr)
                                          / (thr + 0.25f), 0.0f, 1.25f);
                }
                // update after the test: an onset must not raise
                // its own threshold
                g_voiceFluxAvg[vi] = ema2(g_voiceFluxAvg[vi],
                                          voiceFlux[vi], 1.8f);
            }
            // low -> beams: off-beat kick hits (double kicks,
            // gabber rolls) land as beam snaps between beats
            if (voiceHit[0] && now - g_lastKickFluxT > 0.11
                && now - g_lastBeatT > 0.09) {
                g_lastKickFluxT = now;
                a.lowOnset = std::max(a.lowOnset, voiceStr[0]);
                a.kickPulse = std::max(a.kickPulse,
                                       0.55f + 0.45f * voiceStr[0]);
                a.evKick = true;
            }
            // mid -> accent: snare/clap body + lead onsets flare
            // the accent-color beams (see computeTargets)
            if (voiceHit[1] && now - g_lastSnareT > 0.13) {
                g_lastSnareT = now;
                a.midOnset = std::max(a.midOnset, voiceStr[1]);
                a.snarePulse = 0.70f + 0.55f * voiceStr[1];
                a.evSnare = true;
            }
            // high -> flash ticks + side beams; 70 ms refractory
            // keeps 16th-note hats as ticks, not a wash
            if (voiceHit[2] && now - g_lastHatT > 0.07) {
                g_lastHatT = now;
                a.hatOnset = std::max(a.hatOnset, voiceStr[2]);
                a.hatPulse = std::max(a.hatPulse,
                    clampf(voiceFlux[2] * 1.15f, 0.0f, 1.25f));
                a.evHat = true;
            }
        }
        a.hatPulse *= expf(-dt * 11.0f); // 16th-note ticks, not a wash
        a.kickPulse *= expf(-dt * 11.0f);   // hit, then black between kicks
        a.snarePulse *= expf(-dt * 13.0f);
        a.lowOnset *= expf(-dt * 11.0f);
        a.midOnset *= expf(-dt * 13.0f);
        a.hatOnset *= expf(-dt * 14.0f);
        // fill pressure: roll + density, peaking on the last beat of the bar
        {
            float fillTarget = clampf(a.roll * 0.90f
                + (a.beatInBar == 3 ? clampf(a.onsetDensity / 3.5f, 0.0f, 1.0f) * 0.60f : 0.0f)
                + (a.state == ST_BUILD && a.buildProg > 0.8f ? 0.35f : 0.0f), 0.0f, 1.2f);
            a.fill = ema2(a.fill, fillTarget, 0.18f);
        }

        // up/down: slope + riser/roll (up) vs energy collapse (down)
        float up = clampf(g_slopeEma * 2.6f, -1.0f, 1.0f)
                 + a.riser * 0.35f + a.roll * 0.30f;
        a.upDown = ema2(a.upDown, clampf(up, -1.0f, 1.0f), 0.5f);

        // build/drop bar counters (bar-quantized choreography)
        if (a.state == ST_BUILD && g_prevState != ST_BUILD) g_buildStartBeat = a.beatIndex;
        if (a.state == ST_DROP && g_prevState != ST_DROP) g_dropStartBeat = a.beatIndex;
        g_prevState = a.state;
        a.buildProg = a.state == ST_BUILD
            ? clampf((a.beatIndex - g_buildStartBeat) / 24.0f, 0.0f, 1.0f) : 0.0f;
        a.dropBar = a.state == ST_DROP
            ? std::max(0, a.beatIndex - g_dropStartBeat) / 4.0f : 0.0f;

        // pre-drop gap: build is loud, then the music mutes for 1-2 beats.
        // Freeze/dim hard so the downbeat release hits harder.
        g_rmsPeak = std::max(a.rawRmsFast, g_rmsPeak * expf(-dt / 2.0f));
        g_rmsPeakLong = std::max(a.rawRms, g_rmsPeakLong * expf(-dt / 2.0f));
        // inter-kick dips also mute the fast RMS; a true gap mutes the
        // whole window too, and lasts longer
        bool gapRaw = a.state == ST_BUILD && a.buildProg > 0.60f
                   && g_rmsPeak > 0.05f && a.rawRmsFast < 0.16f * g_rmsPeak
                   && a.rawRms < 0.30f * g_rmsPeakLong;
        g_gapHold = gapRaw ? g_gapHold + dt : 0.0f;
        bool gapNow = g_gapHold > 0.18f; // longer than any inter-kick dip
        if (gapNow && !g_gapActive && !g_gapFiredThisBuild) {
            a.evGap = true; g_gapFiredThisBuild = true; g_lastGapT = now;
            // v21: cut to black for one beat; the downbeat (drop
            // trigger or the gap ending loud) releases it
            g_preDropUntil = now + beatDur;
            logf_("pre-drop gap detected (1-beat blackout)");
        }
        {
            bool blackNow = (now < g_preDropUntil
                             || (gapNow && g_gapFiredThisBuild))
                         && a.state != ST_DROP && a.state != ST_FINALE;
            if (!blackNow) g_preDropUntil = -1;
            float blackTarget = blackNow ? 0.0f : 1.0f;
            float blackRate = blackTarget < g_preDropDim
                            ? dt / 0.03f : dt / 0.04f; // cut fast, release fast
            if (g_preDropDim < blackTarget)
                g_preDropDim = std::min(blackTarget, g_preDropDim + blackRate);
            else if (g_preDropDim > blackTarget)
                g_preDropDim = std::max(blackTarget, g_preDropDim - blackRate);
        }
        if (a.state != ST_BUILD) g_gapFiredThisBuild = false;
        g_gapActive = gapNow;
        float gapTarget = (gapNow && a.state != ST_DROP) ? 0.05f : 1.0f;
        float gapRate = gapTarget < g_gapDim ? dt / 0.05f : dt / 0.06f;
        if (g_gapDim < gapTarget) g_gapDim = std::min(gapTarget, g_gapDim + gapRate);
        else if (g_gapDim > gapTarget) g_gapDim = std::max(gapTarget, g_gapDim - gapRate);

        g_secEnergy = ema2(g_secEnergy, g_eShort, 2.0f);
        // section estimate
        Section sec;
        if (a.state == ST_FINALE) sec = SEC_FINALE;
        else if (a.state == ST_DROP)
            sec = (a.screech > 0.45f && a.kickScore < 0.42f) ? SEC_ANTI : SEC_DROP;
        else if (a.screech > 0.50f && a.riser < 0.25f) sec = SEC_ANTI;
        else if (a.state == ST_BUILD) {
            // entered BUILD on a rise but now playing steady kick groove
            // (intro entry): no riser, no upward slope -> INTRO/GROOVE
            if (a.riser < 0.35f && fabsf(a.upDown) < 0.28f && a.kickScore > 0.10f
                && a.buildProg > 0.45f)
                sec = g_secEnergy < 0.36f ? SEC_INTRO : SEC_GROOVE;
            else sec = SEC_BUILD;
        }
        else if (a.state == ST_BREAK) sec = SEC_BREAK;
        else if (a.screech > 0.45f && a.kickScore < 0.42f) sec = SEC_ANTI;
        else if (a.kickScore > 0.28f && g_secEnergy < 0.34f) sec = SEC_INTRO;
        else sec = SEC_GROOVE;
        if (sec != a.section) {
            logf_("section -> %d (eShort=%.3f kick=%.2f screech=%.2f upDown=%.2f)",
                  (int)sec, g_eShort, a.kickScore, a.screech, a.upDown);
            a.section = sec;
        }
        // --- genre estimation v11 (RESEARCH R13/R25-R32) ---
        // Features first (phase-binned on/off-beat low energy, snare
        // phase, tail duty, bounce, noise, rolling bass), then a
        // weighted score per class. BPM is necessary but never
        // sufficient in the 124-132 house cluster or the 150-160
        // hard cluster; contrast/groove/bounce/screech/melodic split
        // those. Half-time (dubstep/future-bass) and >190 BPM
        // (frenchcore/uptempo) classes also score the double-time
        // alias. Zaag is an overlay flag, not a class: a saturated
        // saw tail shows up as high distortion + high tail duty +
        // rich low-mid harmonics between kicks, in raw/uptempo/
        // lowtempo and increasingly hard-techno/dubstep drops.
        {
            float contrastNow = (a.state == ST_DROP || a.state == ST_BUILD
                                 || a.state == ST_FINALE) ? 1.0f : 0.0f;
            float grooveNow = (a.section == SEC_GROOVE && a.kickScore > 0.25f
                               && fabsf(a.upDown) < 0.30f) ? 1.0f : 0.0f;
            g_contrastEma = ema2(g_contrastEma, contrastNow, 9.0f);
            g_grooveEma   = ema2(g_grooveEma, grooveNow, 9.0f);
            // phase-binned low-band sampling (beatPhase 0 = kick)
            float lowNow = g_grpShort[1] + g_grpShort[2];
            g_lowPeak = std::max(lowNow, g_lowPeak * expf(-dt / 4.0f));
            g_lowPeak = std::max(g_lowPeak, 0.01f);
            float ph01 = clampf(a.beatPhase, 0.0f, 1.0f);
            if (ph01 < 0.18f || ph01 > 0.88f)
                g_lowOn = ema2(g_lowOn, lowNow, 2.5f);
            else if (ph01 > 0.38f && ph01 < 0.62f) {
                g_lowOff = ema2(g_lowOff, lowNow, 2.5f);
                g_midOffFlux = ema2(g_midOffFlux, a.grpFlux[3], 2.5f);
            } else if (ph01 > 0.65f && ph01 < 0.88f)
                g_lowTail = ema2(g_lowTail, lowNow, 2.5f);
            if (ph01 < 0.18f)
                g_midOnFlux = ema2(g_midOnFlux, a.grpFlux[3], 2.5f);
            // snare phase: beat 3 only = half-time; beats 2/4 = backbeat
            g_halfEma *= expf(-dt / 9.0f);
            g_backEma *= expf(-dt / 9.0f);
            if (a.evSnare) {
                if (a.beatInBar == 2) g_halfEma = std::min(1.0f, g_halfEma + 0.45f);
                else if (a.beatInBar == 1 || a.beatInBar == 3)
                    g_backEma = std::min(1.0f, g_backEma + 0.45f);
            }
            float noiseRaw = clampf(a.grpFlux[5] * 0.9f + a.grpFlux[4] * 0.5f
                                    + clampf(a.centroid - 0.55f, 0.0f, 0.45f),
                                    0.0f, 1.0f);
            g_noiseEma = ema2(g_noiseEma, noiseRaw, 3.0f);
            float rollRaw2 = clampf((a.grpFlux[1] + a.grpFlux[2]) * 0.75f
                                    + clampf(a.onsetDensity / 4.0f, 0.0f, 1.0f) * 0.45f,
                                    0.0f, 1.0f);
            // rolling 16th bass only counts between kicks
            if (ph01 > 0.20f && ph01 < 0.90f)
                g_rollEma = ema2(g_rollEma, rollRaw2, 3.0f);
            if (!a.silent && g_eShort > 0.05f && a.beatIndex >= 12) {
                float dist = g_grpShort[2]
                           / (g_grpShort[0] + g_grpShort[1] + 0.01f);
                float fDist = clampf(dist * 1.35f, 0.0f, 1.0f);
                float fKick = clampf(kickShare * 2.2f, 0.0f, 1.0f);
                float fSub = clampf((g_grpShort[0] / grpSum) * 3.2f, 0.0f, 1.0f);
                float fOff = clampf(g_lowOff / (g_lowOn + 0.01f) * 0.85f, 0.0f, 1.0f);
                float fTail = clampf(g_lowTail / g_lowPeak * 1.25f, 0.0f, 1.0f);
                float fBounce = clampf(g_midOffFlux / (g_midOnFlux + 0.05f) * 0.55f
                                       + fOff * 0.35f, 0.0f, 1.0f);
                float fVocal = clampf((g_grpShort[3] / grpSum) * 3.4f, 0.0f, 1.0f);
                float fMelodic = clampf(((g_grpShort[3] + g_grpShort[4] * 0.6f)
                                         / grpSum) * 2.9f, 0.0f, 1.0f)
                               * (1.0f - a.screech * 0.55f);
                float fOnset = clampf(a.onsetDensity / 3.2f, 0.0f, 1.0f);
                float fHat = clampf(a.hatPulse * 0.7f
                                     + (g_grpShort[5] / grpSum) * 2.6f, 0.0f, 1.0f);
                float fSparse = clampf(1.0f - a.kickScore * 1.15f, 0.0f, 1.0f);
                a.fKick = fKick; a.fDist = fDist; a.fSub = fSub;
                a.fOffbeat = fOff; a.fRolling = g_rollEma;
                a.fHalf = g_halfEma; a.fBackbeat = g_backEma;
                a.fOnset = fOnset; a.fHat = fHat; a.fVocal = fVocal;
                a.fMelodic = clampf(fMelodic, 0.0f, 1.0f);
                a.fNoise = g_noiseEma; a.fTail = fTail; a.fBounce = fBounce;
                a.fSparseKick = fSparse;
                // zaag overlay: saturated saw tail between kicks
                float zaagRaw = clampf(fDist * 0.42f + fTail * 0.34f
                                       + clampf((g_grpShort[2] + g_grpShort[3] * 0.5f)
                                                / grpSum * 2.4f, 0.0f, 1.0f) * 0.24f,
                                       0.0f, 1.0f);
                if (a.bpm < 140.0f && a.bpm > 110.0f) zaagRaw *= 0.35f; // v12: zaag assessed 150-200 BPM (1271 tracks)
                a.zaag = ema2(a.zaag, zaagRaw, 4.0f);

                auto tri = [&](float bpmv, float c, float w) {
                    return clampf(1.0f - fabsf(bpmv - c) / w, 0.0f, 1.0f);
                };
                auto match = [&](float x, float t) {
                    return clampf(1.0f - fabsf(x - t), 0.0f, 1.0f);
                };
                auto hi = [&](float x, float t = 0.6f) {
                    return clampf((x - (t - 0.3f)) / 0.6f, 0.0f, 1.0f);
                };
                auto lo = [&](float x, float t = 0.4f) {
                    return clampf(((t + 0.3f) - x) / 0.6f, 0.0f, 1.0f);
                };
                float bpm = a.bpm;
                float bpm2 = bpm < 115.0f ? bpm * 2.0f : bpm; // alias
                float con = g_contrastEma, grv = g_grooveEma;
                float scr = a.screech;
                float sc[NGENRE] = {0};
                // v12 (RESEARCH.md ch.12): weights/centres re-fit on the
                // 1271-track / 120-genre assessment, aggregated to the
                // same 19 classes + ZAAG overlay (mapping table in
                // RESEARCH.md 12.3 / README). BPM coverage of the
                // assessed tracks (tri>0 for the mapped class) rose
                // 74.5% -> 83.2%. Key corrections vs v11: LOWTEMPO is
                // 150-165 (median 158), not ~145; DNB absorbs jungle/
                // footwork/halftime down to 160; GABBER absorbs happy/
                // makina/UK-hardcore 170-190; PSY absorbs dark/forest
                // 150-155; FUTURE_BASS absorbs trap/kawaii/midtempo
                // 90-160; HOUSE absorbs deep/slap/tropical/afro down
                // to ~110. Alias (bpm<115 doubled) is gated by
                // half-time/distortion evidence so tropical/synthwave/
                // midtempo at ~100-110 do not read as frenchcore.
                float aliasGate = bpm >= 115.0f ? 1.0f
                    : clampf(0.25f + 0.75f * std::max(g_halfEma,
                             std::max(fDist, a.zaag)), 0.0f, 1.0f);
                sc[GEN_HOUSE] = tri(bpm,123,10)*0.30f + hi(fVocal)*0.14f
                    + hi(grv)*0.14f + hi(g_backEma)*0.10f + lo(con)*0.08f
                    + lo(fDist)*0.12f + match(fOff,0.55f)*0.06f
                    + lo(scr)*0.06f;
                sc[GEN_PROGRESSIVE] = tri(bpm,127,8)*0.28f
                    + hi(a.fMelodic)*0.22f + hi(con)*0.14f
                    + match(grv,0.65f)*0.10f + lo(fDist)*0.10f
                    + hi(fVocal,0.5f)*0.08f + lo(scr)*0.08f;
                sc[GEN_BIGROOM] = tri(bpm,128,7)*0.30f + hi(con)*0.24f
                    + hi(fKick)*0.16f + lo(fOnset)*0.06f + lo(grv)*0.08f
                    + match(a.fMelodic,0.55f)*0.08f + lo(fVocal)*0.08f;
                sc[GEN_FUTURE_BOUNCE] = tri(bpm,127,9)*0.26f
                    + hi(fBounce)*0.30f + hi(fOff)*0.14f
                    + hi(a.fMelodic,0.6f)*0.12f + hi(con,0.6f)*0.10f
                    + lo(fDist)*0.08f;
                sc[GEN_TECH_HOUSE] = tri(bpm,126,7)*0.28f + hi(fOff)*0.16f
                    + hi(grv)*0.16f + hi(fHat)*0.10f + lo(a.fMelodic)*0.10f
                    + lo(con)*0.10f + match(fDist,0.45f)*0.10f;
                sc[GEN_TECHNO] = tri(bpm,131,13)*0.28f + hi(grv)*0.22f
                    + lo(con)*0.12f + lo(fVocal)*0.12f
                    + match(fDist,0.45f)*0.10f + hi(fTail,0.55f)*0.10f
                    + lo(a.fMelodic)*0.06f;
                sc[GEN_HARD_TECHNO] = tri(bpm,154,15)*0.30f
                    + hi(fDist)*0.20f + hi(grv)*0.16f + hi(fKick)*0.12f
                    + lo(fVocal)*0.10f + match(scr,0.4f)*0.08f
                    + hi(fTail,0.6f)*0.04f;
                sc[GEN_INDUSTRIAL] = tri(bpm,140,24)*0.22f
                    + hi(g_noiseEma)*0.30f + hi(fDist)*0.20f
                    + lo(a.fMelodic)*0.12f + lo(fVocal)*0.10f
                    + hi(fOnset,0.6f)*0.06f;
                sc[GEN_TRANCE] = tri(bpm,138,9)*0.28f + hi(fOff)*0.18f
                    + hi(a.fMelodic)*0.20f + hi(con)*0.16f + lo(fDist)*0.08f
                    + lo(g_rollEma,0.55f)*0.06f + hi(fVocal,0.5f)*0.04f;
                sc[GEN_PSY] = tri(bpm,145,15)*0.26f + hi(g_rollEma)*0.32f
                    + hi(fOff)*0.14f + hi(grv)*0.12f + lo(fVocal)*0.10f
                    + hi(fKick)*0.06f;
                sc[GEN_DUBSTEP] = tri(bpm2,141,10)*0.24f*aliasGate
                    + hi(g_halfEma)*0.26f + hi(fSub)*0.20f
                    + hi(fSparse)*0.12f + hi(fDist,0.55f)*0.10f
                    + lo(a.fMelodic,0.5f)*0.08f;
                sc[GEN_DNB] = tri(bpm,172,15)*0.28f + hi(g_backEma)*0.16f
                    + hi(fOnset)*0.16f + hi(fHat)*0.12f + hi(fSub,0.6f)*0.12f
                    + hi(fSparse,0.5f)*0.08f + lo(fDist)*0.08f;
                sc[GEN_FUTURE_BASS] = tri(bpm2,143,24)*0.20f*aliasGate
                    + hi(g_halfEma)*0.20f + hi(a.fMelodic)*0.22f
                    + hi(fVocal)*0.14f + hi(fSub,0.65f)*0.10f
                    + lo(fDist)*0.08f + hi(con)*0.06f;
                sc[GEN_HARDSTYLE] = tri(bpm,150,12)*0.28f + hi(fKick)*0.12f
                    + match(fDist,0.65f)*0.12f + match(scr,0.55f)*0.12f
                    + hi(a.fMelodic,0.65f)*0.16f + hi(con)*0.10f
                    + hi(fOff,0.55f)*0.06f + hi(fVocal,0.5f)*0.04f;
                sc[GEN_RAW] = tri(bpm,155,10)*0.26f + hi(fDist)*0.18f
                    + hi(scr)*0.22f + lo(a.fMelodic)*0.14f + hi(fKick)*0.06f
                    + hi(fTail,0.6f)*0.08f + hi(a.zaag,0.45f)*0.06f;
                sc[GEN_GABBER] = tri(bpm,180,24)*0.30f + hi(fDist)*0.18f
                    + hi(fKick)*0.16f + hi(fTail,0.65f)*0.12f
                    + lo(fOff,0.5f)*0.10f + lo(a.fMelodic)*0.08f
                    + hi(fOnset,0.55f)*0.06f;
                sc[GEN_FRENCHCORE] = tri(bpm2,200,18)*0.28f*aliasGate
                    + hi(fBounce)*0.22f + hi(fOff)*0.16f
                    + hi(a.fMelodic,0.55f)*0.14f + hi(fDist,0.65f)*0.10f
                    + lo(a.zaag,0.5f)*0.10f;
                // terror/speedcore (>220) fold into UPTEMPO via the
                // saturating speed term; tri alone would score them 0
                sc[GEN_UPTEMPO] = tri(bpm2,205,35)*0.24f*aliasGate
                    + clampf((bpm2-205.0f)/60.0f,0.0f,1.0f)*0.08f*aliasGate
                    + hi(a.zaag)*0.18f + hi(fDist)*0.16f
                    + hi(scr,0.6f)*0.12f + lo(a.fMelodic)*0.12f
                    + lo(fBounce,0.45f)*0.10f;
                sc[GEN_LOWTEMPO] = tri(bpm,158,18)*0.24f + hi(a.zaag)*0.34f
                    + hi(fDist)*0.16f + lo(a.fMelodic)*0.12f
                    + hi(fTail,0.65f)*0.14f;
                // low BPM confidence: trust tempo less, features more is
                // already encoded; just damp all scores toward neutral
                float confScale = 0.75f + 0.25f * a.bpmConf;
                for (int gi = 1; gi < NGENRE; gi++)
                    a.genreScore[gi] = ema2(a.genreScore[gi],
                                            sc[gi] * confScale, 6.0f);
                int best = GEN_UNKNOWN, second = GEN_UNKNOWN;
                for (int gi = 1; gi < NGENRE; gi++) {
                    if (a.genreScore[gi] > a.genreScore[best]) {
                        second = best; best = gi;
                    } else if (a.genreScore[gi] > a.genreScore[second]) {
                        second = gi;
                    }
                }
                a.genre2 = (Genre)second;
                a.genreConf = a.genreScore[best];
                // hysteresis: challenger must clearly beat the incumbent,
                // so the genre does not flap mid-track
                if (best != (int)a.genre && a.genreScore[best] > 0.34f
                    && (a.genre == GEN_UNKNOWN
                        || a.genreScore[best] > a.genreScore[a.genre] + 0.07f)) {
                    a.genre = (Genre)best;
                    logf_("genre -> %s %.2f (2nd %s %.2f bpm=%.0f conf=%.2f "
                          "kick=%.2f dist=%.2f sub=%.2f off=%.2f roll=%.2f "
                          "half=%.2f back=%.2f screech=%.2f vocal=%.2f "
                          "mel=%.2f noise=%.2f tail=%.2f bounce=%.2f zaag=%.2f)",
                          genreName(a.genre), a.genreScore[best],
                          genreName(a.genre2), a.genreScore[second],
                          a.bpm, a.bpmConf, fKick, fDist, fSub, fOff,
                          g_rollEma, g_halfEma, g_backEma, scr, fVocal,
                          a.fMelodic, g_noiseEma, fTail, fBounce, a.zaag);
                }
            }
        }
        // reserve: how much of the rig is released (1 = everything)
        float reserveTarget = 0.7f;
        switch (a.section) {
        case SEC_INTRO:  reserveTarget = 0.40f; break;
        case SEC_GROOVE: reserveTarget = genreParams(a.genre).grooveReserve; break;
        case SEC_BREAK:  reserveTarget = 0.22f; break; // v8: darker break = bigger drop
        case SEC_BUILD:  reserveTarget = 0.35f + 0.65f * a.buildProg; break;
        case SEC_DROP:   reserveTarget = 1.0f; break;
        case SEC_ANTI:   reserveTarget = 0.90f; break;
        case SEC_FINALE: reserveTarget = 1.0f; break;
        }
        a.reserve = ema2(a.reserve, reserveTarget, 0.8f);
    }

    // --- intensity target per state, fast attack / slow release ---
    float target = 0.3f;
    switch (a.state) {
    case ST_BREAK:  target = 0.10f + clampf(g_eShort * 1.2f, 0, 0.18f); break;
    case ST_BUILD: {
        float prog = clampf((float)buildDur / 8.0f, 0, 1);
        target = 0.40f + 0.55f * prog + clampf(g_eShort, 0, 0.4f) * 0.3f;
        break;
    }
    case ST_DROP:   target = 1.15f; break;
    case ST_NORMAL:
        target = 0.65f + clampf(g_eShort * 0.7f, 0, 0.45f);
        if (a.section == SEC_INTRO) target *= 0.72f;       // reserve in the intro
        else if (a.section == SEC_ANTI) target *= 0.92f;
        break;
    case ST_FINALE: target = 1.15f; break;
    }
    float k = target > a.intensity ? 1.0f - expf(-dt * 8.0f) : 1.0f - expf(-dt * 1.4f);
    a.intensity += (target - a.intensity) * k;
    a.level = clampf(g_eShort, 0, 1.2f);
}

// ---------------------------------------------------------------- palette / view mode
static void paletteRGB(int pal, int which, float& r, float& g, float& b) {
    // which: 0 primary, 1 secondary, 2 white-ish accent
    static const float cols[5][3][3] = {
        {{0.02f,1.00f,0.18f},{0.00f,0.80f,1.00f},{0.85f,1.00f,0.90f}}, // UMF green
        {{1.00f,0.03f,0.02f},{1.00f,0.55f,0.00f},{1.00f,0.90f,0.70f}}, // Defqon red/gold
        {{1.00f,0.02f,0.80f},{0.00f,0.85f,1.00f},{1.00f,0.85f,1.00f}}, // magenta/cyan
        {{0.05f,0.35f,1.00f},{0.45f,0.95f,1.00f},{0.95f,0.99f,1.00f}}, // ice
        {{1.00f,0.45f,0.00f},{0.55f,0.05f,1.00f},{1.00f,0.92f,0.80f}}, // sunset
    };
    const float* c = cols[((pal % 5) + 5) % 5][which % 3];
    r = c[0]; g = c[1]; b = c[2];
}
enum ViewMode { VM_LASER = 0, VM_BARS = 1, VM_LASER_BARS = 2, VM_FLASH = 3,
                VM_RIBBON = 4, VM_TERRAIN = 5, VM_WIRE = 6, VM_ORB = 7 };
static const int VM_COUNT = 8;
static int g_viewMode = VM_LASER;
static float g_modeLabelT = 3.0f; // seconds the mode dots stay visible
static const char* viewModeName(int m) {
    switch (m) {
    case VM_BARS: return "BARS";
    case VM_LASER_BARS: return "LASER+BARS";
    case VM_FLASH: return "FLASH";
    case VM_RIBBON: return "WAVE RIBBON";
    case VM_TERRAIN: return "TERRAIN";
    case VM_WIRE: return "WIREFRAME WAVE";
    case VM_ORB: return "ORB";
    default: return "LASER";
    }
}
static bool modeIsLaser(int m) { return m == VM_LASER || m == VM_LASER_BARS; }
// ORB color frozen at mode entry (one color per track, measured hue
// drift 0.34deg); shared with the backdrop glow via the CB so a
// palette auto-switch cannot recolor the glow behind a frozen ring.
static float g_orbCol[3] = {1.0f, 1.0f, 1.0f};
static bool modeIsBars(int m) { return m == VM_BARS || m == VM_LASER_BARS; }
static bool modeIsImage(int m) { return m >= VM_RIBBON; }
static double g_nowSec = 0; // seconds since start (set in main loop)

// Bar color presets (T key / GUI). TRAFFIC = green -> yellow -> red by
// absolute bar height (SoundCloud-style level meter).
enum BarColor { BC_PALETTE = 0, BC_TRAFFIC = 1, BC_GREEN = 2, BC_CYAN = 3,
                BC_MAGENTA = 4, BC_WHITE = 5, BC_ORANGE = 6, BC_BLUEPURPLE = 7 };
static const int BC_COUNT = 8;
static int g_barColor = BC_PALETTE;
static const char* barColorName(int c) {
    switch (c) {
    case BC_TRAFFIC: return "GREEN-YELLOW-RED";
    case BC_GREEN: return "GREEN";
    case BC_CYAN: return "CYAN";
    case BC_MAGENTA: return "MAGENTA";
    case BC_WHITE: return "WHITE";
    case BC_ORANGE: return "ORANGE";
    case BC_BLUEPURPLE: return "BLUE-PURPLE";
    default: return "PALETTE";
    }
}
// FLASH mode envelope: fast attack on loudness/kick, smooth release, so the
// whole screen breathes with the music instead of strobing.
static float g_flashEnv = 0.0f;
static float g_flashEnvSlow = 0.0f;
static void updateFlashEnv(float dt) {
    float target = clampf(0.12f + 0.95f * g_an.loud + 0.45f * g_an.kickPulse
                          + 0.25f * g_an.bass + 0.18f * g_an.hatPulse,
                          0.0f, 1.35f); // v21: hats tick the flash env
    float tau = target > g_flashEnv ? 0.035f : 0.22f;
    g_flashEnv += (target - g_flashEnv) * (1.0f - expf(-dt / tau));
    g_flashEnvSlow += (g_flashEnv - g_flashEnvSlow)
                    * (1.0f - expf(-dt / 1.4f));
}
// Spectrum history for TERRAIN (rows scroll toward the viewer).
static const int TERRAIN_ROWS = 46;
static const int TERRAIN_COLS = 160;
static float g_terrainHist[TERRAIN_ROWS][TERRAIN_COLS] = {};
static int g_terrainHead = 0; // ring: head = newest row
static float g_terrainTimer = 0;

// ---------------------------------------------------------------- spectrum bars
static const int NBARS = 128;
static float g_barRaw[NBARS] = {0};
static float g_barVal[NBARS] = {0};
static float g_barPeak[NBARS] = {0};
static float g_barHold[NBARS] = {0};
static void updateBars(float dt) {
    // terrain history push (~18 rows/s: mountains flow toward viewer)
    g_terrainTimer += dt;
    if (g_terrainTimer >= 0.024f) { // v15 faster flow
        g_terrainTimer = 0;
        g_terrainHead = (g_terrainHead + 1) % TERRAIN_ROWS;
        for (int i = 0; i < TERRAIN_COLS; i++) {
            float pos = (float)i / (TERRAIN_COLS - 1) * (NBARS - 1);
            int i0 = (int)pos, i1 = std::min(NBARS - 1, i0 + 1);
            g_terrainHist[g_terrainHead][i] =
                lerpf(g_barVal[i0], g_barVal[i1], pos - i0);
        }
    }
    for (int i = 0; i < NBARS; i++) {
        float v = g_barRaw[i];
        float tau = v > g_barVal[i] ? 0.028f : 0.16f; // fast attack, smooth release
        g_barVal[i] += (v - g_barVal[i]) * (1.0f - expf(-dt / tau));
        if (g_barVal[i] >= g_barPeak[i]) { g_barPeak[i] = g_barVal[i]; g_barHold[i] = 0.45f; }
        else if (g_barHold[i] > 0) g_barHold[i] -= dt;
        else g_barPeak[i] = std::max(g_barVal[i], g_barPeak[i] - dt * 0.42f);
    }
}

// ---------------------------------------------------------------- flash
// Full-screen flash, applied in the composite pass so the decay is a clean
// exponential with no afterimage. White flashes are rate-limited and capped
// (photosensitivity); beat color flashes stay modest.
struct Flash {
    float r = 1, g = 1, b = 1;
    float value = 0;
    float tau = 0.09f;
    double lastWhite = -10;
};
static Flash g_flash;
static void triggerFlash(double now, float r, float g, float b, float amp, float tau, bool white) {
    if (g_an.blackout) return;
    if (g_preDropDim < 0.20f) return; // v21: the blackout beat stays black
    amp *= g_brightness * g_master;
    amp *= 0.45f + 0.85f * g_an.loud; // v9: flashes follow loudness
    if (white) {
        if (now - g_flash.lastWhite < 0.25) return;      // max 4 white flashes / s
        amp = std::min(amp, 0.95f);
        g_flash.lastWhite = now;
    } else {
        amp = std::min(amp, 0.62f); // v8 color strobe headroom
    }
    if (amp < g_flash.value * 0.85f) return; // don't stomp a bigger flash
    g_flash.r = r; g_flash.g = g; g_flash.b = b;
    g_flash.value = amp;
    g_flash.tau = tau * clampf(128.0f / std::max(40.0f, g_an.bpm), 0.6f, 1.6f);
}
static void updateFlash(float dt) { g_flash.value *= expf(-dt / g_flash.tau); }

// ---------------------------------------------------------------- laser rig
// Beams are simulated on the CPU (origin / angle / length / intensity, each
// critically-damped) and drawn as additive quads with a volumetric falloff
// profile in the fragment shader. Pattern changes only move the targets, so
// every transition glides instead of snapping.
static float smoothDamp(float cur, float target, float& vel, float smoothTime, float dt) {
    smoothTime = std::max(0.0001f, smoothTime);
    float omega = 2.0f / smoothTime;
    float x = omega * dt;
    float expv = 1.0f / (1.0f + x + 0.48f * x * x + 0.235f * x * x * x);
    float change = cur - target;
    float temp = (vel + omega * change) * dt;
    vel = (vel - omega * temp) * expv;
    return target + (change + temp) * expv;
}
static float wrapAngleNear(float target, float cur) {
    while (target - cur > (float)PI) target -= 2.0f * (float)PI;
    while (target - cur < -(float)PI) target += 2.0f * (float)PI;
    return target;
}

static const int NBEAM = 48;          // 20 bottom + 20 top + 8 sides
static const int NSHEET = 6;
struct Beam {
    float ox = 0, oy = -1.02f, ovx = 0, ovy = 0;
    float angle = (float)PI / 2, angVel = 0;
    float len = 2.6f, lenVel = 0;
    float inten = 0, intenVel = 0;
    float width = 0.032f, widthVel = 0;
    int colorSel = 0;
};
struct Sheet {
    float ox = 0, oy = -1.02f, ovx = 0, ovy = 0;
    float angle = (float)PI / 2, angVel = 0;
    float halfAng = 0.16f, halfVel = 0;
    float len = 2.8f, lenVel = 0;
    float inten = 0, intenVel = 0;
    int colorSel = 0;
};
static Beam g_beams[NBEAM];
static Sheet g_sheets[NSHEET];
static int g_pattern = 12; // start sparse (CURTAIN), never radial
static const int NPATTERN = 71; // v22: 65 + 6 geometric figures (65-70)
static float g_phase = 0;        // pattern phase: pi/2 per beat, PLL-locked to the beat grid
static double g_beatClock = 0;   // smoothed beat count (PLL), for phase locking
static float g_explode = 0;      // drop explosion impulse 0..1
static int g_beatsSincePattern = 0;

static float aimAngle(float ox, float oy, float tx, float ty, float aspect) {
    return atan2f(ty - oy, (tx - ox) * aspect);
}

struct BeamTarget {
    float ox = 0, oy = -1.02f, angle = (float)PI / 2, len = 2.9f;
    float inten = 0, width = 0.032f;
    int colorSel = 0;
};
// 71 patterns (v22): 65 classic + 6 geometric (GEO POLYGON / STAR /
// CONCENTRIC / HONEYCOMB / TORUS KNOT / LISSAJOUS, indices 65-70).
// 65 patterns (v9): v8 set with ring/spiral/wing figures unified into
// CONE RING (4) and blink/chase-window figures unified into BEAT BLINK
// (24); the 14 freed slots carry new non-ring figures (sawtooth,
// zipper, domino, bounce arc, scissors, crown, waterfall, hourglass,
// bowtie, zigzag, arch, comet, EQ columns, crosshatch).
// drop-heavy variants (origin row / symmetry / stride / travel direction /
// blink figure differ materially per variant; contact-sheet IoU checked).
// Families avoid similar consecutive auto picks; pools give each section
// its vocabulary (convergence in BUILD only, explosion/cross in DROP).
static const char* PATTERN_NAMES[NPATTERN] = {
    "FAN SWEEP", "CROSS", "CONVERGE", "SHEET SCAN", "CONE RING", "WAVE",
    "BUILD BURST", "COUNTER FAN", "OPEN/CLOSE FAN", "ALTERNATE FAN",
    "SAWTOOTH WALL", "VERTICAL SHEET", "CURTAIN", "PINGPONG CHASE", "PYRAMID",
    "GRID", "SEARCHLIGHT", "X-CROSS",
    "HORIZON SHEETS", "COLUMN WALL", "PARALLEL WALL", "SIDE OPPOSE",
    "HEAD-ON FANS", "STAIRCASE", "BEAT BLINK", "ZIPPER TEETH",
    "DOMINO FALL", "DIAGONAL RAIN",
    "BOUNCE ARC", "SPLIT OPEN", "ROTOR CROSS", "DOUBLE FAN",
    "FAN TRIDENT", "FAN QUAD SNAP", "FAN TOP DIVE", "FAN MIRROR WAR",
    "FAN SIDE CLAW", "FAN COUNTER HELIX",
    "CROSSFIRE LOW", "CROSSFIRE HIGH", "CROSS STEP", "X SLASH LEFT",
    "X SLASH RIGHT",
    "WALL TILT HARD", "WALL COLUMNS FAST", "WALL HORIZON DROP",
    "WALL VERTICAL RAIN", "WALL PULSE GATE",
    "CHASE L2R HARD", "CHASE R2L HARD", "CHASE CENTER OUT",
    "CHASE EDGES IN", "CHASE BOUNCE DROP",
    "SCISSORS PAIRS", "CROWN SPIKES", "WATERFALL CASCADE",
    "HOURGLASS WAIST", "BOWTIE SIDES",
    "ZIGZAG FENCE", "ARCH BRIDGE", "COMET TAILS",
    "EQ PULSE COLUMNS",
    "SPLIT V DROP", "SPLIT INVERTED V", "CROSSHATCH WEAVE",
    "GEO POLYGON", "GEO STAR", "GEO CONCENTRIC", "GEO HONEYCOMB",
    "GEO TORUS KNOT", "GEO LISSAJOUS"
};
static const wchar_t* PATTERN_NAMES_W[NPATTERN] = {
    L"FAN SWEEP", L"CROSS", L"CONVERGE", L"SHEET SCAN", L"CONE RING", L"WAVE",
    L"BUILD BURST", L"COUNTER FAN", L"OPEN/CLOSE FAN", L"ALTERNATE FAN",
    L"SAWTOOTH WALL", L"VERTICAL SHEET", L"CURTAIN", L"PINGPONG CHASE", L"PYRAMID",
    L"GRID", L"SEARCHLIGHT", L"X-CROSS",
    L"HORIZON SHEETS", L"COLUMN WALL", L"PARALLEL WALL", L"SIDE OPPOSE",
    L"HEAD-ON FANS", L"STAIRCASE", L"BEAT BLINK", L"ZIPPER TEETH",
    L"DOMINO FALL", L"DIAGONAL RAIN",
    L"BOUNCE ARC",
    L"SPLIT OPEN",
    L"ROTOR CROSS",
    L"DOUBLE FAN",
    L"FAN TRIDENT",
    L"FAN QUAD SNAP",
    L"FAN TOP DIVE",
    L"FAN MIRROR WAR",
    L"FAN SIDE CLAW",
    L"FAN COUNTER HELIX",
    L"CROSSFIRE LOW",
    L"CROSSFIRE HIGH",
    L"CROSS STEP",
    L"X SLASH LEFT",
    L"X SLASH RIGHT",
    L"WALL TILT HARD",
    L"WALL COLUMNS FAST",
    L"WALL HORIZON DROP",
    L"WALL VERTICAL RAIN",
    L"WALL PULSE GATE",
    L"CHASE L2R HARD",
    L"CHASE R2L HARD",
    L"CHASE CENTER OUT",
    L"CHASE EDGES IN",
    L"CHASE BOUNCE DROP",
    L"SCISSORS PAIRS",
    L"CROWN SPIKES",
    L"WATERFALL CASCADE",
    L"HOURGLASS WAIST",
    L"BOWTIE SIDES",
    L"ZIGZAG FENCE",
    L"ARCH BRIDGE",
    L"COMET TAILS",
    L"EQ PULSE COLUMNS",
    L"SPLIT V DROP",
    L"SPLIT INVERTED V",
    L"CROSSHATCH WEAVE",
    L"GEO POLYGON", L"GEO STAR", L"GEO CONCENTRIC", L"GEO HONEYCOMB",
    L"GEO TORUS KNOT", L"GEO LISSAJOUS"
};
// family: 0 fan, 1 cross, 2 converge(radial), 3 sheet, 4 ring, 5 wave,
// 6 burst(radial), 7 grid/geo, 8 parallel, 9 oppose, 10 chase,
// 11 step/blink, 12 (unused), 13 diagonal, 14 split, 15 rotor, 16 geo
static const int PATTERN_FAMILY[NPATTERN] = {
    0,1,2,3,4,5,6,0,
    0,9,5,3,3,10,7,7,
    8,1,3,8,8,9,9,11,
    11,7,11,13,10,14,15,0,
    0,0,0,0,0,0,1,1,
    1,1,1,8,8,8,8,8,
    10,10,10,10,10,1,0,8,
    1,9,11,7,13,8,14,14,
    7,16,16,16,16,16,16,
};
// Section permission mask (v7): radial convergence (2 CONVERGE,
// 6 BUILD BURST) is BUILD-ONLY. The photo that prompted v7 was that
// radial white-out running outside a build; it must never recur.
// bits: INTRO 1, GROOVE 2, BREAK 4, BUILD 8, DROP 16, ANTI 32, FINALE 64
static const int PATTERN_SECTIONS[NPATTERN] = {
    42,112,8,7,114,43,8,114,
    114,42,114,15,7,26,26,7,
    82,112,7,26,114,58,26,58,
    114,112,114,47,112,90,114,58,
    112,80,112,48,80,112,80,112,
    48,80,80,112,80,48,112,80,
    80,80,112,112,80,80,112,48,
    112,80,112,50,112,82,80,112,
    112,123,122,127,127,126,127,
};
// Per-pattern density caps: black space is part of the design. No
// pattern may light the whole rig; section caps multiply further.
static const float PATTERN_MAXLIT[NPATTERN] = {
    0.42f,0.40f,0.42f,0.22f,0.34f,0.38f,0.44f,0.36f,
    0.44f,0.44f,0.46f,0.34f,0.46f,0.42f,0.46f,0.36f,
    0.16f,0.40f,0.14f,0.48f,0.44f,0.40f,0.46f,0.46f,
    0.44f,0.48f,0.46f,0.42f,0.42f,0.48f,0.40f,0.50f,
    0.52f,0.50f,0.48f,0.56f,0.44f,0.54f,0.48f,0.48f,
    0.44f,0.42f,0.42f,0.56f,0.54f,0.40f,0.50f,0.52f,
    0.38f,0.38f,0.44f,0.44f,0.46f,0.50f,0.48f,0.46f,
    0.42f,0.30f,0.50f,0.46f,0.40f,0.50f,0.50f,0.50f,
    0.48f,0.95f,0.95f,0.95f,0.95f,0.95f,0.95f,
};
static const float PATTERN_WIDTH[NPATTERN] = {
    1.00f,0.90f,0.80f,1.10f,0.90f,0.95f,0.80f,0.95f,
    1.00f,0.95f,0.95f,1.05f,1.00f,0.90f,0.90f,0.85f,
    1.25f,0.95f,1.10f,0.90f,0.95f,0.95f,0.95f,0.90f,
    1.00f,0.95f,0.95f,0.85f,1.00f,1.05f,1.10f,1.00f,
    1.10f,1.05f,1.10f,1.00f,1.15f,1.00f,1.05f,1.05f,
    1.05f,1.05f,1.05f,1.15f,1.05f,1.10f,0.95f,1.10f,
    1.05f,1.05f,1.10f,1.10f,1.15f,1.00f,1.00f,1.00f,
    1.00f,1.15f,1.00f,0.95f,1.05f,1.00f,1.10f,1.10f,
    0.95f,0.85f,0.90f,0.80f,0.80f,0.75f,0.70f,
};
static const float PATTERN_AMP[NPATTERN] = {
    1.00f,1.00f,0.95f,0.90f,1.00f,0.95f,0.95f,1.00f,
    1.00f,1.00f,1.15f,0.90f,0.95f,1.00f,1.00f,0.90f,
    1.35f,1.05f,0.90f,0.95f,1.00f,1.00f,1.00f,1.05f,
    1.10f,1.20f,1.15f,0.95f,1.20f,1.15f,1.20f,1.10f,
    1.20f,1.25f,1.20f,1.15f,1.25f,1.15f,1.20f,1.20f,
    1.20f,1.20f,1.20f,1.15f,1.20f,1.15f,1.10f,1.25f,
    1.25f,1.25f,1.25f,1.25f,1.25f,1.25f,1.25f,1.15f,
    1.25f,1.35f,1.25f,1.15f,1.20f,1.20f,1.25f,1.25f,
    1.25f,1.15f,1.20f,1.10f,1.10f,1.15f,1.10f,
};
static const float PATTERN_LEN[NPATTERN] = {
    0.92f,0.95f,0.80f,0.95f,0.62f,0.90f,0.72f,0.88f,
    0.90f,0.88f,0.92f,0.92f,0.88f,0.85f,0.85f,0.92f,
    1.00f,0.95f,0.95f,0.92f,0.92f,0.88f,0.82f,0.90f,
    0.90f,0.92f,0.92f,0.85f,0.90f,0.92f,0.80f,0.90f,
    0.92f,0.90f,0.92f,0.88f,0.85f,0.88f,0.95f,0.95f,
    0.95f,0.95f,0.95f,0.92f,0.92f,0.90f,0.92f,0.92f,
    0.92f,0.92f,0.92f,0.92f,0.92f,0.92f,0.90f,0.80f,
    0.95f,1.00f,0.90f,0.90f,0.70f,0.85f,0.92f,0.92f,
    0.92f,1.00f,1.00f,1.00f,1.00f,1.00f,1.00f,
};
static bool patternAllowed(int pat, Section sec) {
    return (PATTERN_SECTIONS[pat] & (1 << (int)sec)) != 0;
}
static std::deque<int> g_patternHistory; // last picks, for novelty scoring

// Compute per-beam targets for the current pattern. Coordinates are NDC
// (x,y in -1..1); angles live in aspect-corrected space.
static void computeTargets(float aspect, BeamTarget* bt, BeamTarget* st) {
    Analysis& a = g_an;
    float ph = g_phase;
    float inten = a.intensity;
    float pulse = a.pulse;
    bool drop = a.state == ST_DROP || a.state == ST_FINALE;
    bool brk = a.state == ST_BREAK;
    float baseAmp = brk ? 0.30f : (a.state == ST_BUILD ? 0.55f + 0.70f * inten
                        : (drop ? 1.55f : 1.05f)); // v8 club peaks
    baseAmp *= PATTERN_AMP[g_pattern];
    baseAmp *= 0.82f + 0.36f * g_aggression;
    baseAmp *= 0.58f + 0.42f * a.reserve;   // reserve: hold back until the drop
    baseAmp *= g_gapDim * g_preDropDim;     // gap freeze + blackout beat
    // v9 loudness: quiet = dim, loud = dazzling; impact/duck impulses
    baseAmp *= (0.45f + 0.85f * a.loud)
             * (1.0f + 0.50f * a.loudImpact)
             * (1.0f - 0.55f * a.loudDuck);
    GenreParams gp = genreParams(a.genre);
    // drop breathing (R7): bars 1-2 full release, bars 3-4 pull back to
    // the genre depth and swap color roles, next cycle re-ignites
    // (laser only for the first half of the chorus)
    float breath = 1.0f;
    bool breathSwap = false;
    if (a.state == ST_DROP) {
        int barInCycle = (int)a.dropBar % 4;
        breath = barInCycle < 2 ? 1.0f : gp.breath;
        breathSwap = barInCycle >= 2;
    }
    baseAmp *= breath;
    float kick = a.kickPulse, snare = a.snarePulse;
    float beatBoost = brk ? (0.72f + 0.35f * kick)
                          : (0.42f + 1.25f * kick + 0.45f * a.fill); // peak/trough contrast
    float width = (0.024f + 0.013f * inten + 0.016f * kick)
                * (0.90f + 0.18f * g_aggression) * PATTERN_WIDTH[g_pattern];
    // build narrows the beams (convergence), drop widens them (release);
    // low-band body (reverse bass / distorted tail) thickens them (R5/R12)
    if (a.state == ST_BUILD) width *= 1.0f - 0.42f * a.buildProg; // tighten into the drop
    else if (drop) width *= 1.35f; // fat beams at full release
    else if (brk) width *= 0.72f;  // thin in the break
    width *= 1.0f + clampf(a.grp[2], 0.0f, 1.0f) * 0.25f;
    width *= 0.75f + 0.55f * a.loud; // v9: beams fatten with loudness
    width *= 1.0f + 0.28f * a.zaag; // v11: zaag saw tail = fat, snarling beams

    for (int i = 0; i < NBEAM; i++) {
        BeamTarget& T = bt[i];
        int group = i < 20 ? 0 : (i < 40 ? 1 : 2);       // bottom / top / sides
        int gi = group == 0 ? i : (group == 1 ? i - 20 : i - 40);
        float fx = group == 2 ? 0.0f : -0.96f + 1.92f * gi / 19.0f;   // -0.96..0.96
        float fy = group == 2 ? -0.84f + 1.68f * (gi % 4) / 3.0f : 0.0f;
        float side = (group == 2 && gi >= 4) ? 1.0f : -1.0f;
        T.ox = group == 0 || group == 1 ? fx : side * 1.02f;
        T.oy = group == 0 ? -1.02f : (group == 1 ? 1.02f : fy);
        T.angle = (float)PI / 2;
        T.len = 2.9f * PATTERN_LEN[g_pattern];
        T.width = width;
        // color budget (R8/R19): dominant / accent / white punctuation,
        // never a 50/50 split; white beams only in drop/finale.
        // 2-color swap cue (R9) exchanges dominant and accent roles.
        {
            float rank = ((i * 13) % NBEAM) / (float)NBEAM;
            float whiteFrac = drop ? 0.05f : 0.0f;
            float accentFrac = 1.0f - gp.mono - whiteFrac;
            T.colorSel = rank < gp.mono ? 0
                       : (rank < gp.mono + accentFrac ? 1 : 2);
            if (T.colorSel < 2 && (g_colorSwap != breathSwap))
                T.colorSel = 1 - T.colorSel;
        }
        float amp = baseAmp * beatBoost;
        // v21 mid voice (snare/lead onsets) lifts the accent beams
        if (T.colorSel == 1)
            amp *= 0.85f + 0.75f * a.midOnset;

        // how many beams are lit: section reserve (smooth via intensity
        // spring). BUILD adds beams bar by bar as buildProg grows.
        float litFrac = 0.78f;
        switch (a.section) {
        case SEC_INTRO:  litFrac = 0.32f; break;
        case SEC_GROOVE: litFrac = 0.62f; break;
        case SEC_BREAK:  litFrac = 0.08f; break;
        case SEC_BUILD: {
            // staged addition (R5): 4 quantized stages, like a snare
            // roll doubling, instead of a smooth ramp. v21 denser:
            // the build now visibly fills the rig toward the drop
            static const float stageLit[4] = {0.22f, 0.42f, 0.64f, 0.86f};
            int stage = std::min(3, (int)(a.buildProg * 4.0f));
            litFrac = stageLit[stage];
            break;
        }
        case SEC_ANTI:   litFrac = 0.78f; break;
        case SEC_DROP:   litFrac = 0.88f; break;
        default:         litFrac = 0.92f; break; // FINALE
        }
        if (a.state == ST_DROP && (int)a.dropBar % 4 >= 2)
            litFrac = gp.breath < 0.75f ? 0.55f : 0.68f;
        litFrac *= 0.55f + 0.65f * a.loud; // v9: sparse when quiet, dense when loud
        // per-pattern cap: black space survives even at full release
        // v21: the per-pattern cap also opens up through the build
        // (x1.0 -> x1.55), else the denser stages above would be
        // clipped back to the old density by the cap
        float capMul = drop ? 1.30f
                     : (a.state == ST_BUILD
                        ? 1.0f + 0.55f * a.buildProg : 1.0f);
        litFrac = std::min(litFrac, PATTERN_MAXLIT[g_pattern] * capMul);
        // evenly interleaved lit order across the whole rig
        float order = ((i * 17) % NBEAM) / (float)NBEAM;
        float lit = order < litFrac ? 1.0f : 0.0f;
        if (brk) lit = (group == 0 && gi % 4 == 0) ? 1.0f : 0.0f;
        else if (!drop && group == 1 && gi % 5 == 4) lit = std::min(lit, 0.25f);

        // Bar choreography helpers: discrete beat steps, not free sway.
        // stepPos advances one unit per beat (quantized landing points);
        // barStep is the beat inside the bar for 1-2-3-4 figures.
        float stepPos = (float)(a.beatIndex % 16) + a.beatPhase;
        int barStep = a.beatInBar;
        // v22 geometric figures (65-70): beams become exact line
        // segments between shape vertices. Coordinates here are in
        // height units (x divided by aspect on store) so polygons
        // stay regular on a 16:9 projector. Post layers below must
        // not bend these segments (geo exemptions).
        const bool geo = g_pattern >= 65;
        const float beatFloat = (float)a.beatIndex + a.beatPhase;
        const int barIdx = a.beatIndex / 4;
        auto seg = [&](float x0, float y0, float x1, float y1) {
            T.ox = x0 / aspect; T.oy = y0 + 0.02f;
            T.angle = atan2f(y1 - y0, x1 - x0);
            T.len = sqrtf((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0));
            lit = 1.0f;
        };
        auto vtx = [](float cx, float cy, float r, float ang,
                      float& x, float& y) {
            x = cx + r * cosf(ang); y = cy + r * sinf(ang);
        };
        switch (g_pattern) {
        case 0: { // FAN SWEEP: bottom fan only, sparse, kick opens it
            float spread = 0.16f + 0.16f * inten + 0.16f * kick
                         + a.screechFan * 0.45f;
            if (group == 0) T.angle = (float)PI / 2 + sinf(ph * 0.5f) * 0.42f - fx * spread;
            else lit = 0.0f;
            break;
        }
        case 1: { // CROSS: sparse diagonals crossing, top/bottom only
            float sweep = sinf(ph * 0.5f) * 0.22f;
            if (gi % 2 == 1 || group == 2) lit = 0.0f;
            if (group == 0) T.angle = aimAngle(T.ox, T.oy, -fx * 0.92f + sweep, 1.08f, aspect);
            else if (group == 1) T.angle = aimAngle(T.ox, T.oy, -fx * 0.92f - sweep, -1.08f, aspect);
            break;
        }
        case 2: { // CONVERGE (BUILD only): everything tightens to center,
                  // stage by stage, each kick squeezes it further
            float tighten = 0.35f + 0.65f * a.buildProg;
            T.angle = aimAngle(T.ox, T.oy, 0.0f, 0.05f, aspect);
            float sgn = fx >= 0 ? 1.0f : -1.0f;
            if (group == 2) sgn = side;
            T.angle += sgn * (1.0f - tighten) * 0.30f;   // loose -> locked
            T.angle -= sgn * kick * 0.05f;               // kick squeeze
            T.len = (1.7f + 1.1f * a.buildProg) * PATTERN_LEN[g_pattern] / 0.80f;
            amp *= 0.75f + 0.55f * a.buildProg;
            break;
        }
        case 3: { // SHEET SCAN: sheets do the work, beams nearly off
            if (group == 2) {
                T.oy = fy + sinf(ph * 0.5f + (gi % 4) * 0.55f) * 0.10f;
                T.angle = side < 0 ? 0.0f : (float)PI;
                lit = 1.0f;
            } else lit = 0.0f;
            amp *= 0.8f;
            break;
        }
        case 4: { // CONE RING: sparse hollow ring, short outward spokes
            lit = (i % 3 == 0) ? 1.0f : 0.0f;
            float ang = ph * 0.5f + i * (2.0f * (float)PI / NBEAM);
            float rx = 0.40f / std::max(aspect, 1.0f), ry = 0.36f;
            T.ox = cosf(ang) * rx;
            T.oy = 0.04f + sinf(ang) * ry;
            T.angle = ang;
            T.len = 1.25f + 0.45f * kick;
            break;
        }
        case 5: { // WAVE: bottom wave, top answers half a bar later
            if (group == 2) lit = 0.0f;
            float w = sinf(ph * 1.0f + fx * 1.6f) * 0.45f;
            if (group == 0) T.angle = (float)PI / 2 + w;
            else { T.angle = -(float)PI / 2 + sinf(ph * 1.0f + fx * 1.6f + (float)PI) * 0.45f; amp *= 0.45f; }
            break;
        }
        case 6: { // BUILD BURST (BUILD only): radial spokes lengthen and
                  // brighten per stage; the drop head explodes out of it
            if (i % 2 == 1) lit = 0.0f;
            T.ox = 0.0f; T.oy = 0.02f;
            T.angle = ph * 0.25f + i * (2.0f * (float)PI / NBEAM);
            T.len = 0.85f + 1.35f * a.buildProg + 0.35f * kick;
            amp *= 0.65f + 0.70f * a.buildProg;
            break;
        }
        case 8: { // OPEN/CLOSE FAN: top+bottom, center gap stays black
            if (group == 2 || fabsf(fx) < 0.22f) lit = 0.0f;
            float open = 0.08f + 0.34f * kick + a.screechFan * 0.28f
                       + 0.25f * (0.5f + 0.5f * sinf(ph * 1.0f));
            if (group == 0) T.angle = (float)PI / 2 - fx * open;
            else if (group == 1) { T.angle = -(float)PI / 2 + fx * open; amp *= 0.6f; }
            break;
        }
        case 9: { // ALTERNATE FAN: left/right halves trade on each beat
            if (group == 2) lit = 0.0f;
            bool leftTurn = (barStep % 2 == 0);
            bool mine = (fx < 0) == leftTurn;
            float dir = fx < 0 ? 1.0f : -1.0f;
            if (group == 0) T.angle = (float)PI / 2 + dir * (mine ? 0.55f : 0.12f) + fx * 0.30f;
            else { T.angle = -(float)PI / 2 - dir * (mine ? 0.55f : 0.12f) + fx * 0.30f; amp *= 0.55f; }
            amp *= mine ? 1.15f : 0.35f;
            break;
        }
        case 10: { // SAWTOOTH WALL: quantized saw angle across the row,
                   // teeth travel one step per beat (not a smooth wave)
            if (group == 2) lit = 0.0f;
            float saw = fmodf((fx + 1.0f) * 1.5f - stepPos * 0.25f, 1.0f);
            if (saw < 0.0f) saw += 1.0f;
            float tilt = (floorf(saw * 4.0f) / 3.0f - 0.5f) * 1.45f;
            if (group == 0) T.angle = (float)PI / 2 + tilt;
            else { T.angle = -(float)PI / 2 - tilt; amp *= 0.55f; }
            amp *= 0.75f + 0.70f * kick;
            break;
        }
        case 11: { // VERTICAL SHEET: a scanning cluster of columns
            if (group == 2) lit = 0.0f;
            float scan = sinf(ph * 0.5f) * 0.62f;
            if (fabsf(fx - scan) > 0.42f) lit = 0.0f;
            T.angle = group == 0 ? (float)PI / 2 : -(float)PI / 2;
            if (group == 1) amp *= 0.5f;
            break;
        }
        case 12: { // CURTAIN: bottom rippling curtain only
            if (group != 0) lit = 0.0f;
            T.angle = (float)PI / 2 + sinf(ph * 1.0f + fx * 4.2f) * 0.22f;
            T.oy = -1.02f + 0.04f * sinf(ph * 1.0f + fx * 4.2f + 1.57f);
            break;
        }
        case 13: { // PINGPONG CHASE: bottom beams track a point that
                   // lands left/right on alternate beats
            if (group != 0) lit = 0.0f;
            float tri = 2.0f * fabsf(2.0f * fmodf(stepPos / 4.0f, 1.0f) - 1.0f) - 1.0f;
            float tx = tri * 0.85f;
            float ty = 0.55f + 0.30f * sinf(ph * 1.0f);
            T.angle = aimAngle(T.ox, T.oy, tx, ty, aspect);
            amp *= 0.75f + 0.55f * kick;
            break;
        }
        case 14: { // PYRAMID: three apexes from the bottom row only
            if (group != 0) lit = 0.0f;
            static const float apex[3] = {-0.62f, 0.0f, 0.62f};
            int ai = gi * 3 / 20;
            T.angle = aimAngle(T.ox, T.oy, apex[ai], 0.82f, aspect);
            T.angle += sinf(ph * 0.5f) * 0.04f;
            break;
        }
        case 15: { // GRID: sparse lattice, every 3rd column + side rows
            if (group == 0) { T.angle = (float)PI / 2; if (gi % 3 != 0) lit = 0.0f; }
            else if (group == 1) { T.angle = -(float)PI / 2; if (gi % 3 != 1) lit = 0.0f; amp *= 0.6f; }
            else { T.angle = side < 0 ? 0.0f : (float)PI;
                   lit = (gi % 4 == 0 || gi % 4 == 3) ? 1.0f : 0.0f; amp *= 0.75f; }
            T.angle += sinf(ph * 0.5f) * 0.05f;
            break;
        }
        case 16: { // SEARCHLIGHT: one tight cluster sweeping in unison
            lit = (group == 0 && gi >= 7 && gi <= 12) ? 1.0f : 0.0f;
            float sweep = sinf(ph * 0.5f) * 0.80f;
            T.angle = (float)PI / 2 + sweep + (gi - 9.5f) * 0.035f;
            amp *= 0.85f + 0.50f * kick;
            break;
        }
        case 17: { // X-CROSS: corner thirds only, hard X, center black
            if (group == 2 || (gi >= 6 && gi <= 13)) lit = 0.0f;
            float tx = fx < 0 ? 0.98f : -0.98f;
            if (group == 0) T.angle = aimAngle(T.ox, T.oy, tx, 1.08f, aspect);
            else if (group == 1) T.angle = aimAngle(T.ox, T.oy, tx, -1.08f, aspect);
            T.angle += kick * 0.04f * (fx < 0 ? 1.0f : -1.0f);
            break;
        }
        case 18: { // HORIZON SHEETS: horizontal lines stepping per beat
            if (group != 2) lit = 0.0f;
            int row = gi % 4;
            float base = -0.66f + row * 0.44f;
            float stepOff = ((barStep + row) % 4 - 1.5f) * 0.07f;
            T.oy = base + stepOff + kick * 0.03f;
            T.angle = side < 0 ? 0.0f : (float)PI;
            T.len = 1.15f; // center gap: horizon bars, not full sheets
            lit = group == 2 ? 1.0f : 0.0f;
            amp *= 0.85f;
            break;
        }
        case 19: { // COLUMN WALL: vertical columns, lit window steps
                   // across one column-group per beat
            if (group == 2) lit = 0.0f;
            int colGroup = gi / 5;               // 0..3 across the row
            bool active = colGroup == barStep || colGroup == (barStep + 1) % 4;
            T.angle = group == 0 ? (float)PI / 2 : -(float)PI / 2;
            if (group == 1) amp *= 0.45f;
            amp *= active ? 1.20f : 0.22f;
            T.len *= active ? 1.0f : 0.62f;
            break;
        }
        case 20: { // PARALLEL WALL: all beams parallel, unison tilt
                   // snaps to a new angle each bar, kicks punch length
            if (group == 2) lit = 0.0f;
            static const float tilts[4] = {-0.90f, 0.45f, -0.35f, 0.75f};
            float tilt = tilts[(a.beatIndex / 4) % 4];
            if (group == 0) T.angle = (float)PI / 2 + tilt;
            else { T.angle = -(float)PI / 2 + tilt; amp *= 0.55f; }
            T.len *= 0.82f + 0.30f * kick;
            break;
        }
        case 21: { // SIDE OPPOSE: left/right fans face off, trade beats
            if (group != 2) lit = 0.0f;
            bool leftTurn = (barStep % 2 == 0);
            bool mine = (side < 0) == leftTurn;
            float spread = 0.25f + 0.45f * kick + a.screechFan * 0.3f;
            T.angle = (side < 0 ? 0.0f : (float)PI)
                    + (fy) * spread * (side < 0 ? 1.0f : -1.0f);
            lit = group == 2 ? 1.0f : 0.0f;
            amp *= mine ? 1.25f : 0.45f;
            break;
        }
        case 22: { // HEAD-ON FANS: top and bottom narrow fans collide
                   // at center, gap breathes with the kick
            if (group == 2) lit = 0.0f;
            float spread = 0.18f + 0.22f * inten;
            if (group == 0) T.angle = (float)PI / 2 - fx * spread;
            else T.angle = -(float)PI / 2 + fx * spread;
            T.len = (1.55f + 0.55f * kick + 0.35f * a.buildProg)
                  * PATTERN_LEN[g_pattern] / 0.82f;
            break;
        }
        case 23: { // STAIRCASE: quantized angle steps climb across the
                   // row, one step per beat, fill accelerates the climb
            if (group == 2) lit = 0.0f;
            float climb = fmodf(stepPos * (1.0f + a.fill * 1.5f), 8.0f) / 8.0f;
            float local = clampf((fx + 1.0f) * 0.5f - climb + 0.5f, 0.0f, 1.0f);
            float ang = -0.70f + 1.40f * floorf(local * 5.0f) / 5.0f;
            if (group == 0) T.angle = (float)PI / 2 + ang;
            else { T.angle = -(float)PI / 2 - ang; amp *= 0.35f; }
            amp *= 0.70f + 0.60f * kick;
            break;
        }
        case 24: { // BEAT BLINK: static geometry, halves blink on beats
                   // 1: left 2: right 3: both 4: center (bar figure)
            if (group == 2) lit = 0.0f;
            bool on = false;
            if (barStep == 0) on = fx < 0;
            else if (barStep == 1) on = fx >= 0;
            else if (barStep == 2) on = true;
            else on = fabsf(fx) < 0.45f;
            if (group == 0) T.angle = (float)PI / 2 - fx * 0.10f;
            else { T.angle = -(float)PI / 2 + fx * 0.10f; amp *= 0.6f; }
            amp *= on ? (0.55f + 0.95f * kick) : 0.05f;
            break;
        }
        case 25: { // ZIPPER TEETH: alternating teeth interlock; the
                   // zip closes harder on every kick
            if (group == 2) lit = 0.0f;
            float tooth = (gi % 2 == 0) ? 1.0f : -1.0f;
            float bite = tooth * (0.30f + 0.38f * kick);
            if (group == 0) T.angle = (float)PI / 2 + bite - fx * 0.08f;
            else { T.angle = -(float)PI / 2 - bite + fx * 0.08f; amp *= 0.60f; }
            amp *= 0.80f + 0.65f * kick;
            break;
        }
        case 26: { // DOMINO FALL: columns topple in sequence across
                   // the row, one wave per bar, landing on the head
            if (group == 2) lit = 0.0f;
            float local = fmodf(stepPos * 0.25f + (fx + 1.0f) * 0.5f, 1.0f);
            float tilt = -0.85f + 1.70f * (floorf(local * 4.0f) / 3.0f);
            if (group == 0) T.angle = (float)PI / 2 + tilt;
            else { T.angle = -(float)PI / 2 + tilt; amp *= 0.45f; }
            amp *= 0.70f + 0.75f * kick;
            break;
        }
        case 27: { // DIAGONAL RAIN: parallel diagonals falling in
                   // beat steps, hat ticks sparkle the leading edge
            if (group == 2) lit = 0.0f;
            float fall = fmodf(stepPos * 0.5f + (fx + 1.0f), 2.0f);
            if (group == 0) { T.angle = (float)PI / 2 + 0.62f; T.oy = -1.02f + fall * 0.18f; }
            else { T.angle = -(float)PI / 2 + 0.62f; amp *= 0.65f; }
            amp *= 0.75f + 0.45f * a.hatPulse;
            break;
        }

        case 28: { // BOUNCE ARC: bottom rig tracks a point bouncing
                   // along a parabola, touching down on alternate beats
            if (group != 0) lit = 0.0f;
            float bt2 = fmodf(stepPos, 2.0f) / 2.0f;      // 0..1 per 2 beats
            float tx = -0.85f + 1.70f * bt2;
            float ty = 0.05f + 2.6f * bt2 * (1.0f - bt2); // parabola apex
            T.angle = aimAngle(T.ox, T.oy, tx, ty, aspect);
            amp *= 0.75f + 0.80f * kick;
            break;
        }
        case 29: { // SPLIT OPEN: halves part from a black center seam,
                   // seam widens on the kick
            if (group == 2) lit = 0.0f;
            float seam = 0.10f + 0.28f * kick;
            if (fabsf(fx) < seam) lit = 0.0f;
            float sgn = fx < 0 ? -1.0f : 1.0f;
            if (group == 0) T.angle = aimAngle(T.ox, T.oy, sgn * 1.15f, 0.95f, aspect);
            else { T.angle = aimAngle(T.ox, T.oy, sgn * 1.15f, -0.95f, aspect); amp *= 0.6f; }
            amp *= 0.80f + 0.60f * kick;
            break;
        }
        case 30: { // ROTOR CROSS: 4 arms step 45deg per beat, kick overshoot
            int arm = i % 4, along = (i / 4) % 6;
            if (along > 4) lit = 0.0f;
            float base = floorf(stepPos) * (float)PI / 4.0f + kick * 0.16f;
            float ang = base + arm * (float)PI / 2.0f;
            float r = 0.14f + along * 0.15f;
            T.ox = cosf(ang) * r / std::max(aspect, 1.0f);
            T.oy = 0.02f + sinf(ang) * r;
            T.angle = ang;
            T.len = 0.62f + 0.40f * kick;
            amp *= 0.85f + 0.60f * kick;
            break;
        }
        case 31: { // DOUBLE FAN: narrow inner fan vs wide outer fan,
                   // counter-opening on the kick
            if (group == 2) lit = 0.0f;
            bool inner = gi >= 5 && gi <= 14;
            float spread = inner ? (0.10f + 0.12f * kick)
                                 : (0.55f + 0.45f * (1.0f - kick * 0.5f));
            float sweep = sinf(ph * 1.0f) * (inner ? 0.18f : -0.30f);
            if (group == 0) T.angle = (float)PI / 2 + sweep - fx * spread;
            else { T.angle = -(float)PI / 2 - sweep + fx * spread; amp *= 0.55f; }
            amp *= inner ? 1.15f : 0.85f;
            break;
        }
        case 32: case 33: case 34: case 35: case 36: case 37:
        case 38: case 39: case 40: case 41: case 42:
        case 43: case 44: case 45: case 46: case 47:
        case 48: case 49: case 50: case 51: case 52:
        case 53: case 54: case 55: case 56: case 57:
        case 58: case 59: case 60: case 61:
        case 62: case 63: case 64: {
            // parametric drop figures (32-64, v9 replacements at 53-61/64).
            // origin row, symmetry, stride, travel direction or blink
            // figure; all are beat-stepped and kick-reactive.
            int p = g_pattern;
            if (p <= 37) { // FAN STORM family
                int sub = p - 32;
                float spread = 0.28f + 0.38f * kick + 0.07f * sub
                             + a.screechFan * 0.35f;
                float sweep = sinf(ph * (sub % 2 ? 2.0f : 1.0f))
                            * (0.22f + 0.08f * sub);
                if (sub == 0) {          // trident clusters, bottom
                    if (group != 0 || gi % 3 == 2) lit = 0.0f;
                    T.angle = (float)PI / 2 + sweep - fx * spread
                            + ((gi / 3) % 3 - 1) * 0.28f;
                } else if (sub == 1) {   // quad snap: spread steps per beat
                    if (group == 2) lit = 0.0f;
                    float snap = 0.15f + 0.22f * barStep;
                    if (group == 0) T.angle = (float)PI / 2 - fx * (spread + snap);
                    else { T.angle = -(float)PI / 2 + fx * (spread + snap); amp *= 0.5f; }
                } else if (sub == 2) {   // top dive only
                    if (group != 1) lit = 0.0f;
                    T.angle = -(float)PI / 2 + sweep + fx * spread;
                } else if (sub == 3) {   // mirror war top+bottom
                    if (group == 2) lit = 0.0f;
                    if (group == 0) T.angle = (float)PI / 2 + sweep - fx * spread;
                    else { T.angle = -(float)PI / 2 + sweep + fx * spread; amp *= 0.85f; }
                } else if (sub == 4) {   // side claw
                    if (group != 2) lit = 0.0f;
                    lit = group == 2 ? 1.0f : 0.0f;
                    T.angle = (side < 0 ? 0.0f : (float)PI)
                            + fy * (0.55f + 0.55f * kick) * (side < 0 ? 1.0f : -1.0f);
                } else {                 // counter helix
                    if (group == 2 || gi % 2 == 1) lit = 0.0f;
                    if (group == 0) T.angle = (float)PI / 2 + sinf(ph * 2.0f + fx * 3.0f) * 0.55f - fx * spread;
                    else { T.angle = -(float)PI / 2 - sinf(ph * 2.0f + fx * 3.0f) * 0.55f + fx * spread; amp *= 0.7f; }
                }
                amp *= 0.75f + 0.75f * kick;
            } else if (p <= 42) { // CROSSFIRE family
                int sub = p - 38;
                if (group == 2) lit = 0.0f;
                if ((sub == 0 || sub == 2) && gi % 2 == 1) lit = 0.0f;
                float ty = sub == 0 ? 0.35f : (sub == 1 ? 0.65f : 0.85f);
                float shift = sub == 2 ? ((barStep % 2) ? 0.45f : -0.45f)
                            : sub == 3 ? -0.55f : sub == 4 ? 0.55f : 0.0f;
                if (sub == 1 && group != 0) lit = 0.0f; // HIGH: bottom only, steep
                float tx = -fx * 0.95f + shift + sinf(ph * 1.0f) * 0.12f;
                if (group == 0) T.angle = aimAngle(T.ox, T.oy, tx, ty, aspect);
                else if (group == 1) {
                    T.angle = aimAngle(T.ox, T.oy, tx, -ty, aspect);
                    amp *= sub >= 3 ? 0.35f : 0.8f;
                }
                amp *= 0.70f + 0.80f * kick;
            } else if (p <= 47) { // WALL family
                int sub = p - 43;
                if (sub == 0) {          // hard tilt unison
                    if (group == 2) lit = 0.0f;
                    static const float tilts[4] = {-1.15f, 0.85f, -0.55f, 1.20f};
                    float tilt = tilts[(a.beatIndex / 2) % 4];
                    if (group == 0) T.angle = (float)PI / 2 + tilt;
                    else { T.angle = -(float)PI / 2 + tilt; amp *= 0.6f; }
                    T.len *= 0.80f + 0.45f * kick;
                } else if (sub == 1) {   // fast columns, 8 groups
                    if (group == 2) lit = 0.0f;
                    int cg = gi * 8 / 20;
                    bool active = cg == (a.beatIndex % 8) || cg == ((a.beatIndex + 4) % 8);
                    T.angle = group == 0 ? (float)PI / 2 : -(float)PI / 2;
                    if (group == 1) amp *= 0.45f;
                    amp *= active ? 1.45f : 0.25f;
                    T.len *= active ? 1.05f : 0.55f;
                } else if (sub == 2) {   // horizon rows, full width, blink
                    if (group != 2) lit = 0.0f;
                    lit = group == 2 ? 1.0f : 0.0f;
                    int row = gi % 4;
                    T.oy = -0.72f + row * 0.48f;
                    T.angle = side < 0 ? 0.0f : (float)PI;
                    T.len = 1.55f + 0.45f * kick;
                    amp *= ((row + barStep) % 2 == 0) ? 1.35f : 0.25f;
                } else if (sub == 3) {   // vertical rain, steep diagonals
                    if (group == 2 || gi % 2 == 1) lit = 0.0f;
                    float fall = fmodf(stepPos + (fx + 1.0f) * 1.5f, 2.0f);
                    if (group == 0) { T.angle = (float)PI / 2 + 0.95f; T.oy = -1.02f + fall * 0.22f; }
                    else { T.angle = -(float)PI / 2 + 0.95f; amp *= 0.7f; }
                    amp *= 0.70f + 0.60f * a.hatPulse;
                } else {                 // pulse gate: center opens on kick
                    if (group == 2) lit = 0.0f;
                    float gate = 0.05f + 0.35f * kick;
                    if (fabsf(fx) < gate) lit = 0.0f;
                    T.angle = group == 0 ? (float)PI / 2 - fx * 0.20f
                                         : -(float)PI / 2 + fx * 0.20f;
                    if (group == 1) amp *= 0.55f;
                    amp *= 0.80f + 0.70f * kick;
                }
            } else if (p <= 52) { // CHASE family (travel direction varies)
                int sub = p - 48;
                if (group == 2) lit = 0.0f;
                float u = fmodf(stepPos, 4.0f) / 4.0f; // 0..1 per bar
                float center;
                if (sub == 0) center = -1.10f + 2.20f * u;
                else if (sub == 1) center = 1.10f - 2.20f * u;
                else if (sub == 2) center = (u < 0.5f ? -1.0f : 1.0f) * (1.10f * (1.0f - fabsf(u * 2.0f - 1.0f)));
                else if (sub == 3) center = (u < 0.5f ? -1.0f : 1.0f) * (1.10f * fabsf(u * 2.0f - 1.0f));
                else center = sinf(u * 2.0f * (float)PI) * 0.95f;
                float d = fx - center;
                float winW = sub == 4 ? 0.09f : sub == 2 ? 0.04f
                           : sub == 3 ? 0.16f : 0.10f;
                float win = expf(-d * d / winW);
                if (sub == 0 && group != 0) lit = 0.0f;      // L2R bottom
                if (sub == 1 && group != 1) lit = 0.0f;      // R2L top
                float fanK = sub == 0 ? 0.05f : sub == 3 ? 0.50f : sub == 2 ? 0.45f : 0.30f;
                if (group == 0) { T.angle = (float)PI / 2 - fx * fanK;
                                  if (sub == 3) amp *= 0.45f; }
                else { T.angle = -(float)PI / 2 + fx * fanK;
                       amp *= sub == 3 ? 1.0f : 0.55f; }
                lit = win > 0.15f ? 1.0f : 0.0f;
                amp *= 0.25f + 1.65f * win + 0.40f * kick;
            } else if (p <= 57) { // v9 replacement figures (drop-heavy)
                int sub = p - 53;
                if (sub == 0) {          // SCISSORS PAIRS: paired blades
                    if (group == 2) lit = 0.0f;
                    float blade = (gi % 2 == 0) ? 1.0f : -1.0f;
                    float open2 = blade * (0.28f + 0.42f * kick);
                    if (group == 0) T.angle = (float)PI / 2 + open2;
                    else { T.angle = -(float)PI / 2 + open2; amp *= 0.70f; }
                } else if (sub == 1) {   // CROWN SPIKES: five apexes,
                                         // the beat's spike stands tallest
                    if (group != 0) lit = 0.0f;
                    int spike = std::min(4, gi / 4);
                    float apexX = -0.80f + spike * 0.40f;
                    bool hot = spike == barStep || spike == barStep + 1;
                    T.angle = aimAngle(T.ox, T.oy, apexX, hot ? 1.05f : 0.62f, aspect);
                    amp *= hot ? 1.30f : 0.55f;
                } else if (sub == 2) {   // WATERFALL CASCADE: top columns
                                         // of stepped length pour down
                    if (group != 1) lit = 0.0f;
                    int step = (gi * 7 + barStep * 3) % 10;
                    T.angle = -(float)PI / 2 + 0.10f * sinf(ph * 1.0f + fx * 2.0f);
                    T.len = (0.65f + step * 0.16f + 0.35f * kick)
                          * PATTERN_LEN[g_pattern] / 0.80f;
                } else if (sub == 3) {   // HOURGLASS WAIST: top/bottom
                                         // cross through a narrow waist
                    if (group == 2 || gi % 2 == 1) lit = 0.0f;
                    float waistX = (fx < 0 ? -1.0f : 1.0f) * (0.04f + 0.10f * kick);
                    if (group == 0) T.angle = aimAngle(T.ox, T.oy, waistX, 0.02f, aspect);
                    else T.angle = aimAngle(T.ox, T.oy, waistX, -0.02f, aspect);
                    T.len *= 1.25f;
                } else {                 // BOWTIE SIDES: side rigs cross
                                         // to opposite corners
                    if (group != 2) lit = 0.0f;
                    lit = group == 2 ? 1.0f : 0.0f;
                    float ty = fy >= 0 ? -0.78f : 0.78f;
                    T.angle = aimAngle(T.ox, T.oy, -side * 1.05f, ty, aspect);
                    T.len = 1.55f + 0.45f * kick;
                }
                amp *= 0.75f + 0.80f * kick;
            } else if (p <= 61) { // v9 replacement figures (drop-heavy)
                int sub = p - 58;
                if (sub == 0) {          // ZIGZAG FENCE: paired columns
                                         // flip tilt every beat
                    if (group == 2) lit = 0.0f;
                    float zz = ((gi / 2 + barStep) % 2 == 0) ? 0.72f : -0.72f;
                    if (group == 0) T.angle = (float)PI / 2 + zz;
                    else { T.angle = -(float)PI / 2 + zz; amp *= 0.55f; }
                } else if (sub == 1) {   // ARCH BRIDGE: beams land along
                                         // an arch curve, kick lifts it
                    if (group == 2) lit = 0.0f;
                    float lift = 0.72f + 0.28f * kick;
                    if (group == 0)
                        T.angle = aimAngle(T.ox, T.oy, fx * 0.45f,
                                           lift - 0.68f * fx * fx, aspect);
                    else {
                        T.angle = aimAngle(T.ox, T.oy, fx * 0.45f,
                                           -(lift - 0.68f * fx * fx), aspect);
                        amp *= 0.40f;
                    }
                } else if (sub == 2) {   // COMET TAILS: short diagonal
                                         // streaks, length travels
                    if (group == 2 || gi % 2 == 1) lit = 0.0f;
                    int tail = (gi / 2 + barStep * 2) % 8;
                    if (group == 0) { T.angle = (float)PI / 2 + 0.95f;
                                      T.oy = -1.02f + tail * 0.10f; }
                    else { T.angle = -(float)PI / 2 + 0.95f; amp *= 0.65f; }
                    T.len = (0.45f + tail * 0.13f + 0.30f * kick)
                          * PATTERN_LEN[g_pattern] / 0.70f;
                } else {                 // EQ PULSE COLUMNS: column
                                         // lengths bounce like a meter
                    if (group == 2) lit = 0.0f;
                    float h = 0.30f + 0.75f * fabsf(sinf(gi * 2.3f
                              + stepPos * (float)PI / 2.0f)) + 0.35f * kick;
                    if (group != 0) lit = 0.0f;
                    T.angle = (float)PI / 2 - fx * 0.30f;
                    T.len = h * 1.65f;
                }
                amp *= 0.75f + 0.80f * kick;
            } else { // SPLIT family 62-64
                int sub = p - 62;
                if (sub == 2) {          // CROSSHATCH WEAVE: two diagonal
                                         // directions woven, tilt steps
                    if (group == 2) lit = 0.0f;
                    if (group == 0 && gi % 2 == 1) lit = 0.0f;
                    if (group == 1 && gi % 2 == 0) lit = 0.0f;
                    float stepTilt = ((barStep % 2) ? 0.16f : -0.16f);
                    if (group == 0) T.angle = (float)PI / 2 + 0.72f + stepTilt;
                    else T.angle = -(float)PI / 2 - 0.72f + stepTilt;
                } else {
                    if (group == 2 || fabsf(fx) < 0.14f + 0.22f * kick) lit = 0.0f;
                    float sgn = fx < 0 ? -1.0f : 1.0f;
                    if (sub == 0) {      // V from bottom
                        lit = group == 0 ? 1.0f : 0.0f;
                        if (fabsf(fx) < 0.14f + 0.22f * kick) lit = 0.0f;
                        T.angle = aimAngle(T.ox, T.oy, sgn * 0.25f, 1.10f, aspect);
                    } else {             // inverted V from top
                        lit = group == 1 ? 1.0f : 0.0f;
                        if (fabsf(fx) < 0.14f + 0.22f * kick) lit = 0.0f;
                        T.angle = aimAngle(T.ox, T.oy, sgn * 0.25f, -1.10f, aspect);
                    }
                }
                amp *= 0.80f + 0.75f * kick;
            }
            break;
        }

        case 65: { // GEO POLYGON: regular polygon, side count steps
                   // 3->8 on every beat, 4 rings + skip diagonals.
                   // Kick inflates, hat ticks a travelling vertex.
            int n = 3 + (a.beatIndex % 6);
            float rot = ph * 0.25f + kick * 0.14f - (float)PI / 2;
            float pulseR = 1.0f + 0.10f * kick + 0.06f * a.lowOnset;
            static const float radii[4] = {0.86f, 0.68f, 0.50f, 0.32f};
            if (i < 4 * n) {
                int ring = i / n, j = i % n;
                float dir = (ring % 2) ? -1.0f : 1.0f;
                float r = radii[ring] * pulseR
                        * (1.0f + 0.03f * sinf(ph * 2.0f - ring * 1.1f));
                float rr = rot * dir + ring * 0.22f;
                float x0, y0, x1, y1;
                vtx(0, 0, r, rr + j * 2.0f * (float)PI / n, x0, y0);
                vtx(0, 0, r, rr + (j + 1) * 2.0f * (float)PI / n, x1, y1);
                seg(x0, y0, x1, y1);
                T.colorSel = (ring % 2) ? 1 : 0;
                amp *= 1.0f - 0.13f * ring;
                if (j == (a.beatIndex % n))
                    amp *= 1.0f + 0.9f * a.hatPulse;
            } else if (i < 5 * n && n >= 4) { // skip-one diagonals
                int j = i - 4 * n;
                float r = radii[0] * pulseR;
                float x0, y0, x1, y1;
                vtx(0, 0, r, rot + j * 2.0f * (float)PI / n, x0, y0);
                vtx(0, 0, r, rot + (j + 2) * 2.0f * (float)PI / n, x1, y1);
                seg(x0, y0, x1, y1);
                T.colorSel = 1;
                amp *= 0.50f + 0.45f * snare;
            } else lit = 0.0f;
            if (brk) amp *= 0.35f;
            break;
        }
        case 66: { // GEO STAR: {n/k} star polygon drawn in one stroke.
                   // Variant changes every 2 bars; the stroke head
                   // re-draws every 2 beats over a faint ghost.
            static const int vars[4][2] = {{5,2},{8,3},{7,3},{9,4}};
            int n = vars[(a.beatIndex / 8) % 4][0];
            int k = vars[(a.beatIndex / 8) % 4][1];
            static const float scales[3] = {0.88f, 0.64f, 0.42f};
            float prog = fmodf(beatFloat, 2.0f) / 2.0f;
            if (i < 3 * n) {
                int copy = i / n, j = i % n;
                float dir = (copy % 2) ? -1.0f : 1.0f;
                float rot = dir * (ph * 0.25f + kick * 0.10f)
                          - (float)PI / 2 + copy * 0.35f;
                float r = scales[copy] * (1.0f + 0.09f * kick);
                float x0, y0, x1, y1;
                vtx(0, 0, r, rot + j * 2.0f * (float)PI / n, x0, y0);
                vtx(0, 0, r, rot + ((j + k) % n) * 2.0f * (float)PI / n,
                    x1, y1);
                float cp = fmodf(prog + copy * 0.34f, 1.0f);
                float f = clampf(cp * n - j, 0.0f, 1.0f);
                if (f <= 0.0f) amp *= 0.13f;           // ghost
                else {
                    x1 = x0 + (x1 - x0) * f;           // stroke head
                    y1 = y0 + (y1 - y0) * f;
                    if (f < 1.0f) amp *= 1.55f + 0.8f * a.hatPulse;
                }
                seg(x0, y0, x1, y1);
                T.colorSel = (copy == 1) ? 1 : 0;
                amp *= 1.0f - 0.16f * copy;
            } else lit = 0.0f;
            if (brk) amp *= 0.35f;
            break;
        }
        case 67: { // GEO CONCENTRIC: 6 nested polygons counter-rotating
                   // into a vortex; side count changes per bar.
            static const int sides[4] = {6, 8, 5, 6};
            int n = sides[barIdx % 4];
            if (i < 6 * n) {
                int ring = i / n, j = i % n;
                float dir = (ring % 2) ? -1.0f : 1.0f;
                float r = (0.88f - 0.14f * ring)
                        * (1.0f + 0.08f * kick * (0.4f + 0.12f * ring)
                           + 0.025f * sinf(ph * 2.0f - ring * 0.9f));
                float rot = dir * ph * 0.25f * (1.0f + 0.22f * ring)
                          + ring * 0.20f - (float)PI / 2;
                float x0, y0, x1, y1;
                vtx(0, 0, r, rot + j * 2.0f * (float)PI / n, x0, y0);
                vtx(0, 0, r, rot + (j + 1) * 2.0f * (float)PI / n, x1, y1);
                seg(x0, y0, x1, y1);
                T.colorSel = (ring % 2) ? 1 : 0;
                amp *= 0.72f + 0.10f * ring; // core burns brighter
                if (ring == 5) amp *= 1.0f + 0.7f * a.midOnset;
            } else lit = 0.0f;
            if (brk && i % 3 != 0) amp *= 0.18f;
            break;
        }
        case 68: { // GEO HONEYCOMB: 7 hex cells, a brightness/scale
                   // ripple runs outward from the center cell while
                   // the whole comb slowly turns and zooms on kick.
            int cell = i / 6, j = i % 6;
            if (cell < 7) {
                float cellR = 0.30f * (1.0f + 0.07f * kick
                              + 0.03f * sinf(ph * 1.0f));
                float cx = 0, cy = 0, dist = 0;
                if (cell > 0) {
                    float ca = (cell - 1) * (float)PI / 3.0f;
                    dist = 1.732f * cellR * 1.07f;
                    cx = dist * cosf(ca); cy = dist * sinf(ca);
                }
                float ripple = sinf(ph * 2.0f - dist * 5.0f);
                float r = cellR * (1.0f + 0.13f * ripple);
                float rot = ph * 0.125f + (float)PI / 2;
                float cr = cosf(rot - (float)PI / 2);
                float sr = sinf(rot - (float)PI / 2);
                float rcx = cx * cr - cy * sr, rcy = cx * sr + cy * cr;
                float x0, y0, x1, y1;
                vtx(rcx, rcy, r, rot + j * (float)PI / 3.0f, x0, y0);
                vtx(rcx, rcy, r, rot + (j + 1) * (float)PI / 3.0f, x1, y1);
                seg(x0, y0, x1, y1);
                T.colorSel = (cell == 0) ? 1 : (cell % 2);
                amp *= 0.62f + 0.65f * std::max(0.0f, ripple)
                     + (cell > 0 ? 0.55f * a.hatPulse
                                  * std::max(0.0f, ripple) : 0.35f * kick);
            } else lit = 0.0f;
            if (brk && i % 3 != 0) amp *= 0.18f;
            break;
        }
        case 69: { // GEO TORUS KNOT: (2,3) knot as a 48-segment closed
                   // polyline; the curve flows along itself, depth
                   // (z) drives width/brightness, accent chunks
                   // travel one step per beat.
            auto knot = [&](float t, float& x, float& y, float& z) {
                float rr = (2.0f + cosf(3.0f * t)) / 3.0f * 0.90f
                         * (1.0f + 0.07f * kick);
                float rot = ph * 0.25f;
                float px = rr * cosf(2.0f * t), py = rr * sinf(2.0f * t);
                x = px * cosf(rot) - py * sinf(rot);
                y = px * sinf(rot) + py * cosf(rot);
                z = sinf(3.0f * t);
            };
            float t0 = i * 2.0f * (float)PI / NBEAM + ph * 0.5f;
            float t1 = (i + 1) * 2.0f * (float)PI / NBEAM + ph * 0.5f;
            float x0, y0, z0, x1, y1, z1;
            knot(t0, x0, y0, z0); knot(t1, x1, y1, z1);
            seg(x0, y0, x1, y1);
            float depth = 0.5f + 0.5f * z0;
            T.width *= 0.65f + 0.75f * depth;
            T.colorSel = (((i / 6) + a.beatIndex) % 3 == 0) ? 1 : 0;
            amp *= 0.55f + 0.75f * depth
                 + 0.45f * a.hatPulse * depth;
            if (brk && i % 3 != 0) amp *= 0.18f;
            break;
        }
        case 70: { // GEO LISSAJOUS: frequency ratio steps per bar,
                   // phase delta morphs continuously; a bright head
                   // runs the curve every 2 beats.
            static const int ratios[6][2] =
                {{3,2},{3,4},{5,4},{5,3},{4,3},{5,2}};
            float fa = (float)ratios[barIdx % 6][0];
            float fb = (float)ratios[barIdx % 6][1];
            float delta = ph * 0.75f;
            float sc = 1.0f + 0.07f * kick + 0.04f * a.lowOnset;
            auto lis = [&](float t, float& x, float& y) {
                x = 0.98f * sc * sinf(fa * t + delta);
                y = 0.84f * sc * sinf(fb * t);
            };
            float t0 = i * 2.0f * (float)PI / NBEAM;
            float t1 = (i + 1) * 2.0f * (float)PI / NBEAM;
            float x0, y0, x1, y1;
            lis(t0, x0, y0); lis(t1, x1, y1);
            seg(x0, y0, x1, y1);
            float frac = i / (float)NBEAM;
            float head = fmodf(beatFloat / 2.0f, 1.0f);
            float dh = fabsf(frac - head);
            dh = std::min(dh, 1.0f - dh);
            amp *= 0.80f + 1.15f * expf(-dh * dh / 0.004f)
                        * (0.6f + 0.7f * a.hatPulse);
            T.colorSel = (((i / 8) + a.beatIndex) % 3 == 0) ? 1 : 0;
            if (brk && i % 3 != 0) amp *= 0.18f;
            break;
        }
        case 7:
        default: { // COUNTER FAN: top/bottom narrow fans counter-sweep
            if (group == 2) lit = 0.0f;
            float spread = 0.14f + 0.24f * inten + a.screechFan * 0.40f;
            if (group == 0) T.angle = (float)PI / 2 + sinf(ph * 1.0f) * 0.62f - fx * spread;
            else T.angle = -(float)PI / 2 - sinf(ph * 1.0f) * 0.62f + fx * spread;
            break;
        }
        }
        // v11 anti-static motion layer: beat-stepped figures (WALL
        // TILT HARD holds 2 beats, DIAGONAL RAIN / X SLASH / CROSSHATCH
        // only step on barStep, several wall/blink figures are fixed
        // geometry between kicks) read as still pictures. Every lit
        // beam now always carries a beat-locked continuous sweep +
        // travelling wave + length breathing, scaled by section and
        // frozen only by the pre-drop gap. Diagonal/wall figures get
        // a stronger sweep and an origin slide so the long diagonal
        // lines visibly travel instead of hanging.
        {
            // v21: build motion accelerates with buildProg (speed
            // is part of the build, not just density)
            float motion = brk ? 0.45f
                         : (drop ? 1.0f
                         : (a.state == ST_BUILD
                            ? 0.75f + 0.55f * a.buildProg : 0.75f));
            motion *= 0.12f + 0.88f * g_gapDim; // gap freeze stays frozen
            bool diag = g_pattern == 27 || g_pattern == 41
                     || g_pattern == 42 || g_pattern == 43
                     || g_pattern == 46 || g_pattern == 60
                     || g_pattern == 64 || g_pattern == 17
                     || g_pattern == 1;
            float sweepAmp = (diag ? 0.17f : 0.075f) * motion;
            if (geo) sweepAmp = 0.0f; // v22: never bend exact segments
            float wavePh = ph * 2.0f + (group == 2 ? fy * 2.2f : fx * 2.6f)
                         + (group == 1 ? (float)PI : 0.0f);
            T.angle += sinf(wavePh) * sweepAmp
                     + sinf(ph * 4.0f + i * 0.37f) * 0.030f * motion;
            if (!geo)
                T.len *= 1.0f + 0.09f * motion * sinf(ph * 2.0f + i * 0.53f);
            if (diag && group != 2) {
                T.ox = clampf(T.ox + sinf(ph * 1.0f + fx * 1.8f)
                              * 0.10f * motion, -1.05f, 1.05f);
                T.oy += (group == 0 ? 1.0f : -1.0f)
                      * (0.035f + 0.035f * sinf(ph * 2.0f + fx * 3.0f))
                      * motion;
            }
            // travelling brightness wave in every section (chase floor
            // below adds the bar-crossing window; this one never stops)
            amp *= 1.0f + 0.22f * motion
                 * sinf(ph * 4.0f - (group == 2 ? fy : fx) * 4.2f);
        }
        // Drop-head explosion: momentary spread of the current pattern
        // (decays in ~0.25 s), never a sustained radial picture.
        if (g_explode > 0.01f && g_pattern != 2 && g_pattern != 6) {
            float sgn = (i % 2 == 0) ? 1.0f : -1.0f;
            if (!geo) { // geo figures flare, they do not scatter
                T.angle += sgn * g_explode * 0.60f;
                T.len += g_explode * 1.0f;
            }
            amp *= 1.0f + g_explode * 0.85f;
        }
        // Kick snap: beams jump open and lengthen on the hit, then
        // critically-damped springs settle them (quantized, not sway).
        if (g_pattern != 2 && g_pattern != 6 && !geo) {
            float sgn = group == 2 ? side : (fx >= 0 ? 1.0f : -1.0f);
            T.angle += sgn * kick * 0.065f;
            T.len += kick * 0.34f;
        }
        // Snare voice: accent-color beams flare, dominant beams duck.
        if (T.colorSel == 1) amp *= 0.50f + 1.80f * snare;
        else amp *= 1.0f - 0.28f * snare;
        // Travelling chase: a brightness window crosses the row once
        // per bar and lands back on the left at the bar head.
        float chaseAmt = (drop ? 0.70f : (a.state == ST_BUILD ? 0.25f + 0.45f * a.buildProg
                                       : (brk ? 0.12f : 0.38f)))
                       * gp.chase * (0.25f + 0.75f * g_gapDim);
        if (!geo && group != 2 && chaseAmt > 0.0f) {
            float center = -1.05f + 2.10f * fmodf(stepPos, 4.0f) / 4.0f;
            float d = fx - center;
            amp *= 1.0f + chaseAmt * expf(-d * d / 0.10f);
        }
        // Y-bounce lands on the kick instead of free-running.
        float bounce = (drop ? 0.075f : (a.section == SEC_GROOVE ? 0.040f
                       : (a.state == ST_BUILD ? 0.018f + 0.036f * a.buildProg : 0.0f)))
                     * gp.bounce;
        if (!geo && group != 2) T.oy += (group == 0 ? 1.0f : -1.0f) * bounce * kick;
        if (!geo && group == 2) amp *= 0.35f + 1.55f * a.hatPulse; // hats tick the sides
        // Fill: last-beat pressure lifts everything into the bar head.
        if (barStep == 3) amp *= 1.0f + 0.65f * a.fill;
        T.inten = amp * lit;
        if (g_viewMode == VM_BARS) T.inten = 0.0f;
    }

    // sheets: translucent fans, only in some patterns
    for (int i = 0; i < NSHEET; i++) {
        BeamTarget& T = st[i];
        T.ox = 0.0f; T.oy = -1.02f; T.angle = (float)PI / 2;
        T.len = 3.0f; T.width = 0.16f; T.inten = 0.0f;
        // sheets follow the same color budget: mostly dominant (R8)
        T.colorSel = (i % 4 == 3) ? 1 : 0;
        if (g_colorSwap != breathSwap) T.colorSel = 1 - T.colorSel;
        float amp = (0.42f + 0.62f * inten) * (0.45f + 0.95f * a.kickPulse)
                  * g_gapDim * g_preDropDim
                  * (0.7f + 0.3f * a.reserve) * (0.50f + 0.80f * a.loud);
        if (g_pattern == 0) {
            static const float oxs[6] = {-0.96f, -0.34f, 0.34f, 0.96f, -0.62f, 0.62f};
            T.ox = oxs[i]; T.oy = i < 4 ? -1.02f : 1.02f;
            float dir = i < 4 ? 1.0f : -1.0f;
            T.angle = dir * (float)PI / 2 + sinf(ph * 0.5f
                        + i * 1.31f) * 0.45f - oxs[i] * 0.30f;
            T.width = 0.13f + 0.10f * a.treble + 0.05f * pulse;
            T.inten = amp * (brk ? 0.25f : 1.0f);
        } else if (g_pattern == 3) {
            float side = i % 2 == 0 ? -1.0f : 1.0f;
            T.ox = side * 1.02f;
            T.oy = sinf(ph * 1.0f + i * 0.9f) * 0.85f;
            T.angle = side < 0 ? 0.0f : (float)PI;
            T.width = 0.10f + 0.06f * pulse;
            T.inten = amp;
        } else if (g_pattern == 11) {
            float scan = sinf(ph * 1.0f) * 0.55f;
            T.ox = clampf(-0.75f + i * 0.30f + scan, -1.0f, 1.0f);
            T.oy = i % 2 == 0 ? 1.02f : -1.02f;
            T.angle = i % 2 == 0 ? -(float)PI / 2 : (float)PI / 2;
            T.width = 0.09f + 0.05f * pulse;
            T.inten = amp * (brk ? 0.5f : 1.0f);
        } else if (g_pattern == 12) {
            static const float oxs[6] = {-0.85f, -0.51f, -0.17f, 0.17f, 0.51f, 0.85f};
            T.ox = oxs[i]; T.oy = -1.02f;
            T.angle = (float)PI / 2 + sinf(ph * 2.0f + oxs[i] * 4.2f) * 0.42f;
            T.width = 0.15f + 0.06f * pulse;
            T.inten = amp * (brk ? 0.45f : 1.0f);
        } else if (g_pattern == 2) {
            static const float oxs[6] = {-0.96f, 0.96f, -0.96f, 0.96f, 0.0f, 0.0f};
            static const float oys[6] = {-1.02f, -1.02f, 1.02f, 1.02f, -1.02f, 1.02f};
            T.ox = oxs[i]; T.oy = oys[i];
            T.angle = aimAngle(T.ox, T.oy, sinf(ph * 0.5f) * 0.42f,
                               0.08f + cosf(ph * 0.5f) * 0.30f, aspect);
            T.width = 0.12f + 0.08f * pulse;
            T.inten = amp * 0.8f;
        } else if (g_pattern == 18) {
            float side = i % 2 == 0 ? -1.0f : 1.0f;
            T.ox = side * 1.02f;
            T.oy = -0.72f + (i / 2) * 0.72f
                 + ((a.beatInBar + i) % 4 - 1.5f) * 0.05f;
            T.angle = side < 0 ? 0.0f : (float)PI;
            T.width = 0.08f + 0.05f * a.kickPulse;
            T.inten = amp;
        }
        if (g_viewMode == VM_BARS) T.inten = 0.0f;
    }
}

static void switchPattern(bool randomJump, bool manual = false) {
    int next;
    if (manual) {
        next = (g_pattern + 1) % NPATTERN; // GUI/key cycles through all 71 (manual = immediate)
    } else {
        // Candidates: section mask is law (radial = BUILD only).
        // v21 weighted lottery: each candidate's score (novelty:
        // last 16 picks penalized by recency, last 5 families
        // penalized; plus genre lean) becomes a sampling weight
        // exp(score / T), T=0.22 (swept in simulate.py: repeat-
        // within-16 and same-family rates stay at the old argmax
        // level). A just-played pattern's weight collapses to
        // ~e^-22 (effectively never), a same-family repeat to
        // ~2% of neutral, a genre-leaned family draws ~2.5x --
        // but unlike the old argmax+noise, the whole legal pool
        // stays in play, so the repertoire
        // rotates without re-rolling the same few pictures.
        float weights[NPATTERN] = {};
        float weightSum = 0.0f;
        next = g_pattern;
        for (int cand = 0; cand < NPATTERN; cand++) {
            if (!patternAllowed(cand, g_an.section)) continue;
            float score = 0.0f;
            int histN = (int)g_patternHistory.size();
            for (int h = 0; h < histN; h++) {
                int ago = histN - h; // 1 = most recent
                if (g_patternHistory[h] == cand)
                    score -= ago <= 16 ? (17 - ago) * 0.30f : 0.10f;
                else if (ago <= 5
                         && PATTERN_FAMILY[g_patternHistory[h]] == PATTERN_FAMILY[cand])
                    score -= 0.85f;
            }
            if (cand == g_pattern) score -= 2.0f;
            int fam = PATTERN_FAMILY[cand];
            // genre lean (RESEARCH R14/R32): hypnotic classes favour
            // sheet/grid/parallel, hard classes cross/blink/chase,
            // melodic classes fan/wave, bounce classes chase/blink.
            auto lean = [&](int f1, int f2, int f3, float w) {
                if (fam == f1 || fam == f2 || fam == f3) score += w;
            };
            switch (g_an.genre) {
            case GEN_TECHNO: case GEN_INDUSTRIAL:
                lean(3, 7, 8, 0.32f); break;
            case GEN_HOUSE: case GEN_TECH_HOUSE:
                lean(5, 10, 0, 0.24f); break;
            case GEN_PROGRESSIVE: case GEN_TRANCE: case GEN_FUTURE_BASS:
                lean(0, 5, 3, 0.26f); break;
            case GEN_BIGROOM:
                lean(0, 8, 14, 0.30f); break;
            case GEN_FUTURE_BOUNCE: case GEN_FRENCHCORE:
                lean(10, 11, 0, 0.30f); break;
            case GEN_HARD_TECHNO: case GEN_PSY:
                lean(8, 10, 7, 0.28f); break;
            case GEN_DUBSTEP:
                lean(14, 11, 1, 0.30f); break;
            case GEN_DNB:
                lean(10, 13, 11, 0.30f); break;
            case GEN_HARDSTYLE:
                lean(9, 10, 0, 0.20f); break;
            case GEN_RAW: case GEN_GABBER: case GEN_UPTEMPO:
            case GEN_LOWTEMPO:
                lean(1, 11, 10, 0.32f); break;
            default: break;
            }
            if (g_an.zaag > 0.62f) lean(13, 1, 11, 0.14f); // saw = diagonal slash
            if (g_an.section == SEC_DROP && (fam == 11 || fam == 14 || fam == 15))
                score += 0.22f; // v8 drop figures get picked in drops
            if (fam == 16) { // v22 geometric figures: hypnotic/melodic lean
                score += 0.10f;
                switch (g_an.genre) {
                case GEN_TECHNO: case GEN_INDUSTRIAL: case GEN_PSY:
                case GEN_TRANCE: case GEN_PROGRESSIVE:
                case GEN_HARD_TECHNO:
                    score += 0.28f; break;
                default: break;
                }
                if (g_an.section == SEC_DROP) score += 0.12f;
            }
            weights[cand] = expf(score / 0.22f);
            weightSum += weights[cand];
        }
        if (weightSum > 0.0f) {
            float draw = frand() * weightSum;
            for (int cand = 0; cand < NPATTERN; cand++) {
                draw -= weights[cand];
                if (draw <= 0.0f) { next = cand; break; }
            }
        }
        (void)randomJump;
    }
    g_pattern = next;
    g_beatsSincePattern = 0;
    g_patternHistory.push_back(next);
    while (g_patternHistory.size() > 24) g_patternHistory.pop_front();
    logf_("pattern -> %d %s (section %d)", g_pattern, PATTERN_NAMES[g_pattern],
          (int)g_an.section);
}

static void updateRig(float dt, float aspect) {
    Analysis& a = g_an;
    // Musical phase: one quarter-cycle per beat at the estimated BPM, so
    // pattern oscillations (multipliers are 0.5/1/2) complete whole cycles
    // per bar/phrase instead of free-running against the music. BREAK runs
    // half-time, BUILD accelerates into tempo; a gentle PLL pulls the phase
    // onto the 4-beat bar grid while playing at tempo.
    double beatDur = 60.0 / std::max(40.0f, a.bpm);
    g_beatClock += dt / beatDur;
    if (a.evBeat) { // PLL: nudge the beat clock toward the detected beat
        double err = std::round(g_beatClock) - g_beatClock;
        if (fabs(err) < 0.45) g_beatClock += err * 0.55;
    }
    // v21: build phase speed climbs with buildProg (0.80x -> 1.30x
    // of tempo) so sweeps visibly accelerate into the drop
    float stateFactor = a.state == ST_BREAK ? 0.5f
                      : a.state == ST_BUILD
                        ? 0.80f + 0.50f * a.buildProg
                        : 1.0f;
    float aggFactor = 0.85f + 0.20f * g_aggression;
    float phaseScale = genreParams(a.genre).phaseScale;
    if (g_gapActive || g_preDropDim < 0.5f)
        phaseScale *= 0.05f; // freeze in the gap / blackout beat (R6)
    g_phase += dt * (float)(PI / 2) * (a.bpm / 60.0f) * stateFactor
             * aggFactor * phaseScale;
    if (a.state != ST_BREAK) {
        double desired = fmod(g_beatClock, 4.0) / 4.0 * 2.0 * PI; // bar grid
        double cur = fmod((double)g_phase, 2.0 * PI);
        double err = desired - cur;
        while (err > PI) err -= 2.0 * PI;
        while (err < -PI) err += 2.0 * PI;
        float strength = a.state == ST_BUILD ? 0.35f * a.intensity : 0.7f;
        if (g_aggression >= 1.6f) strength *= 0.25f; // wild mode may drift
        g_phase += (float)(err * std::min(1.0f, dt * strength));
    }
    g_phase = fmodf(g_phase, 4.0f * (float)PI);
    if (g_phase < 0) g_phase += 4.0f * (float)PI;
    g_explode *= expf(-dt * 3.8f);
    if (g_modeLabelT > 0) g_modeLabelT -= dt;

    BeamTarget bt[NBEAM], st[NSHEET];
    computeTargets(aspect, bt, st);
    // v21: build glide tightens as the build climbs (snappier
    // landings near the drop, same beat-timer switching)
    float glide = a.state == ST_BREAK ? 0.80f
                : (a.state == ST_DROP || a.state == ST_FINALE) ? 0.11f
                : a.state == ST_BUILD ? 0.24f - 0.10f * a.buildProg
                : 0.24f;
    glide /= 0.80f + 0.20f * g_aggression; // max aggression snaps like before
    if (g_pattern >= 65) glide = std::min(glide, 0.040f); // geo vertices stay joined
    for (int i = 0; i < NBEAM; i++) {
        Beam& b = g_beams[i];
        BeamTarget& T = bt[i];
        b.ox = smoothDamp(b.ox, T.ox, b.ovx, glide, dt);
        b.oy = smoothDamp(b.oy, T.oy, b.ovy, glide, dt);
        b.angle = smoothDamp(b.angle, wrapAngleNear(T.angle, b.angle), b.angVel, glide, dt);
        b.len = smoothDamp(b.len, T.len, b.lenVel,
                           g_pattern >= 65 ? 0.040f : 0.30f, dt);
        float iTime = T.inten > b.inten ? 0.030f : 0.18f;  // fast attack, smooth release
        b.inten = smoothDamp(b.inten, T.inten, b.intenVel, iTime, dt);
        b.width = smoothDamp(b.width, T.width, b.widthVel, 0.09f, dt);
        b.colorSel = T.colorSel;
    }
    for (int i = 0; i < NSHEET; i++) {
        Sheet& s = g_sheets[i];
        BeamTarget& T = st[i];
        s.ox = smoothDamp(s.ox, T.ox, s.ovx, glide, dt);
        s.oy = smoothDamp(s.oy, T.oy, s.ovy, glide, dt);
        s.angle = smoothDamp(s.angle, wrapAngleNear(T.angle, s.angle), s.angVel, glide, dt);
        s.halfAng = smoothDamp(s.halfAng, T.width, s.halfVel, 0.14f, dt);
        s.len = smoothDamp(s.len, T.len, s.lenVel, 0.30f, dt);
        float iTime = T.inten > s.inten ? 0.06f : 0.26f;
        s.inten = smoothDamp(s.inten, T.inten, s.intenVel, iTime, dt);
        s.colorSel = T.colorSel;
    }
    updateFlash(dt);
    updateFlashEnv(dt);
}

// ---------------------------------------------------------------- shaders
static const char* SHADER_SRC = R"HLSL(
cbuffer Params : register(b0) {
    float4 gMisc;   // time, intensity, bass, pulse
    float4 gCol0;   // primary rgb, -
    float4 gCol1;   // secondary rgb, -
    float4 gMisc2;  // aspect, state, level, treble
    float4 gMisc3;  // loud, kickPulse, snarePulse, explode
    float4 gMisc4;  // viewMode, barColor, flashEnv, flashEnvSlow
    float4 gBands[16]; // 64 log bands, normalized 0..~1
    float4 gJitter;    // xy: TAA subpixel offset (NDC), zw: -
};
cbuffer PostParams : register(b1) {
    float4 gBlur;   // dirx, diry, texelx, texely
    float4 gFlash;  // rgb, value
    float4 gComp;   // blackout, bloomStrength, time, exposure
    float4 gPost2;  // bloom threshold, knee, TAA jitter uv offset xy
};

struct VSOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
VSOut VSQuad(uint id : SV_VertexID) {
    VSOut o;
    o.uv = float2((id << 1) & 2, id & 2);
    o.pos = float4(o.uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}
struct GIn  { float2 pos : POSITION; float2 uv : TEXCOORD0; float4 col : COLOR0; };
struct GOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; float4 col : COLOR0; float2 wpos : TEXCOORD1; };
GOut VSGeom(GIn i) {
    GOut o;
    // v21 TAA: geometry is jittered by a subpixel Halton offset;
    // fullscreen passes (haze/backdrop) are not, and the TAA pass
    // samples the scene back at the true position, so each frame
    // integrates a different subpixel phase of the thin beams
    o.pos = float4(i.pos + gJitter.xy, 0.0, 1.0);
    o.uv = i.uv; o.col = i.col; o.wpos = i.pos;
    return o;
}

float hash21(float2 p) {
    p = frac(p * float2(234.34, 435.345));
    p += dot(p, p + 34.23);
    return frac(p.x * p.y);
}
float vnoise(float2 p) {
    float2 i = floor(p), f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash21(i), b = hash21(i + float2(1, 0));
    float c = hash21(i + float2(0, 1)), d = hash21(i + float2(1, 1));
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}
// v21: 3-octave fbm for haze/air. Domain-warped and advected by a
// slow flow field, so the haze evolves (billows, thins, reforms)
// instead of a fixed noise texture sliding across the screen.
float fbm2(float2 p) {
    return vnoise(p) * 0.55
         + vnoise(p * 2.13 + 7.3) * 0.30
         + vnoise(p * 4.41 - 3.1) * 0.15;
}

// Smooth multi-stop gradients: smootherstep (quintic, C2) between
// stops gives no visible band edges or slope kinks, unlike
// piecewise-linear ramps. v19: quintic replaces cubic smoothstep
// after feedback that the bars gradient felt too steep/abrupt.
float3 gradStop(float t, float t0, float3 c0, float t1, float3 c1) {
    float k = saturate((t - t0) / max(t1 - t0, 1e-5));
    k = k * k * k * (k * (k * 6.0 - 15.0) + 10.0);
    return lerp(c0, c1, k);
}
// green -> lime -> yellow (narrow) -> orange -> red (level meter)
// v17: saturation 100 pure hues (min channel ~0 everywhere, no
// white-red tip). v19 (2026-12-20 feedback "黄色もうちょっと上で
// いいし、グラデが急すぎる"): yellow peak raised 0.40 -> 0.45 and
// every stop interval widened ~50% (0.07-0.12 -> 0.11-0.15) with
// quintic interpolation, so hue travels gently instead of jumping.
// Green holds 0-0.16, lime 0.31, yellow peaks 0.45 in a narrow
// band, orange 0.56, pure red from 0.68 to the top; the warm
// orange-red region still starts near the old 0.55 line.
float3 trafficGradient(float f) {
    float3 c = float3(0.00, 1.00, 0.00);
    c = gradStop(f, 0.16, c, 0.31, float3(0.45, 1.00, 0.00));
    c = gradStop(f, 0.31, c, 0.45, float3(1.00, 0.95, 0.00));
    c = gradStop(f, 0.45, c, 0.56, float3(1.00, 0.42, 0.00));
    c = gradStop(f, 0.56, c, 0.68, float3(1.00, 0.02, 0.00));
    c = gradStop(f, 0.68, c, 1.15, float3(1.00, 0.00, 0.00));
    return c;
}
// deep blue -> blue -> violet -> magenta -> pink (image modes)
float3 bluePurpleGradient(float f) {
    // v17: saturation-100 stops (min channel 0)
    float3 c = float3(0.00, 0.05, 1.00);
    c = gradStop(f, 0.00, c, 0.30, float3(0.00, 0.50, 1.00));
    c = gradStop(f, 0.30, c, 0.55, float3(0.35, 0.00, 1.00));
    c = gradStop(f, 0.55, c, 0.80, float3(0.90, 0.00, 1.00));
    c = gradStop(f, 0.80, c, 1.00, float3(1.00, 0.00, 0.65));
    return c;
}

// faint air haze only - beams do the talking
float4 PSHaze(VSOut inp) : SV_Target {
    float2 u = float2(inp.uv.x * 2.0 - 1.0, 1.0 - inp.uv.y * 2.0);
    float t = gMisc.x;
    if (gMisc4.x > 6.5) {
        // ORB (NCS): black background, faint vignette only
        float3 col = float3(0.004, 0.004, 0.006)
                   + gCol0.rgb * 0.012
                     * exp(-dot(u - float2(0.41, 0.0),
                                u - float2(0.41, 0.0)) * 1.4);
        col *= 0.35 + 0.65 * saturate(gMisc.y);
        return float4(col, 1.0);
    }
    // slow flow (~13 s to cross one noise feature) + counter-
    // flowing warp: density patterns form and dissolve in place
    float2 flow = float2(t * 0.035, -t * 0.014);
    float2 q = u * float2(2.2, 1.55);
    float warp = fbm2(q * 0.8 - flow * 1.7);
    float hz = fbm2(q + flow + (warp - 0.5) * 1.6);
    float dens = hz * hz * (0.55 + 0.45 * smoothstep(1.0, -0.7, u.y));
    float3 col = lerp(gCol0.rgb, gCol1.rgb, 0.35) * dens
               * 0.070 * gMisc.y * (0.65 + 0.6 * gMisc.z);
    return float4(col, 1.0);
}

// volumetric beam profile: wide halo / mid / white-hot core, distance
// attenuation and fine haze noise along the beam for air.
// v21: (a) tip taper -- the profile narrows toward the far end
// (geometry quad also tapers), so beams end in a needle instead
// of the old widening wedge; (b) derivative AA -- the gaussian
// sigmas widen to the pixel footprint (fwidth) with peak scaled
// down to conserve energy, which with the jittered TAA stops
// thin-core shimmer without blurring fat beams; (c) air noise is
// the same slow warped fbm as the haze, so beams brighten and
// thin as haze drifts through them. uv.x in [2,3] = thin line
// segment (terrain/wire): no taper, legacy along-falloff.
float4 PSBeam(GOut i) : SV_Target {
    float tRaw = i.uv.x;       // 0 at emitter, 1 at far end (2..3 = line)
    bool isLine = tRaw > 1.5 && tRaw < 3.5;
    bool isSeg = tRaw > 3.5; // v22 geometric segment: uniform profile
    float t = isSeg ? tRaw - 4.0 : (isLine ? tRaw - 2.0 : tRaw);
    float v = i.uv.y;          // -1..1 across the quad
    float taper = (isLine || isSeg) ? 1.0
                         : 1.0 - 0.62 * smoothstep(0.15, 1.0, t);
    float vv = v / max(taper, 0.20);
    float av = abs(vv);
    float fw = fwidth(vv) + 1e-4;         // pixel footprint in vv units
    float halo = pow(saturate(1.0 - av), 3.0) * 0.22;
    float sigM = 0.1443;                  // exp(-v^2*24) sigma
    float sigMe = sqrt(sigM * sigM + fw * fw * 0.36);
    float mid = exp(-vv * vv / (2.0 * sigMe * sigMe)) * (sigM / sigMe);
    float sigC = 0.0477;                  // exp(-v^2*220) sigma
    float sigCe = sqrt(sigC * sigC + fw * fw * 0.36);
    float coreAmp = 2.60;                 // v8 hot core
    float core = exp(-vv * vv / (2.0 * sigCe * sigCe))
               * coreAmp * (sigC / sigCe);
    float along = isSeg
        ? smoothstep(0.0, 0.012, t)
          * (1.0 - smoothstep(0.985, 1.0, t) * 0.25)
        : isLine
        ? smoothstep(0.0, 0.025, t)
          * (1.0 - smoothstep(0.72, 1.0, t) * 0.88) / (1.0 + t * 0.50)
        : smoothstep(0.0, 0.025, t)
          * (1.0 - smoothstep(0.60, 1.0, t) * 0.94) / (1.0 + t * 0.65);
    float2 ap = i.wpos * 2.3;
    float awarp = fbm2(ap * 0.7 + float2(gMisc.x * 0.030,
                                         -gMisc.x * 0.018));
    float air = 0.84 + 0.32 * fbm2(ap + (awarp - 0.5) * 1.4
                                   + float2(-gMisc.x * 0.045,
                                            gMisc.x * 0.026));
    float3 col = i.col.rgb * (halo + mid)
               + lerp(i.col.rgb, float3(1.0, 1.0, 1.0), 0.55) * core;
    return float4(col * along * air * i.col.a, 1.0);
}

float4 PSSheet(GOut i) : SV_Target {
    float t = i.uv.x;
    float av = abs(i.uv.y);
    float body = smoothstep(1.0, 0.10, av);
    float edge = exp(-pow((av - 0.94) * 13.0, 2.0)) * 0.85;
    float along = exp(-t * 1.55) * smoothstep(0.0, 0.03, t);
    float streak = 0.82 + 0.36 * vnoise(float2(i.uv.y * 7.0, t * 4.0 - gMisc.x * 0.8));
    float3 col = i.col.rgb * (body * 0.22 + edge * 0.75) * along * streak;
    return float4(col * i.col.a, 1.0);
}

float4 PSGlow(GOut i) : SV_Target {
    float2 d = i.uv - 0.5;
    float r2 = dot(d, d) * 4.0;
    // soft round particle: wide halo, smooth body, small hot core;
    // smoothstep mask kills the square quad edge completely
    float mask = smoothstep(1.0, 0.55, r2);
    float a = (exp(-r2 * 3.2) * 0.55 + exp(-r2 * 9.0) * 0.95
               + exp(-r2 * 30.0) * 1.60) * mask;
    float3 col = lerp(i.col.rgb, float3(1.0, 1.0, 1.0),
                      exp(-r2 * 26.0) * 0.35);
    return float4(col * a * i.col.a, 1.0);
}

// FLASH mode: the whole screen breathes with the loudness envelope.
// Color follows the palette (bass pulls toward primary, treble toward
// secondary); the kick adds a colored swell, never a white strobe --
// white flashes still come only from the rate-limited composite flash
// (max 4/s, capped), so the photosensitivity discipline is unchanged.
float4 PSFlash(VSOut inp) : SV_Target {
    float2 u = float2(inp.uv.x * 2.0 - 1.0, 1.0 - inp.uv.y * 2.0);
    float aspect = gMisc2.x;
    float2 pa = float2(u.x * aspect, u.y);
    float env = gMisc4.z;        // fast envelope
    float slow = gMisc4.w;       // slow breathing reference
    float loud = gMisc3.x;
    float kick = gMisc3.y;
    float t = gMisc.x;
    // radial falloff: center hottest, edges keep some glow at high env
    // v15 motion exaggeration: hot center wanders, radius punches
    // with the kick, smoke drifts fast -- never a static wash
    float2 ctr = float2(sin(t * 0.9) * 0.35, cos(t * 0.7) * 0.22)
               * (0.4 + 0.6 * saturate(env));
    float r = length(pa - ctr) / max(aspect, 1.0);
    float core = exp(-r * r * (3.4 - 2.2 * saturate(env)
                               - 1.1 * kick));
    float halo = exp(-r * r * 0.55) * 0.55;
    // slow smoke drift so a held loud section still moves
    float smoke = vnoise(pa * 1.6 + float2(t * 0.34, -t * 0.20)) * 0.6
                + vnoise(pa * 3.4 + float2(-t * 0.55, t * 0.18)) * 0.4;
    float mixv = saturate(0.5 + (gMisc2.w - gMisc.z) * 0.9
                          + (u.x * 0.5 + 0.5 - 0.5) * 0.35);
    float3 base = lerp(gCol0.rgb, gCol1.rgb, mixv);
    float amp = (0.05 + 1.85 * env * env + 0.95 * kick * env)
              * (0.55 + 0.85 * smoke) * gMisc.y;
    float3 col = base * amp * (0.35 + core + halo * saturate(env));
    // hot center whitens only near the peak, and only in the middle
    col += float3(1.0, 0.98, 0.95) * core * core
         * saturate(env - 0.82) * 1.4 * gMisc.y;
    // quiet floor: faint palette wash that tracks the slow envelope
    col += base * (0.012 + 0.10 * slow * slow) * (0.6 + 0.4 * smoke);
    return float4(col, 1.0);
}

// Backdrop for the image modes (RIBBON / TERRAIN / WIREFRAME / ORB):
// deep blue -> purple gradient with a soft horizon glow, kept dark so
// the additive geometry carries the picture.
float4 PSBackdrop(VSOut inp) : SV_Target {
    if (gMisc4.x > 6.5) {
        // ORB (v20): near-black background with the frozen ring
        // color spilling out as a two-scale glow (measured on
        // reference crops: mean value 0.14 at 1.1-1.2R, 0.08 at
        // 1.2-1.35R, vs the old blue-purple gradient backdrop
        // which read as a different mode entirely). Aspect-
        // corrected so the glow is round; NE/SW corners darken
        // slightly (Trapcode Shadowlet, per source survey).
        float2 u = float2(inp.uv.x * 2.0 - 1.0, 1.0 - inp.uv.y * 2.0);
        float2 d = float2((u.x - 0.412) * gMisc2.x, u.y);
        float r2 = dot(d, d);
        float3 col = float3(0.003, 0.003, 0.006)
                   + gCol0.rgb * (0.045 * exp(-r2 * 2.0)
                                  + 0.030 * exp(-r2 * 0.38));
        float sh = 0.5 + 0.5 * sin(2.0 * atan2(d.y, d.x));
        col *= 1.0 - 0.16 * sh * sh * saturate(r2);
        col *= 0.35 + 0.65 * saturate(gMisc.y);
        return float4(col, 1.0);
    }
    if (gMisc4.x > 3.5 && gMisc4.x < 4.5) {
        // WAVE RIBBON reference background: near-pure-black top,
        // saturated purple glow rising from bottom-center, cyan
        // bleed from both side edges, low-frequency haze mottle.
        float2 p = inp.uv; // x 0..1, y 0 top .. 1 bottom
        float3 col = lerp(float3(0.004, 0.006, 0.008),
                          float3(0.050, 0.020, 0.090),
                          smoothstep(0.25, 0.75, p.y));
        float2 dp = float2((p.x - 0.53) / 0.40, (p.y - 1.05) / 0.45);
        col += float3(0.13, 0.015, 0.19) * exp(-dot(dp, dp));
        float2 dl = float2((p.x + 0.08) / 0.30, (p.y - 0.50) / 0.38);
        col += float3(0.01, 0.07, 0.08) * exp(-dot(dl, dl));
        float2 dr = float2((p.x - 1.08) / 0.32, (p.y - 0.58) / 0.40);
        col += float3(0.01, 0.08, 0.09) * exp(-dot(dr, dr));
        float hz = vnoise(p * float2(3.0, 2.2)
                          + float2(gMisc.x * 0.02, 0.0));
        col *= 0.85 + 0.30 * hz;
        col *= 0.35 + 0.65 * saturate(gMisc.y);
        return float4(col, 1.0);
    }
    float2 u = float2(inp.uv.x * 2.0 - 1.0, 1.0 - inp.uv.y * 2.0);
    float t = gMisc.x;
    // smooth 4-stop vertical gradient (no kink at the horizon line)
    float3 col = float3(0.003, 0.003, 0.016);
    col = gradStop(u.y, -1.0, col, -0.25, float3(0.012, 0.008, 0.050));
    col = gradStop(u.y, -0.25, col, 0.30, float3(0.034, 0.016, 0.092));
    col = gradStop(u.y, 0.30, col, 1.0, float3(0.006, 0.010, 0.040));
    float horizon = exp(-abs(u.y + 0.08) * 5.0) * 0.05;
    col += float3(0.10, 0.25, 0.85) * horizon * (0.5 + 0.8 * gMisc3.x);
    float drift = vnoise(u * float2(2.0, 1.4) + float2(t * 0.03, 0.0));
    col *= 0.85 + 0.30 * drift;
    col *= 0.35 + 0.65 * saturate(gMisc.y);
    return float4(col, 1.0);
}

// WAVE RIBBON (v15, rebuilt from pixel analysis of the reference
// image): a twisted single ribbon -- two antiphase edge strands
// pinching into lens-shaped eyes, a bright core band through the
// middle, smoke ghosts. Brightness peaks at the RIM, not the
// center. uv.y = -1..1 across the quad; uv.x encodes the part:
// [0,1] surface fill, [2,3] edge strand, [4,5] ghost strand,
// [6,7] core band (fractional part = x along the ribbon).
float4 PSRibbon(GOut i) : SV_Target {
    float v = i.uv.y;
    float av = abs(v);
    float kind = floor(i.uv.x);
    float x01 = frac(i.uv.x);
    float smoke = vnoise(float2(x01 * 5.0 - gMisc.x * 0.22,
                                v * 1.6 + gMisc.x * 0.07)) * 0.65
                + vnoise(float2(x01 * 11.0 - gMisc.x * 0.45,
                                v * 3.0 - gMisc.x * 0.12)) * 0.35;
    float mottle = 0.82 + 0.36 * smoke; // +-18% smoke, as measured
    float prof;
    float whiteK;
    if (kind < 0.5) {
        // surface fill: U-shaped, rim brighter than the plateau
        prof = 0.34 + 0.22 * pow(av, 2.5);
        whiteK = 0.10 * pow(av, 3.0);
    } else if (kind < 2.5) {
        // edge strand: white-hot core + colored halo + wide smoke
        prof = exp(-v * v * 26.0) * 1.00
             + exp(-v * v * 3.4) * 0.38
             + exp(-v * v * 0.55) * 0.12;
        whiteK = exp(-v * v * 14.0) * 0.45;
    } else if (kind < 4.5) {
        // ghost strand: halo only, no hot core, softer
        prof = exp(-v * v * 2.2) * 0.55 + exp(-v * v * 0.45) * 0.20;
        whiteK = exp(-v * v * 6.0) * 0.18;
    } else {
        // core band: brightest, whitest, soft shoulders
        prof = exp(-v * v * 7.0) * 0.90 + exp(-v * v * 1.1) * 0.30;
        whiteK = exp(-v * v * 4.5) * 0.55;
    }
    float3 col = lerp(i.col.rgb, float3(1.0, 1.0, 1.0), whiteK);
    return float4(col * prof * mottle * i.col.a, 1.0);
}

// Bars: uv.y carries the ABSOLUTE height fraction (0 at baseline,
// 1 at full scale), so the traffic gradient is fixed in screen space
// and perfectly continuous inside each bar. Vertex color carries the
// preset gradient for the other presets (multi-strip, see geometry).
float4 PSBar(GOut i) : SV_Target {
    float edge = smoothstep(0.0, 0.10, i.uv.x)
               * smoothstep(1.0, 0.90, i.uv.x);
    float3 col = i.col.rgb;
    if (gMisc4.y > 0.5 && gMisc4.y < 1.5) // BC_TRAFFIC
        // v17: drive already soft-capped in geometry (amp ~0.88)
        // so ACES+bloom cannot wash pure hues to pastel/white.
        col = trafficGradient(i.uv.y) * i.col.a;
    // glass sheen: bright left third, gentle vertical light falloff
    // (kept mild in v17: strong sheen pushed bars into ACES white)
    float sheen = 0.90 + 0.18 * exp(-pow((i.uv.x - 0.30) * 2.6, 2.0));
    float vlight = 0.96 + 0.08 * saturate(i.uv.y);
    return float4(col * edge * sheen * vlight, 1.0);
}

// ORB ring (v20, profile measured on reference crops): uv.y is
// signed distance from the bright core in units of R (0 = core,
// negative inside, positive into the halo skirt); uv.x is 0 at the
// inner clip edge, 1 at the core, 2 at the skirt edge. The old v19
// profile was a solid annulus with a hard outer edge (radial mean
// 0.85 at 0.9-1.0R, 0.20 at 1.0-1.1R); reference crops measure
// 0.72 / 0.52 / 0.14 / 0.08 across 0.9-1.3R -- a soft tube whose
// glow shoulder carries well past the core. Profile below is a
// gaussian core (FWHM ~0.11R) + exponential shoulder + wide skirt
// + inner fold fill that decays inward from the core, faded at the
// scalloped inner clip so no hard contour shows. Vertex alpha
// carries lobe strength + diagonal shadowlet; the core whitens
// only slightly (colored rings stay saturated in the references).
float4 PSOrbRing(GOut i) : SV_Target {
    float d = i.uv.y;
    float innerFade = smoothstep(0.0, 0.5, i.uv.x);
    float core = 1.25 * exp(-pow(d / 0.045, 2.0));
    float shoulder = 0.20 * exp(-abs(d) / 0.055);
    float wide = 0.04 * exp(-abs(d) / 0.18);
    float fill = d < 0.0 ? 0.95 * exp(d / 0.20) * innerFade : 0.0;
    float prof = core + shoulder + wide + fill;
    if (d < -0.03) prof *= 0.25 + 0.75 * innerFade;
    // faint particle grain (Trapcode dots, not a CG tube)
    prof *= 0.94 + 0.06 * vnoise(i.wpos * 220.0 + gMisc.x * 0.7);
    float whiteK = 0.32 * exp(-pow(d / 0.038, 2.0));
    float3 col = lerp(i.col.rgb, float3(1.0, 1.0, 1.0), whiteK);
    return float4(col * prof * i.col.a, 1.0);
}

Texture2D gTex0 : register(t0);
Texture2D gTex1 : register(t1);
Texture2D gTex2 : register(t2);
Texture2D gTex3 : register(t3);
Texture2D gTex4 : register(t4);
SamplerState gSamp : register(s0);

float4 PSBlur(VSOut inp) : SV_Target {
    // 9-tap gaussian (linear-sampling pairs): smoother bloom falloff,
    // no ring artifacts around bright cores
    float2 dir = gBlur.xy * gBlur.zw;
    float3 c = gTex0.Sample(gSamp, inp.uv).rgb * 0.1965;
    c += gTex0.Sample(gSamp, inp.uv + dir * 1.4118).rgb * 0.2969;
    c += gTex0.Sample(gSamp, inp.uv - dir * 1.4118).rgb * 0.2969;
    c += gTex0.Sample(gSamp, inp.uv + dir * 3.2941).rgb * 0.0945;
    c += gTex0.Sample(gSamp, inp.uv - dir * 3.2941).rgb * 0.0945;
    c += gTex0.Sample(gSamp, inp.uv + dir * 5.1765).rgb * 0.0104;
    c += gTex0.Sample(gSamp, inp.uv - dir * 5.1765).rgb * 0.0104;
    return float4(c, 1.0);
}

// v21 bloom bright-pass (first pyramid level, horizontal taps):
// soft-knee threshold applied per tap BEFORE blur. Only HDR
// values above the knee bloom -- a single beam's mid layer stays
// clean, while a beam crossing (additive sum, 2x) or a hot core
// pushes over the knee and blooms. Haze/bars sit below it.
float3 brightKnee(float3 c) {
    float lum = max(c.r, max(c.g, c.b));
    float thr = gPost2.x, knee = max(gPost2.y, 1e-4);
    float soft = clamp(lum - thr + knee, 0.0, 2.0 * knee);
    soft = soft * soft / (4.0 * knee);
    float contrib = max(soft, lum - thr) / max(lum, 1e-4);
    return c * saturate(contrib);
}
float4 PSBright(VSOut inp) : SV_Target {
    float2 dir = gBlur.xy * gBlur.zw;
    float3 c = brightKnee(gTex0.Sample(gSamp, inp.uv).rgb) * 0.1965;
    c += brightKnee(gTex0.Sample(gSamp, inp.uv + dir * 1.4118).rgb) * 0.2969;
    c += brightKnee(gTex0.Sample(gSamp, inp.uv - dir * 1.4118).rgb) * 0.2969;
    c += brightKnee(gTex0.Sample(gSamp, inp.uv + dir * 3.2941).rgb) * 0.0945;
    c += brightKnee(gTex0.Sample(gSamp, inp.uv - dir * 3.2941).rgb) * 0.0945;
    c += brightKnee(gTex0.Sample(gSamp, inp.uv + dir * 5.1765).rgb) * 0.0104;
    c += brightKnee(gTex0.Sample(gSamp, inp.uv - dir * 5.1765).rgb) * 0.0104;
    return float4(c, 1.0);
}

// v21 TAA resolve: current jittered HDR scene (t0, sampled back
// at the true position via the jitter uv offset in gPost2.zw)
// blended with last frame's resolved picture (t1). History is
// clamped to the current 5-tap neighborhood (expanded), and the
// current weight rises with the local change, so beat hits and
// pattern jumps stay sharp while static thin lines integrate
// ~2-3 subpixel phases and stop crawling. gComp.w = current
// weight (raised on kicks/drops by the CPU), gBlur.zw = texel.
float4 PSTAA(VSOut inp) : SV_Target {
    float2 uv = inp.uv;
    float2 juv = uv + gPost2.zw;
    float3 cur = gTex0.Sample(gSamp, juv).rgb;
    float2 tx = gBlur.zw;
    float3 mn = cur, mx = cur;
    float3 s;
    s = gTex0.Sample(gSamp, juv + float2(tx.x, 0)).rgb;
    mn = min(mn, s); mx = max(mx, s);
    s = gTex0.Sample(gSamp, juv - float2(tx.x, 0)).rgb;
    mn = min(mn, s); mx = max(mx, s);
    s = gTex0.Sample(gSamp, juv + float2(0, tx.y)).rgb;
    mn = min(mn, s); mx = max(mx, s);
    s = gTex0.Sample(gSamp, juv - float2(0, tx.y)).rgb;
    mn = min(mn, s); mx = max(mx, s);
    float3 hist = gTex1.Sample(gSamp, uv).rgb;
    float3 pad = (mx - mn) * 0.12 + 0.02;
    hist = clamp(hist, mn - pad, mx + pad);
    float alpha = max(gComp.w,
                      saturate(length(cur - hist) * 0.85));
    if (alpha > 0.999) return float4(cur, 1.0); // reset: ignore history
    return float4(lerp(hist, cur, alpha), 1.0);
}

float3 aces(float3 x) {
    return saturate(x * (2.51 * x + 0.03) / (x * (2.43 * x + 0.59) + 0.14));
}
float4 PSFinal(VSOut inp) : SV_Target {
    float2 uv = inp.uv;
    // subtle chromatic aberration, grows toward the edges
    float2 ca = (uv - 0.5) * 0.0038;
    float3 scene;
    scene.r = gTex0.Sample(gSamp, uv + ca).r;
    scene.g = gTex0.Sample(gSamp, uv).g;
    scene.b = gTex0.Sample(gSamp, uv - ca).b;
    float3 bloom = gTex1.Sample(gSamp, uv).rgb * 0.50
                 + gTex2.Sample(gSamp, uv).rgb * 0.42
                 + gTex3.Sample(gSamp, uv).rgb * 0.34
                 + gTex4.Sample(gSamp, uv).rgb * 0.30;
    // v17: in pure BARS mode bloom mostly washes the saturated
    // gradient toward white; keep a whisper of it only.
    if (gMisc4.x > 0.5 && gMisc4.x < 1.5) bloom *= 0.35;
    float3 col = aces((scene + bloom * gComp.y) * gComp.w);
    float2 d = uv - 0.5;
    col *= 1.0 - dot(d, d) * 0.34;                       // gentle vignette
    col += gFlash.rgb * gFlash.a * (1.0 - col);          // clean flash, no residue
    col *= (1.0 - gComp.x);                              // blackout
    // saturation lift keeps gradients vivid after ACES; v17 bars
    // modes get a strong lift (user: saturation 100, colors pale)
    float lum = dot(col, float3(0.2126, 0.7152, 0.0722));
    float satBoost = (gMisc4.x > 0.5 && gMisc4.x < 2.5) ? 1.55 : 1.12;
    col = saturate(lerp(float3(lum, lum, lum), col, satBoost));
    // ordered-ish dither at 1/255 steps: smooth gradients, no banding
    float2 dp = uv * float2(1920.0, 1080.0);
    float dith = (hash21(dp + frac(gComp.z) * 17.0)
                + hash21(dp * 0.5 - frac(gComp.z) * 29.0) - 1.0) / 255.0;
    return float4(col + dith, 1.0);
}
)HLSL";

// Multi-display mirror: one borderless window + swapchain per selected
// display, all fed from the same rendered scene (composite per output,
// so different resolutions/aspects just resample the same picture).
struct Output {
    HWND hwnd = nullptr;
    IDXGISwapChain* swap = nullptr;
    ID3D11RenderTargetView* backRTV = nullptr;
    int monIdx = 0;
    int w = 0, h = 0;
    bool isMain = false;
};
static std::vector<Output> g_outputs;

// ---------------------------------------------------------------- D3D11
struct ParamsCB { float misc[4]; float col0[4]; float col1[4]; float misc2[4];
                  float misc3[4]; float misc4[4]; float bands[64];
                  float jitter[4]; };
struct PostCB { float blur[4]; float flash[4]; float comp[4]; float extra[4]; };
struct GVertex { float x, y, u, v, r, g, b, a; };

static const int BLOOM_LEVELS = 4;
struct Renderer {
    ID3D11Device* dev = nullptr;
    ID3D11DeviceContext* ctx = nullptr;
    IDXGISwapChain* swap = nullptr;
    ID3D11RenderTargetView* backRTV = nullptr;
    ID3D11VertexShader* vsQuad = nullptr;
    ID3D11VertexShader* vsGeom = nullptr;
    ID3D11PixelShader* psHaze = nullptr;
    ID3D11PixelShader* psBeam = nullptr;
    ID3D11PixelShader* psSheet = nullptr;
    ID3D11PixelShader* psGlow = nullptr;
    ID3D11PixelShader* psBar = nullptr;
    ID3D11PixelShader* psFlash = nullptr;
    ID3D11PixelShader* psBackdrop = nullptr;
    ID3D11PixelShader* psRibbon = nullptr;
    ID3D11PixelShader* psOrb = nullptr;
    ID3D11PixelShader* psBlur = nullptr;
    ID3D11PixelShader* psBright = nullptr;
    ID3D11PixelShader* psTaa = nullptr;
    ID3D11PixelShader* psFinal = nullptr;
    ID3D11InputLayout* geomLayout = nullptr;
    ID3D11Buffer* cbParams = nullptr;
    ID3D11Buffer* cbPost = nullptr;
    ID3D11Buffer* geomVB = nullptr;
    ID3D11BlendState* blendAdd = nullptr;
    ID3D11BlendState* blendNone = nullptr;
    ID3D11SamplerState* sampler = nullptr;
    ID3D11RasterizerState* raster = nullptr;
    ID3D11DepthStencilState* depthOff = nullptr;
    // supersampled HDR scene target
    ID3D11Texture2D* sceneTex = nullptr;
    ID3D11RenderTargetView* sceneRTV = nullptr;
    ID3D11ShaderResourceView* sceneSRV = nullptr;
    // v21 TAA history: ping-pong resolved HDR targets (inner size)
    ID3D11Texture2D* taaTex[2] = {};
    ID3D11RenderTargetView* taaRTV[2] = {};
    ID3D11ShaderResourceView* taaSRV[2] = {};
    int taaHist = 0;       // index holding last frame's resolved picture
    bool taaReset = true;  // first frame / resize / SS change: no history
    // bloom pyramid: A = horizontal result, B = vertical result (level output)
    ID3D11Texture2D* bloomTexA[BLOOM_LEVELS] = {};
    ID3D11Texture2D* bloomTexB[BLOOM_LEVELS] = {};
    ID3D11RenderTargetView* bloomRTVA[BLOOM_LEVELS] = {};
    ID3D11RenderTargetView* bloomRTVB[BLOOM_LEVELS] = {};
    ID3D11ShaderResourceView* bloomSRVA[BLOOM_LEVELS] = {};
    ID3D11ShaderResourceView* bloomSRVB[BLOOM_LEVELS] = {};
    int bloomW[BLOOM_LEVELS] = {}, bloomH[BLOOM_LEVELS] = {};
    int width = 1280, height = 720;   // output (window) size
    int innerW = 1280, innerH = 720;  // supersampled scene size
    float ss = 1.0f, ssCap = 1.0f;    // supersample factor / cap by resolution
    bool ok = false;
};
static Renderer g_r;
static const int MAX_VERTS = 393216; // dense terrain/wire/orb geometry

template <typename T> static void safeRelease(T*& p) { if (p) { p->Release(); p = nullptr; } }

// D3DCompile is loaded dynamically: some cross toolchains lack the import lib,
// and d3dcompiler_47.dll ships with Windows itself.
typedef HRESULT (WINAPI *PFN_D3DCompile)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*,
    ID3DInclude*, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob**, ID3DBlob**);
static PFN_D3DCompile loadD3DCompile() {
    static PFN_D3DCompile fn = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        HMODULE m = LoadLibraryA("d3dcompiler_47.dll");
        if (!m) m = LoadLibraryA("d3dcompiler_43.dll");
        if (m) fn = (PFN_D3DCompile)GetProcAddress(m, "D3DCompile");
        if (!fn) logf_("d3dcompiler DLL not found");
    }
    return fn;
}
static bool compileShader(const char* entry, const char* target, ID3DBlob** out) {
    PFN_D3DCompile pD3DCompile = loadD3DCompile();
    if (!pD3DCompile) return false;
    ID3DBlob* err = nullptr;
    HRESULT hr = pD3DCompile(SHADER_SRC, strlen(SHADER_SRC), "scene.hlsl", nullptr, nullptr,
                            entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, out, &err);
    if (FAILED(hr)) {
        logf_("shader %s compile failed: %s", entry,
              err ? (const char*)err->GetBufferPointer() : "?");
        if (err) err->Release();
        return false;
    }
    if (err) err->Release();
    return true;
}

static bool createTarget(int w, int h, ID3D11Texture2D** tex,
                         ID3D11RenderTargetView** rtv, ID3D11ShaderResourceView** srv) {
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = w; td.Height = h; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R16G16B16A16_FLOAT; td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(g_r.dev->CreateTexture2D(&td, nullptr, tex))) return false;
    if (FAILED(g_r.dev->CreateRenderTargetView(*tex, nullptr, rtv))) return false;
    if (FAILED(g_r.dev->CreateShaderResourceView(*tex, nullptr, srv))) return false;
    return true;
}
static void releaseTargets() {
    safeRelease(g_r.sceneTex); safeRelease(g_r.sceneRTV); safeRelease(g_r.sceneSRV);
    for (int i = 0; i < 2; i++) {
        safeRelease(g_r.taaTex[i]); safeRelease(g_r.taaRTV[i]);
        safeRelease(g_r.taaSRV[i]);
    }
    g_r.taaReset = true;
    for (int i = 0; i < BLOOM_LEVELS; i++) {
        safeRelease(g_r.bloomTexA[i]); safeRelease(g_r.bloomRTVA[i]); safeRelease(g_r.bloomSRVA[i]);
        safeRelease(g_r.bloomTexB[i]); safeRelease(g_r.bloomRTVB[i]); safeRelease(g_r.bloomSRVB[i]);
    }
}
static float ssCapFor(int w, int h) {
    double px = (double)w * h;
    double cap = sqrt(8300000.0 / std::max(px, 1.0)); // internal <= ~4K pixels
    return clampf((float)cap, 1.0f, 2.0f);
}
static bool createTargets() {
    releaseTargets();
    g_r.innerW = std::max(2, (int)lroundf(g_r.width * g_r.ss));
    g_r.innerH = std::max(2, (int)lroundf(g_r.height * g_r.ss));
    if (!createTarget(g_r.innerW, g_r.innerH, &g_r.sceneTex, &g_r.sceneRTV, &g_r.sceneSRV))
        return false;
    for (int i = 0; i < 2; i++)
        if (!createTarget(g_r.innerW, g_r.innerH, &g_r.taaTex[i],
                          &g_r.taaRTV[i], &g_r.taaSRV[i]))
            return false;
    g_r.taaHist = 0; g_r.taaReset = true;
    int w = g_r.innerW, h = g_r.innerH;
    for (int i = 0; i < BLOOM_LEVELS; i++) {
        w = std::max(2, w / 2); h = std::max(2, h / 2);
        g_r.bloomW[i] = w; g_r.bloomH[i] = h;
        if (!createTarget(w, h, &g_r.bloomTexA[i], &g_r.bloomRTVA[i], &g_r.bloomSRVA[i]))
            return false;
        if (!createTarget(w, h, &g_r.bloomTexB[i], &g_r.bloomRTVB[i], &g_r.bloomSRVB[i]))
            return false;
    }
    logf_("targets: output %dx%d, internal %dx%d (SS %.2f)", g_r.width, g_r.height,
          g_r.innerW, g_r.innerH, g_r.ss);
    return true;
}

static bool initD3D(HWND hwnd, int w, int h) {
    g_r.width = w; g_r.height = h;
    g_r.ssCap = ssCapFor(w, h);
    g_r.ss = g_r.ssCap;
    DXGI_SWAP_CHAIN_DESC sd = {};
    sd.BufferCount = 2;
    sd.BufferDesc.Width = w; sd.BufferDesc.Height = h;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60; sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL got;
    HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2, D3D11_SDK_VERSION,
        &sd, &g_r.swap, &g_r.dev, &got, &g_r.ctx);
    if (FAILED(hr)) {
        logf_("D3D11 hardware failed 0x%08lx, trying WARP", hr);
        hr = D3D11CreateDeviceAndSwapChain(
            nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 2, D3D11_SDK_VERSION,
            &sd, &g_r.swap, &g_r.dev, &got, &g_r.ctx);
        if (FAILED(hr)) { logf_("D3D11 WARP failed 0x%08lx", hr); return false; }
    }
    ID3D11Texture2D* back = nullptr;
    g_r.swap->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&back);
    g_r.dev->CreateRenderTargetView(back, nullptr, &g_r.backRTV);
    safeRelease(back);

    ID3DBlob* blob = nullptr;
    auto makeVS = [&](const char* entry, ID3D11VertexShader** out) {
        if (!compileShader(entry, "vs_5_0", &blob)) return false;
        g_r.dev->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, out);
        safeRelease(blob);
        return *out != nullptr;
    };
    auto makePS = [&](const char* entry, ID3D11PixelShader** out) {
        if (!compileShader(entry, "ps_5_0", &blob)) return false;
        g_r.dev->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, out);
        safeRelease(blob);
        return *out != nullptr;
    };
    if (!makeVS("VSQuad", &g_r.vsQuad)) return false;
    if (!compileShader("VSGeom", "vs_5_0", &blob)) return false;
    g_r.dev->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &g_r.vsGeom);
    D3D11_INPUT_ELEMENT_DESC layout[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    g_r.dev->CreateInputLayout(layout, 3, blob->GetBufferPointer(), blob->GetBufferSize(),
                               &g_r.geomLayout);
    safeRelease(blob);
    if (!makePS("PSHaze", &g_r.psHaze)) return false;
    if (!makePS("PSBeam", &g_r.psBeam)) return false;
    if (!makePS("PSSheet", &g_r.psSheet)) return false;
    if (!makePS("PSGlow", &g_r.psGlow)) return false;
    if (!makePS("PSBar", &g_r.psBar)) return false;
    if (!makePS("PSFlash", &g_r.psFlash)) return false;
    if (!makePS("PSBackdrop", &g_r.psBackdrop)) return false;
    if (!makePS("PSRibbon", &g_r.psRibbon)) return false;
    if (!makePS("PSOrbRing", &g_r.psOrb)) return false;
    if (!makePS("PSBlur", &g_r.psBlur)) return false;
    if (!makePS("PSBright", &g_r.psBright)) return false;
    if (!makePS("PSTAA", &g_r.psTaa)) return false;
    if (!makePS("PSFinal", &g_r.psFinal)) return false;

    auto makeCB = [&](UINT size, ID3D11Buffer** out) {
        D3D11_BUFFER_DESC bd = {};
        bd.ByteWidth = size; bd.Usage = D3D11_USAGE_DYNAMIC;
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER; bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        return SUCCEEDED(g_r.dev->CreateBuffer(&bd, nullptr, out));
    };
    if (!makeCB(sizeof(ParamsCB), &g_r.cbParams)) return false;
    if (!makeCB(sizeof(PostCB), &g_r.cbPost)) return false;

    D3D11_BUFFER_DESC vb = {};
    vb.ByteWidth = (UINT)(MAX_VERTS * sizeof(GVertex));
    vb.Usage = D3D11_USAGE_DYNAMIC; vb.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    vb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(g_r.dev->CreateBuffer(&vb, nullptr, &g_r.geomVB))) return false;

    D3D11_BLEND_DESC bl = {};
    bl.RenderTarget[0].BlendEnable = TRUE;
    bl.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
    bl.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
    bl.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bl.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bl.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
    bl.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bl.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    g_r.dev->CreateBlendState(&bl, &g_r.blendAdd);
    D3D11_BLEND_DESC bn = {};
    bn.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    g_r.dev->CreateBlendState(&bn, &g_r.blendNone);

    D3D11_SAMPLER_DESC sm = {};
    sm.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sm.AddressU = sm.AddressV = sm.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    g_r.dev->CreateSamplerState(&sm, &g_r.sampler);

    D3D11_RASTERIZER_DESC rs = {};
    rs.FillMode = D3D11_FILL_SOLID; rs.CullMode = D3D11_CULL_NONE;
    g_r.dev->CreateRasterizerState(&rs, &g_r.raster);
    D3D11_DEPTH_STENCIL_DESC ds = {};
    ds.DepthEnable = FALSE; ds.StencilEnable = FALSE;
    g_r.dev->CreateDepthStencilState(&ds, &g_r.depthOff);

    if (!createTargets()) { logf_("createTargets failed"); return false; }
    g_r.ok = true;
    for (auto& o : g_outputs) if (o.isMain) {
        o.swap = g_r.swap; o.backRTV = g_r.backRTV; o.w = w; o.h = h;
    }
    logf_("D3D11 initialized %dx%d SS=%.2f", w, h, g_r.ss);
    return true;
}

// Scene (HDR + bloom) size: the largest selected display, so mirror
// outputs never upscale a small render. Swapchains resize separately.
static void resizeScene(int w, int h) {
    if (!g_r.ok || w <= 0 || h <= 0) return;
    if (w == g_r.width && h == g_r.height && g_r.sceneRTV) return;
    g_r.width = w; g_r.height = h;
    g_r.ssCap = ssCapFor(w, h);
    g_r.ss = std::min(g_r.ss, g_r.ssCap);
    if (g_r.ss < 1.0f) g_r.ss = g_r.ssCap;
    createTargets();
}
static void resizeSwapFor(Output& o, int w, int h) {
    if (!g_r.ok || w <= 0 || h <= 0) return;
    IDXGISwapChain* swap = o.isMain ? g_r.swap : o.swap;
    if (!swap) { o.w = w; o.h = h; return; }
    if (o.w == w && o.h == h && (o.isMain ? g_r.backRTV : o.backRTV)) return;
    if (o.isMain) safeRelease(g_r.backRTV); else safeRelease(o.backRTV);
    swap->ResizeBuffers(2, w, h, DXGI_FORMAT_R8G8B8A8_UNORM, 0);
    ID3D11Texture2D* back = nullptr;
    swap->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&back);
    ID3D11RenderTargetView* rtv = nullptr;
    if (back) { g_r.dev->CreateRenderTargetView(back, nullptr, &rtv); safeRelease(back); }
    if (o.isMain) { g_r.backRTV = rtv; o.backRTV = rtv; o.swap = swap; }
    else o.backRTV = rtv;
    o.w = w; o.h = h;
}
// Legacy single-window resize (windowed main drag): swap + scene together.
static void resizeD3D(int w, int h) {
    if (!g_r.ok || w <= 0 || h <= 0) return;
    for (auto& o : g_outputs) if (o.isMain) resizeSwapFor(o, w, h);
    resizeScene(w, h);
}
// Create a swapchain for an extra output window on the shared device.
static bool createExtraSwap(Output& o, int w, int h) {
    if (!g_r.ok || !o.hwnd) return false;
    if (o.swap && o.backRTV) { resizeSwapFor(o, w, h); return true; }
    safeRelease(o.backRTV); safeRelease(o.swap);
    IDXGIDevice* dxgiDev = nullptr;
    IDXGIAdapter* adapter = nullptr;
    IDXGIFactory* factory = nullptr;
    bool ok = false;
    if (SUCCEEDED(g_r.dev->QueryInterface(__uuidof(IDXGIDevice),
                                          (void**)&dxgiDev))
        && SUCCEEDED(dxgiDev->GetAdapter(&adapter))
        && SUCCEEDED(adapter->GetParent(__uuidof(IDXGIFactory),
                                        (void**)&factory))) {
        DXGI_SWAP_CHAIN_DESC sd = {};
        sd.BufferCount = 2;
        sd.BufferDesc.Width = w; sd.BufferDesc.Height = h;
        sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        sd.BufferDesc.RefreshRate.Numerator = 60;
        sd.BufferDesc.RefreshRate.Denominator = 1;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.OutputWindow = o.hwnd;
        sd.SampleDesc.Count = 1;
        sd.Windowed = TRUE;
        sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        if (SUCCEEDED(factory->CreateSwapChain(g_r.dev, &sd, &o.swap))) {
            factory->MakeWindowAssociation(o.hwnd, DXGI_MWA_NO_ALT_ENTER);
            ID3D11Texture2D* back = nullptr;
            o.swap->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&back);
            if (back) {
                g_r.dev->CreateRenderTargetView(back, nullptr, &o.backRTV);
                safeRelease(back);
            }
            o.w = w; o.h = h;
            ok = o.backRTV != nullptr;
        }
    }
    if (factory) factory->Release();
    if (adapter) adapter->Release();
    if (dxgiDev) dxgiDev->Release();
    if (!ok) logf_("extra output swapchain creation failed (monitor %d)",
                   o.monIdx);
    return ok;
}
// dynamic supersampling: shed internal resolution if the GPU can't hold
// vsync, restore it when there is headroom (e.g. 120 Hz displays)
static void adaptSupersample(float dtEma, double now) {
    if (!g_r.ok) return;
    static double lastChange = -100;
    static int slowChecks = 0, fastChecks = 0;
    if (now - lastChange < 6.0) return; // cooldown: texture realloc is a hitch
    if (dtEma > 0.0210f) { slowChecks++; fastChecks = 0; }
    else if (dtEma < 0.0095f) { fastChecks++; slowChecks = 0; }
    else { slowChecks = 0; fastChecks = 0; }
    if (slowChecks >= 3 && g_r.ss > 1.0f) {
        g_r.ss = std::max(1.0f, g_r.ss - 0.25f);
        logf_("SS down -> %.2f (frame %.1f ms)", g_r.ss, dtEma * 1000.0f);
        createTargets();
        lastChange = now; slowChecks = 0;
    } else if (fastChecks >= 6 && g_r.ss < g_r.ssCap) {
        g_r.ss = std::min(g_r.ssCap, g_r.ss + 0.25f);
        logf_("SS up -> %.2f (frame %.1f ms)", g_r.ss, dtEma * 1000.0f);
        createTargets();
        lastChange = now; fastChecks = 0;
    }
}

static void setViewport(int w, int h) {
    D3D11_VIEWPORT vp = {};
    vp.Width = (float)w; vp.Height = (float)h; vp.MaxDepth = 1.0f;
    g_r.ctx->RSSetViewports(1, &vp);
}
static void updateCB(ID3D11Buffer* buf, const void* data, size_t size) {
    D3D11_MAPPED_SUBRESOURCE m;
    if (SUCCEEDED(g_r.ctx->Map(buf, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        memcpy(m.pData, data, size);
        g_r.ctx->Unmap(buf, 0);
    }
}

// ---------------------------------------------------------------- geometry build
struct Batch { std::vector<GVertex> v; };
static Batch g_bHaze, g_bSheets, g_bBeams, g_bGlows, g_bBars;
static Batch g_bFx, g_bRibbon, g_bDots, g_bOrb; // image modes (ribbon/terrain/wire/orb)

static void pushQuad(std::vector<GVertex>& v,
                     float x0, float y0, float x1, float y1,
                     float x2, float y2, float x3, float y3,
                     float r, float g, float b, float a,
                     float rTop, float gTop, float bTop) {
    // corners: 0=bottom-left uv(0,0) 1=bottom-right uv(1,0)
    //          2=top-left    uv(0,1) 3=top-right    uv(1,1)
    GVertex q[6] = {
        {x0, y0, 0, 0, r, g, b, a},       {x1, y1, 1, 0, r, g, b, a},
        {x2, y2, 0, 1, rTop, gTop, bTop, a},
        {x1, y1, 1, 0, r, g, b, a},       {x3, y3, 1, 1, rTop, gTop, bTop, a},
        {x2, y2, 0, 1, rTop, gTop, bTop, a},
    };
    for (auto& vv : q) v.push_back(vv);
}

static void pushQuadUV(std::vector<GVertex>& v,
                       float x0, float y0, float x1, float y1,
                       float x2, float y2, float x3, float y3,
                       float u0, float v0, float u1, float v1,
                       float r, float g, float b, float a,
                       float rTop, float gTop, float bTop) {
    GVertex q[6] = {
        {x0, y0, u0, v0, r, g, b, a},       {x1, y1, u1, v0, r, g, b, a},
        {x2, y2, u0, v1, rTop, gTop, bTop, a},
        {x1, y1, u1, v0, r, g, b, a},       {x3, y3, u1, v1, rTop, gTop, bTop, a},
        {x2, y2, u0, v1, rTop, gTop, bTop, a},
    };
    for (auto& vv : q) v.push_back(vv);
}
// Quad with independent corner colors (ribbon strips: color varies
// along x, profile across y via uv.y).
static void pushQuadUV4(std::vector<GVertex>& v,
                        float x0, float y0, float x1, float y1,
                        float x2, float y2, float x3, float y3,
                        float u0, float v0, float u1, float v1,
                        float r0, float g0, float b0, float a,
                        float r1, float g1, float b1) {
    GVertex q[6] = {
        {x0, y0, u0, v0, r0, g0, b0, a}, {x1, y1, u1, v0, r1, g1, b1, a},
        {x2, y2, u0, v1, r0, g0, b0, a},
        {x1, y1, u1, v0, r1, g1, b1, a}, {x3, y3, u1, v1, r1, g1, b1, a},
        {x2, y2, u0, v1, r0, g0, b0, a},
    };
    for (auto& vv : q) v.push_back(vv);
}
// Thin glowing line segment (drawn with the beam shader: uv.y -1..1 across).
static void pushLine(std::vector<GVertex>& v, float x0, float y0,
                     float x1, float y1, float halfW, float aspect,
                     float r, float g, float b, float a) {
    float dx = (x1 - x0) * aspect, dy = y1 - y0;
    float len = sqrtf(dx * dx + dy * dy);
    if (len < 1e-6f) return;
    float px = -dy / len * halfW / aspect, py = dx / len * halfW;
    // uv.x in [2,3] marks a line segment for PSBeam (no tip taper)
    GVertex q[6] = {
        {x0 - px, y0 - py, 2.0f, -1.0f, r, g, b, a},
        {x0 + px, y0 + py, 2.0f,  1.0f, r, g, b, a},
        {x1 - px, y1 - py, 3.0f, -1.0f, r, g, b, a},
        {x0 + px, y0 + py, 2.0f,  1.0f, r, g, b, a},
        {x1 + px, y1 + py, 3.0f,  1.0f, r, g, b, a},
        {x1 - px, y1 - py, 3.0f, -1.0f, r, g, b, a},
    };
    for (auto& vv : q) v.push_back(vv);
}
static void pushDot(std::vector<GVertex>& v, float cx, float cy, float sz,
                    float aspect, float r, float g, float b, float a) {
    float sx = sz / aspect;
    GVertex q[6] = {
        {cx - sx, cy - sz, 0.0f, 0.0f, r, g, b, a},
        {cx + sx, cy - sz, 1.0f, 0.0f, r, g, b, a},
        {cx - sx, cy + sz, 0.0f, 1.0f, r, g, b, a},
        {cx + sx, cy - sz, 1.0f, 0.0f, r, g, b, a},
        {cx + sx, cy + sz, 1.0f, 1.0f, r, g, b, a},
        {cx - sx, cy + sz, 0.0f, 1.0f, r, g, b, a},
    };
    for (auto& vv : q) v.push_back(vv);
}
static float bandAt01(float x01) {
    float pos = clampf(x01, 0.0f, 1.0f) * (NBARS - 1);
    int i0 = (int)pos, i1 = std::min(NBARS - 1, i0 + 1);
    return lerpf(g_barVal[i0], g_barVal[i1], pos - i0);
}
// blue -> violet -> magenta -> pink, smooth multi-stop (smoothstep
// between stops: no kink where segments meet)
static float smooth01(float x) {
    x = clampf(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}
static void gradMix(float t, float t0, float t1,
                    float r0, float g0, float b0,
                    float r1, float g1, float b1,
                    float& r, float& g, float& b) {
    float k = smooth01((t - t0) / std::max(t1 - t0, 1e-5f));
    r = lerpf(r, r1, k); g = lerpf(g, g1, k); b = lerpf(b, b1, k);
    (void)r0; (void)g0; (void)b0;
}
static void bluePurple(float t, float& r, float& g, float& b) {
    t = clampf(t, 0.0f, 1.0f);
    r = 0.00f; g = 0.05f; b = 1.00f; // v17 saturation-100 stops
    gradMix(t, 0.00f, 0.30f, r, g, b, 0.00f, 0.50f, 1.00f, r, g, b);
    gradMix(t, 0.30f, 0.55f, r, g, b, 0.35f, 0.00f, 1.00f, r, g, b);
    gradMix(t, 0.55f, 0.80f, r, g, b, 0.90f, 0.00f, 1.00f, r, g, b);
    gradMix(t, 0.80f, 1.00f, r, g, b, 1.00f, 0.00f, 0.65f, r, g, b);
}
// WAVE RIBBON reference color: x-symmetric cyan -> violet plateau
// -> cyan (measured hue 196deg at left edge, 272-276deg across the
// center, 206deg at right edge). Fixed stops; audio never rotates
// the hue. lower=true shifts toward purple (measured +15-40deg
// below the centerline).
static void ribbonColor(float x01, bool lower,
                        float& r, float& g, float& b) {
    float x = clampf(x01, 0.0f, 1.0f);
    r = 0.10f; g = 0.85f; b = 0.90f;
    gradMix(x, 0.00f, 0.15f, r, g, b, 0.15f, 0.65f, 0.95f, r, g, b);
    gradMix(x, 0.15f, 0.30f, r, g, b, 0.35f, 0.35f, 0.95f, r, g, b);
    gradMix(x, 0.30f, 0.45f, r, g, b, 0.75f, 0.25f, 0.95f, r, g, b);
    gradMix(x, 0.45f, 0.55f, r, g, b, 0.80f, 0.30f, 0.95f, r, g, b);
    gradMix(x, 0.55f, 0.70f, r, g, b, 0.45f, 0.30f, 0.95f, r, g, b);
    gradMix(x, 0.70f, 0.85f, r, g, b, 0.15f, 0.60f, 0.95f, r, g, b);
    gradMix(x, 0.85f, 1.00f, r, g, b, 0.10f, 0.80f, 0.92f, r, g, b);
    if (lower) {
        r = lerpf(r, 0.55f, 0.28f);
        g = lerpf(g, 0.22f, 0.28f);
        b = lerpf(b, 0.95f, 0.28f);
    }
}
// green -> lime -> yellow -> orange -> red, smooth (C++ mirror of the
// shader trafficGradient; used for peak caps and reflections)
static void trafficGradient(float f, float& r, float& g, float& b) {
    // v19 mirror of shader: saturation-100 pure hues, green low,
    // narrow yellow raised to 0.45, widened stop intervals and
    // quintic interpolation so the gradient is not abrupt.
    r = 0.00f; g = 1.00f; b = 0.00f;
    auto mixQ = [&](float t0, float t1, float r1, float g1, float b1) {
        float k = clampf((f - t0) / std::max(t1 - t0, 1e-5f), 0.0f, 1.0f);
        k = k * k * k * (k * (k * 6.0f - 15.0f) + 10.0f);
        r = lerpf(r, r1, k); g = lerpf(g, g1, k); b = lerpf(b, b1, k);
    };
    mixQ(0.16f, 0.31f, 0.45f, 1.00f, 0.00f);
    mixQ(0.31f, 0.45f, 1.00f, 0.95f, 0.00f);
    mixQ(0.45f, 0.56f, 1.00f, 0.42f, 0.00f);
    mixQ(0.56f, 0.68f, 1.00f, 0.02f, 0.00f);
    mixQ(0.68f, 1.15f, 1.00f, 0.00f, 0.00f);
}
static float hash01(int i) {
    float x = sinf(i * 127.1f) * 43758.5453f;
    return x - floorf(x);
}

// Image modes geometry. All driven by the smoothed 128-band spectrum,
// loudness and kick pulse; silence/blackout are handled by the caller
// (master gain), so these never glow in true silence.
static void buildFxGeometry(float aspect, float gain) {
    Analysis& a = g_an;
    float t = (float)g_nowSec;
    float loud = a.loud, kick = a.kickPulse;
    if (g_viewMode == VM_RIBBON) {
        // ---- WAVE RIBBON v15: twisted single ribbon, rebuilt from
        // pixel analysis of the reference image
        // (research_parts/ribbon_image_analysis.md). Two antiphase
        // edge strands pinch into 4 lens-shaped eyes (pinches at
        // x=0.285/0.565/0.785, chirped wavelength, amplitude tapering
        // left-large to right-small), a bright core band runs almost
        // horizontally through the middle, smoke ghosts drift above
        // and below. Color is x-symmetric cyan->violet->cyan, fixed.
        // Audio rides on flow speed, amplitude and core intensity.
        const int SEG = 340;
        // phase accumulator: flow speed follows loudness without jumps
        static double phaseAcc = 0.0, lastT = -1.0;
        double dtR = lastT < 0 ? 0.016 : std::min(0.1, (double)t - lastT);
        lastT = t;
        phaseAcc += dtR * (1.15 + 2.70 * loud + 0.90 * kick); // v15 exaggerated flow
        float flow = (float)phaseAcc;
        float ampBase = (0.80f + 0.45f * loud) * gain;
        // strand half-widths (NDC): rim core quad, ghost, core band
        struct Pt { float x, x01, yTop, yBot, yCore, band; };
        static Pt pts[SEG + 1];
        for (int i = 0; i <= SEG; i++) {
            float x01 = -0.06f + 1.12f * i / SEG;
            float band = bandAt01(clampf(x01, 0.0f, 1.0f));
            float phase = 6.28318f * (1.41f * x01 + 0.64f * x01 * x01
                                      + 0.046f) - flow;
            // asymmetric eyes: amplitude/center wander so it reads
            // as smoke, not a plotted sine (reference is irregular)
            float asym = 1.0f + 0.34f * sinf(x01 * 5.1f + 1.3f - flow * 0.5f)
                       + 0.20f * sinf(x01 * 11.7f - flow * 0.9f);
            float A = (0.27f - 0.13f * clampf(x01, 0.0f, 1.0f)) * asym
                    * (0.72f + 0.85f * band + 0.45f * kick);
            float yc = 0.02f - 0.14f * x01
                     + (band - 0.32f) * 0.24f
                     + 0.075f * sinf(x01 * 4.3f - flow * 0.55f + 0.7f)
                     + sinf(t * 0.31f) * 0.015f;
            float sn = sinf(phase);
            pts[i].x = x01 * 2.0f - 1.0f;
            pts[i].x01 = clampf(x01, 0.0f, 1.0f);
            pts[i].yTop = yc + A * sn;
            pts[i].yBot = yc - A * sn;
            pts[i].yCore = yc + 0.065f * sinf(6.28318f * 1.4f * x01
                                             + 1.0f - flow * 0.7f);
            pts[i].band = band;
        }
        auto strandQuad = [&](int i, float y0a, float y0b,
                              float y1a, float y1b, float halfW,
                              float kind, bool lower, float alpha) {
            // quad strip segment around a centerline (y0a->y1a at the
            // two x ends), uv.y -1..1 across, uv.x = kind + x01
            float r0, g0, b0, r1, g1, b1;
            ribbonColor(pts[i].x01, lower, r0, g0, b0);
            ribbonColor(pts[i + 1].x01, lower, r1, g1, b1);
            pushQuadUV4(g_bRibbon.v,
                       pts[i].x, y0a - halfW, pts[i + 1].x, y1a - halfW,
                       pts[i].x, y0b + halfW, pts[i + 1].x, y1b + halfW,
                       kind + pts[i].x01, -1.0f,
                       kind + pts[i + 1].x01, 1.0f,
                       r0, g0, b0, alpha, r1, g1, b1);
        };
        // 1) ghosts: whole ribbon offset up (dim) and down (smoke
        //    skirt, stronger at left), halo-only strands + faint fill
        for (int gh = 0; gh < 2; gh++) {
            float dy = gh == 0 ? 0.24f : -0.30f;
            float gAlpha = (gh == 0 ? 0.09f : 0.13f) * ampBase;
            for (int i = 0; i < SEG; i++) {
                float leftBoost = gh == 1
                    ? (1.25f - 0.70f * pts[i].x01) : 1.0f;
                float a = gAlpha * leftBoost
                        * (0.7f + 0.5f * pts[i].band);
                // faint ghost fill between the strands
                float r0, g0, b0, r1, g1, b1;
                ribbonColor(pts[i].x01, gh == 1, r0, g0, b0);
                ribbonColor(pts[i + 1].x01, gh == 1, r1, g1, b1);
                float lo0 = std::min(pts[i].yTop, pts[i].yBot) + dy;
                float hi0 = std::max(pts[i].yTop, pts[i].yBot) + dy;
                float lo1 = std::min(pts[i + 1].yTop, pts[i + 1].yBot) + dy;
                float hi1 = std::max(pts[i + 1].yTop, pts[i + 1].yBot) + dy;
                pushQuadUV4(g_bRibbon.v, pts[i].x, lo0, pts[i + 1].x, lo1,
                           pts[i].x, hi0, pts[i + 1].x, hi1,
                           pts[i].x01, -1.0f, pts[i + 1].x01, 1.0f,
                           r0, g0, b0, a * 0.55f, r1, g1, b1);
                strandQuad(i, pts[i].yTop + dy, pts[i].yTop + dy,
                           pts[i + 1].yTop + dy, pts[i + 1].yTop + dy,
                           0.055f, 4.0f, gh == 1, a);
                strandQuad(i, pts[i].yBot + dy, pts[i].yBot + dy,
                           pts[i + 1].yBot + dy, pts[i + 1].yBot + dy,
                           0.055f, 4.0f, true, a * 0.8f);
            }
        }
        // 2) surface fill between the edge strands (rim-bright U)
        for (int i = 0; i < SEG; i++) {
            float r0, g0, b0, r1, g1, b1;
            ribbonColor(pts[i].x01, false, r0, g0, b0);
            ribbonColor(pts[i + 1].x01, false, r1, g1, b1);
            float a = 0.40f * ampBase * (0.75f + 0.45f * pts[i].band)
                    * (0.78f + 0.30f * sinf(pts[i].x01 * 6.1f - flow * 0.5f + 1.0f));
            pushQuadUV4(g_bRibbon.v,
                       pts[i].x, pts[i].yBot, pts[i + 1].x, pts[i + 1].yBot,
                       pts[i].x, pts[i].yTop, pts[i + 1].x, pts[i + 1].yTop,
                       pts[i].x01, -1.0f, pts[i + 1].x01, 1.0f,
                       r0, g0, b0, a, r1, g1, b1);
        }
        // 3) lower edge strand (dimmer, purple-shifted), then upper
        for (int i = 0; i < SEG; i++) {
            float a = 0.55f * ampBase * (0.75f + 0.5f * pts[i].band)
                    * (0.72f + 0.38f * sinf(pts[i].x01 * 9.0f - flow * 0.8f + 2.0f));
            strandQuad(i, pts[i].yBot, pts[i].yBot,
                       pts[i + 1].yBot, pts[i + 1].yBot,
                       0.055f, 2.0f, true, a);
        }
        for (int i = 0; i < SEG; i++) {
            float a = 0.72f * ampBase * (0.75f + 0.5f * pts[i].band)
                    * (0.70f + 0.42f * sinf(pts[i].x01 * 7.3f - flow * 0.8f));
            strandQuad(i, pts[i].yTop, pts[i].yTop,
                       pts[i + 1].yTop, pts[i + 1].yTop,
                       0.055f, 2.0f, false, a);
        }
        // 4) core band: brightest, kick-reactive
        for (int i = 0; i < SEG; i++) {
            float a = (0.62f + 0.45f * kick + 0.30f * loud)
                    * ampBase * (0.8f + 0.4f * pts[i].band);
            strandQuad(i, pts[i].yCore, pts[i].yCore,
                       pts[i + 1].yCore, pts[i + 1].yCore,
                       0.038f, 6.0f, false, a);
        }
    } else if (g_viewMode == VM_TERRAIN) {
        // ---- TERRAIN: blue-purple wireframe mountains from spectrum
        // history; newest spectrum is the nearest ridge ----
        static float gx[TERRAIN_ROWS][TERRAIN_COLS];
        static float gy[TERRAIN_ROWS][TERRAIN_COLS];
        static float gv[TERRAIN_ROWS][TERRAIN_COLS];
        for (int rI = 0; rI < TERRAIN_ROWS; rI++) {
            float d = (float)rI / (TERRAIN_ROWS - 1); // 0 far .. 1 near
            float yBase = 0.40f - powf(d, 1.55f) * 1.58f
                        + sinf(t * 0.8f + d * 2.2f) * 0.035f * d;
            float xScale = 0.52f + 1.30f * d;
            float hScale = 0.05f + 0.95f * powf(d, 1.7f);
            int histIdx = ((g_terrainHead - (TERRAIN_ROWS - 1 - rI))
                           % TERRAIN_ROWS + TERRAIN_ROWS) % TERRAIN_ROWS;
            for (int c = 0; c < TERRAIN_COLS; c++) {
                float x01 = (float)c / (TERRAIN_COLS - 1);
                float spec = g_terrainHist[histIdx][c];
                float ridge = powf(fabsf(sinf(c * 0.115f + 1.3f
                                              + rI * 0.16f)), 1.6f) * 0.30f
                            + powf(fabsf(sinf(c * 0.031f - rI * 0.05f)), 2.0f)
                              * 0.22f;
                float v = clampf(spec * 0.85f + ridge, 0.0f, 1.25f);
                gx[rI][c] = (x01 * 2.0f - 1.0f) * xScale;
                gy[rI][c] = yBase + v * hScale * (0.62f + 0.85f * loud)
                          + kick * 0.075f * d
                          + sinf(t * 2.1f + c * 0.22f + rI * 0.35f)
                            * 0.018f * d * (0.4f + loud);
                gv[rI][c] = v;
            }
        }
        for (int rI = 0; rI < TERRAIN_ROWS; rI++) {
            float d = (float)rI / (TERRAIN_ROWS - 1);
            for (int c = 0; c < TERRAIN_COLS - 1; c++) {
                float v = 0.5f * (gv[rI][c] + gv[rI][c + 1]);
                float r, g, b; bluePurple(0.15f + v * 0.75f, r, g, b);
                float alpha = (0.16f + 0.75f * d) * (0.35f + 0.85f * v)
                            * gain * 0.85f;
                pushLine(g_bFx.v, gx[rI][c], gy[rI][c],
                         gx[rI][c + 1], gy[rI][c + 1],
                         0.0008f + 0.0012f * d, aspect, r, g, b, alpha * 0.85f);
            }
        }
        for (int c = 0; c < TERRAIN_COLS; c++) {
            for (int rI = 0; rI < TERRAIN_ROWS - 1; rI++) {
                float d = (float)rI / (TERRAIN_ROWS - 1);
                float v = 0.5f * (gv[rI][c] + gv[rI + 1][c]);
                float r, g, b; bluePurple(0.10f + v * 0.70f, r, g, b);
                float alpha = (0.10f + 0.55f * d) * (0.30f + 0.80f * v)
                            * gain * 0.70f;
                pushLine(g_bFx.v, gx[rI][c], gy[rI][c],
                         gx[rI + 1][c], gy[rI + 1][c],
                         0.0007f + 0.0010f * d, aspect, r, g, b, alpha * 0.85f);
            }
        }
        // starfield above the horizon
        for (int i = 0; i < 130; i++) {
            float sx = (hash01(i * 3 + 1) * 2.0f - 1.0f) * 1.05f;
            float sy = 0.46f + hash01(i * 3 + 2) * 0.52f;
            float tw = 0.35f + 0.65f * fabsf(sinf(t * (0.6f + hash01(i))
                                                   + i * 1.7f));
            pushDot(g_bDots.v, sx, sy, 0.0028f + 0.003f * hash01(i * 7),
                    aspect, 0.75f, 0.85f, 1.0f,
                    tw * (0.25f + 0.55f * loud) * gain * 0.7f);
        }
    } else if (g_viewMode == VM_WIRE) {
        // ---- WIREFRAME WAVE: stacked blue-white wave lines ----
        const int LINES = 42, SEG = 280;
        for (int k = 0; k < LINES; k++) {
            float kf = (float)k / (LINES - 1);       // 0 bottom .. 1 top
            float yOff = (kf - 0.5f) * 1.18f * (1.0f + 0.16f * sinf(t * 1.3f) + 0.22f * kick);
            float centerW = expf(-fabsf(yOff) * 1.6f);
            float prevX = 0, prevY = 0;
            for (int i = 0; i <= SEG; i++) {
                float x01 = (float)i / SEG;
                float x = (x01 * 2.0f - 1.0f) * 1.06f;
                float band = bandAt01(x01);
                float env = sinf(x01 * (float)PI);   // taper at edges
                float y = yOff * 0.88f
                    + (sinf(x01 * 8.4f + t * 2.9f + k * 0.38f) * 0.19f
                       + sinf(x01 * 19.0f - t * 4.4f + k * 0.83f) * 0.075f)
                      * (0.35f + 1.25f * band + 0.55f * loud) * env
                    + (band - 0.30f) * 0.58f * centerW * env
                    + kick * 0.10f * centerW * env
                      * sinf(x01 * 12.0f - t * 4.0f);
                if (i > 0) {
                    float crest = clampf(band * 1.15f, 0.0f, 1.0f);
                    float r = lerpf(0.10f, 0.88f, crest * centerW + 0.15f);
                    float g = lerpf(0.38f, 0.95f, crest * centerW + 0.20f);
                    float b = 1.0f;
                    float alpha = (0.20f + 0.55f * centerW
                                   + 0.45f * band) * gain * 0.80f;
                    pushLine(g_bFx.v, prevX, prevY, x, y,
                             0.0015f + 0.0012f * centerW, aspect,
                             r, g, b, alpha);
                }
                prevX = x; prevY = y;
            }
        }
    } else if (g_viewMode == VM_ORB) {
        // ---- ORB v20: quantitative re-measurement pass on top of
        // v19. Reference crops (22 hires, 8 darkest measured in
        // detail, research_parts/ncs_orb_v20_measure.md) vs the
        // v19 preview showed: (a) ring was a solid annulus with a
        // hard outer edge -- radial mean 0.85/0.20/0.02 across
        // 0.9-1.0/1.0-1.1/1.1-1.2R vs measured 0.72/0.52/0.14, so
        // PSOrbRing is now a soft tube with a glow shoulder;
        // (b) interior was bimodal (p50 0.07, p90 0.66) vs
        // measured (p50 0.15, p90 0.35): one saturated compression
        // band on black. The membrane is now a Perlin/fBm
        // displacement field (Trapcode Fractal Field analogue):
        // a rotated 54x54 lattice (measured dot period ~0.05R,
        // ~40 across; v19 grid spacing was 0.029R halftone)
        // warped by the field gradient + spherical-shell radial
        // warp, brightness from broad facing/slope terms, plus a
        // fainter counter-flowing back layer for shell depth;
        // (c) backdrop was the blue-purple image-mode gradient,
        // now near-black with frozen-color glow spill; (d) the
        // diagonal term brightened NE/SW, but Shadowlet darkens
        // those corners -- sign flipped. Motion-blur ghosts
        // (2015+ reference has motion blur): a lagged membrane
        // layer and a trailing ring at low alpha. Measured core
        // kept: center (0.706W, 0.500H), diameter 59%H at silence
        // expanding with full-band RMS (attack 25ms / release
        // 55ms), perfect-circle core radius, one frozen color,
        // ring brightness constant vs loudness (thickness thins
        // ~10% at loud, FWHM 5.6->5.0%H), ~3s fade-in. ----
        static float orbEnv = 0.0f; static double orbLastT = -1.0;
        static double orbStartT = 0.0;
        static float flowX = 0.0f, flowY = 0.0f;
        double dtO = orbLastT < 0 ? 0.016
                     : std::min(0.1, (double)t - orbLastT);
        if (orbLastT < 0 || (double)t - orbLastT > 0.5) {
            orbStartT = t;
            paletteRGB(a.palette, 0,
                       g_orbCol[0], g_orbCol[1], g_orbCol[2]);
        }
        orbLastT = t;
        float pr = g_orbCol[0], pg = g_orbCol[1], pb = g_orbCol[2];
        // fast RMS follower (attack 25ms / release 55ms, measured);
        // kick contribution cut (v19 0.35): radius tracks full-band
        // RMS (corr 0.963), it does not pulse per kick.
        float target = clampf(0.10f + 0.95f * loud + 0.12f * kick,
                              0.0f, 1.25f);
        float tau = target > orbEnv ? 0.025f : 0.055f;
        orbEnv += (target - orbEnv) * (1.0f - expf(-(float)dtO / tau));
        float env = clampf(orbEnv, 0.0f, 1.2f);
        float fadeIn = smooth01(clampf(((float)t - (float)orbStartT)
                                       / 3.0f, 0.0f, 1.0f));
        float R = std::min(0.84f,
                    0.59f * (1.0f + 0.30f * env + 0.015f * kick));
        float cx0 = 0.412f; // center x = 70.6% of width (measured)
        float cy0 = 0.0f;   // center fixed at 50%H, no bob
        float g2 = gain * fadeIn;
        // fBm flow: offset drifts in a slowly rotating direction,
        // faster when loud (membrane sweep period ~2-4s measured)
        float flowAng = 0.6f + 0.11f * t;
        float flowSpd = 0.30f * (0.65f + 0.70f * env);
        flowX += (float)dtO * flowSpd * cosf(flowAng);
        flowY += (float)dtO * flowSpd * sinf(flowAng);
        auto orbHash = [](int ix, int iy) {
            float x = sinf(ix * 127.1f + iy * 311.7f) * 43758.5453f;
            return x - floorf(x);
        };
        auto orbNoise = [&](float x, float y) {
            int ix = (int)floorf(x), iy = (int)floorf(y);
            float fx = x - ix, fy = y - iy;
            float ux = fx * fx * (3.0f - 2.0f * fx);
            float uy = fy * fy * (3.0f - 2.0f * fy);
            float a0 = orbHash(ix, iy),     b0 = orbHash(ix + 1, iy);
            float c0 = orbHash(ix, iy + 1), d0 = orbHash(ix + 1, iy + 1);
            return a0 + (b0 - a0) * ux + (c0 - a0) * uy
                 + (a0 - b0 - c0 + d0) * ux * uy;
        };
        auto orbFbm = [&](float x, float y) {
            return 0.62f * orbNoise(x, y)
                 + 0.30f * orbNoise(x * 2.13f + 5.2f, y * 2.13f + 1.3f)
                 + 0.08f * orbNoise(x * 4.41f + 9.1f, y * 4.41f + 7.7f);
        };
        // field at disc coords: height z + gradient (for warp)
        auto orbField = [&](float nx, float ny, float sign,
                            float lag, float& z, float& gx, float& gy) {
            const float SC = 1.05f, EPS = 0.055f;
            float ox = sign * (flowX - lag * cosf(flowAng));
            float oy = sign * (flowY - lag * sinf(flowAng));
            auto F = [&](float x, float y) {
                return orbFbm(x * SC + ox, y * SC + oy);
            };
            z = F(nx, ny);
            gx = (F(nx + EPS, ny) - F(nx - EPS, ny)) / (2.0f * EPS);
            gy = (F(nx, ny + EPS) - F(nx, ny - EPS)) / (2.0f * EPS);
        };
        // interior dot membrane: front layer, counter-flowing back
        // shell, and a lagged ghost layer (motion-blur residual).
        struct OrbLayer { float sign, alphaMul, sizeMul, offset, lag; };
        const OrbLayer layers[3] = {
            {-1.0f, 0.38f, 0.85f, 0.5f, 0.0f},   // back shell
            { 1.0f, 0.32f, 1.15f, 0.0f, 0.040f}, // motion-blur ghost
            { 1.0f, 1.00f, 1.00f, 0.0f, 0.0f},   // front membrane
        };
        const int GRID = 54;
        const float rotC = cosf(0.32f), rotS = sinf(0.32f);
        float warpAmp = 0.070f + 0.045f * env;
        for (const OrbLayer& lay : layers) {
            for (int gy = 0; gy < GRID; gy++) {
                for (int gx = 0; gx < GRID; gx++) {
                    float ux = (gx + 0.5f + lay.offset) / GRID * 2.0f - 1.0f;
                    float uy = (gy + 0.5f + lay.offset) / GRID * 2.0f - 1.0f;
                    float nx = ux * rotC - uy * rotS;
                    float ny = ux * rotS + uy * rotC;
                    float rr2 = nx * nx + ny * ny;
                    if (rr2 > 0.96f) continue;
                    float z, fgx, fgy;
                    orbField(nx, ny, lay.sign, lay.lag, z, fgx, fgy);
                    float px2 = nx + lay.sign * warpAmp * fgx;
                    float py2 = ny + lay.sign * warpAmp * fgy;
                    // spherical-shell warp: rows denser near rim
                    float warp = 1.14f - 0.14f * rr2;
                    px2 *= warp; py2 *= warp;
                    float rad = sqrtf(px2 * px2 + py2 * py2);
                    if (rad > 0.985f) {
                        px2 *= 0.985f / rad; py2 *= 0.985f / rad;
                    }
                    float facing = clampf(0.5f + (z - 0.5f) * 1.7f,
                                          0.0f, 1.0f);
                    float slope = std::min(1.0f,
                        sqrtf(fgx * fgx + fgy * fgy) * 1.1f);
                    float rimf = 0.38f + 0.62f * rr2;
                    float alpha = (0.022f
                        + 0.105f * facing * facing * facing
                              * (0.45f + 0.65f * env)
                        + 0.060f * slope * slope)
                        * rimf * lay.alphaMul * g2;
                    float wr = lerpf(pr, 1.0f, 0.10f);
                    float wg = lerpf(pg, 1.0f, 0.10f);
                    float wb = lerpf(pb, 1.0f, 0.10f);
                    pushDot(g_bDots.v, cx0 + px2 * R / aspect,
                            cy0 + py2 * R,
                            (0.00275f + 0.00325f * facing)
                                * lay.sizeMul,
                            aspect, wr, wg, wb, alpha);
                }
            }
        }
        // ring: annulus strip, core radius R at every angle
        // (perfect circle), inner radius scalloped by the same
        // fBm field the membrane rides, so folds connect to lobes.
        // uv.y = signed distance from core in R units (PSOrbRing).
        for (int pass = 0; pass < 2; pass++) {
            // pass 0 = trailing ghost (motion blur), 1 = main ring
            float rScale = pass == 0 ? 0.992f : 1.0f;
            float aScale = pass == 0 ? 0.20f : 1.0f;
            const int SEG = 640;
            float prevIn[2], prevCore[2], prevHalo[2];
            float prevA = 0, prevThick = 0;
            for (int i = 0; i <= SEG; i++) {
                float ang = (float)(i % SEG) / SEG * 2.0f * (float)PI;
                float ca = cosf(ang), sa = sinf(ang);
                float z, fgx, fgy;
                orbField(ca * 0.97f, sa * 0.97f, 1.0f, 0.0f,
                         z, fgx, fgy);
                float fold = clampf((z - 0.30f) / 0.50f, 0.0f, 1.0f);
                float o4 = 0.5f + 0.5f * sinf(
                    4.0f * ang - t * 0.85f
                    + 1.2f * sinf(2.0f * ang + t * 0.4f));
                float lobe = clampf(0.85f * fold * fold
                                    + 0.50f * o4 * o4 * o4,
                                    0.0f, 1.0f);
                // inner clip depth in R units: thin arc 0.035R,
                // deep fold to ~0.62R; thins ~10% when loud
                float thick = (0.035f + 0.58f * powf(lobe, 1.9f))
                            * (1.02f - 0.12f * clampf(env, 0.0f, 1.0f));
                float rCore = R * rScale;
                float rIn = rCore * (1.0f - thick);
                float rHalo = rCore * 1.34f;
                float inP[2]  = {cx0 + ca * rIn / aspect,
                                 cy0 + sa * rIn};
                float coreP[2]= {cx0 + ca * rCore / aspect,
                                 cy0 + sa * rCore};
                float haloP[2]= {cx0 + ca * rHalo / aspect,
                                 cy0 + sa * rHalo};
                // Shadowlet: NE/SW corners darker (sin2ang = 1)
                float sh = 0.5f + 0.5f * sinf(2.0f * ang);
                float shadow = 1.0f - 0.20f * sh * sh;
                float alpha = (0.70f + 0.60f * lobe) * shadow
                            * aScale * g2;
                if (i > 0) {
                    auto strip = [&](float a0[2], float a1[2],
                                     float b0[2], float b1[2],
                                     float ua, float va,
                                     float ub, float vb) {
                        GVertex q[6] = {
                            {a0[0], a0[1], ua, va, pr, pg, pb, prevA},
                            {b0[0], b0[1], ub, vb, pr, pg, pb, prevA},
                            {a1[0], a1[1], ua, va, pr, pg, pb, alpha},
                            {b0[0], b0[1], ub, vb, pr, pg, pb, prevA},
                            {b1[0], b1[1], ub, vb, pr, pg, pb, alpha},
                            {a1[0], a1[1], ua, va, pr, pg, pb, alpha},
                        };
                        for (auto& vv : q) g_bOrb.v.push_back(vv);
                    };
                    // va uses previous angle's thickness for the
                    // prev vertices; the strip lambda shares va for
                    // both, so use the average (error < 0.001R at
                    // SEG=640, invisible under the profile fade).
                    strip(prevIn, inP, prevCore, coreP,
                          0.0f, -0.5f * (prevThick + thick),
                          1.0f, 0.0f);
                    strip(prevCore, coreP, prevHalo, haloP,
                          1.0f, 0.0f, 2.0f, 0.34f);
                }
                prevIn[0] = inP[0]; prevIn[1] = inP[1];
                prevCore[0] = coreP[0]; prevCore[1] = coreP[1];
                prevHalo[0] = haloP[0]; prevHalo[1] = haloP[1];
                prevA = alpha; prevThick = thick;
            }
        }
        // glow spill outside + faint inner light, frozen color,
        // fade-in synced (backdrop glow is palette-independent now
        // via g_orbCol in the CB, these add the soft near field)
        pushDot(g_bDots.v, cx0, cy0, R * 1.45f, aspect,
                pr, pg, pb, 0.016f * g2);
        pushDot(g_bDots.v, cx0, cy0, R * 0.95f, aspect,
                pr, pg, pb, (0.010f + 0.018f * env) * g2);
    }
}

static void buildGeometry(float aspect) {
    Analysis& a = g_an;
    g_bSheets.v.clear(); g_bBeams.v.clear(); g_bGlows.v.clear(); g_bBars.v.clear();
    g_bFx.v.clear(); g_bRibbon.v.clear(); g_bDots.v.clear(); g_bOrb.v.clear();
    if (a.blackout || g_master < 0.003f) return;
    float gain = renderGain();

    if (modeIsImage(g_viewMode)) buildFxGeometry(aspect, gain);
    if (modeIsLaser(g_viewMode)) {
    // ---- sheets (behind beams) ----
    for (int i = 0; i < NSHEET; i++) {
        Sheet& s = g_sheets[i];
        if (s.inten < 0.004f) continue;
        float r, g, b; paletteRGB(a.palette, s.colorSel, r, g, b);
        const int SEG = 16;
        float px = s.ox, py = s.oy;
        for (int k = 0; k < SEG; k++) {
            float f0 = -1.0f + 2.0f * k / SEG, f1 = -1.0f + 2.0f * (k + 1) / SEG;
            float a0 = s.angle + f0 * s.halfAng, a1 = s.angle + f1 * s.halfAng;
            float ex0 = s.ox + cosf(a0) / aspect * s.len, ey0 = s.oy + sinf(a0) * s.len;
            float ex1 = s.ox + cosf(a1) / aspect * s.len, ey1 = s.oy + sinf(a1) * s.len;
            GVertex tri[3] = {
                {px, py, 0.0f, (f0 + f1) * 0.5f, r, g, b, s.inten * gain},
                {ex0, ey0, 1.0f, f0, r, g, b, s.inten * gain},
                {ex1, ey1, 1.0f, f1, r, g, b, s.inten * gain},
            };
            for (auto& vv : tri) g_bSheets.v.push_back(vv);
        }
    }

    // ---- beams (no emitter glow: clean roots, v10) ----
    for (int i = 0; i < NBEAM; i++) {
        Beam& bm = g_beams[i];
        if (bm.inten < 0.004f) continue;
        float r, g, b; paletteRGB(a.palette, bm.colorSel, r, g, b);
        float dx = cosf(bm.angle) / aspect, dy = sinf(bm.angle);
        float ex = bm.ox + dx * bm.len, ey = bm.oy + dy * bm.len;
        // perpendicular in aspect space, converted back to NDC
        float px = -sinf(bm.angle) / aspect, py = cosf(bm.angle);
        // v21 tip taper: root stays full, far end narrows to a
        // needle (was hw1 = 1.9x widening wedge)
        // v22: geometric patterns draw uniform segments (uv.x 4..5,
        // no tip taper / along falloff) so vertices join cleanly
        bool geoSeg = g_pattern >= 65;
        float hw0 = bm.width * 1.12f;
        float hw1 = geoSeg ? hw0 : bm.width * 0.34f;
        float u0 = geoSeg ? 4.0f : 0.0f, u1 = geoSeg ? 5.0f : 1.0f;
        // uv.x = along, uv.y = lateral -1..1  (custom corners, not pushQuad)
        GVertex q[6] = {
            {bm.ox - px * hw0, bm.oy - py * hw0, u0, -1.0f, r, g, b, bm.inten * gain},
            {bm.ox + px * hw0, bm.oy + py * hw0, u0,  1.0f, r, g, b, bm.inten * gain},
            {ex - px * hw1,    ey - py * hw1,    u1, -1.0f, r, g, b, bm.inten * gain},
            {bm.ox + px * hw0, bm.oy + py * hw0, u0,  1.0f, r, g, b, bm.inten * gain},
            {ex + px * hw1,    ey + py * hw1,    u1,  1.0f, r, g, b, bm.inten * gain},
            {ex - px * hw1,    ey - py * hw1,    u1, -1.0f, r, g, b, bm.inten * gain},
        };
        for (auto& vv : q) g_bBeams.v.push_back(vv);
        // v10: no emitter glow / center glow. The round light dots at
        // the beam roots read as cheap; beams start clean.
    }

    } // laser modes
    // ---- spectrum bars (vertical) ----
    // Beautiful continuous gradients: traffic (green->lime->yellow->
    // orange->red) is evaluated per-pixel in PSBar from the absolute
    // height fraction; other presets use 10 horizontal strips with
    // smooth multi-stop colors. Faint reflection under the baseline.
    if (modeIsBars(g_viewMode)) {
        bool full = g_viewMode == VM_BARS;
        float baseY = full ? -0.80f : -0.985f;
        float maxH = full ? 1.66f : 0.34f;
        // v17: soft-cap bar drive (~0.88) so ACES+bloom cannot wash
        // saturated bar colors out to pastel/white (projector photo
        // feedback: pale, huge pale-yellow, white tip). Low end
        // still tracks master/brightness for silence fade.
        float ampRaw = (full ? 1.35f : 0.72f) * gain;
        float amp = 0.88f * tanhf(ampRaw / 0.88f);
        float x0 = -0.97f, x1 = 0.97f;
        float slot = (x1 - x0) / NBARS;
        float bw = slot * 0.74f;
        float r0, g0, b0, r1, g1, b1, rw, gw, bwht;
        paletteRGB(a.palette, 0, r0, g0, b0);
        paletteRGB(a.palette, 1, r1, g1, b1);
        paletteRGB(a.palette, 2, rw, gw, bwht);
        static const float singleCols[BC_COUNT][3] = {
            {0, 0, 0}, {0, 0, 0},
            {0.00f, 1.00f, 0.05f},  // green (v17 pure)
            {0.00f, 0.95f, 1.00f},  // cyan
            {1.00f, 0.00f, 0.85f},  // magenta
            {0.95f, 0.97f, 1.00f},  // white
            {1.00f, 0.45f, 0.00f},  // orange
            {0.15f, 0.00f, 1.00f},  // blue-purple base
        };
        // preset color at absolute height fraction f (bar i, value v)
        auto presetCol = [&](int i, float f, float v,
                             float& r, float& g, float& b) {
            if (g_barColor == BC_TRAFFIC) {
                trafficGradient(f, r, g, b);
            } else if (g_barColor == BC_PALETTE) {
                float k = smooth01(clampf(f / std::max(v, 0.05f), 0.0f, 1.0f));
                // v17: barely any white mix at the top (saturation)
                r = lerpf(r0, lerpf(r1, rw, 0.12f), k);
                g = lerpf(g0, lerpf(g1, gw, 0.12f), k);
                b = lerpf(b0, lerpf(b1, bwht, 0.12f), k);
            } else if (g_barColor == BC_BLUEPURPLE) {
                bluePurple(0.08f + f * 0.82f + (float)i / NBARS * 0.10f,
                           r, g, b);
            } else {
                const float* c = singleCols[g_barColor];
                float k = smooth01(clampf(f, 0.0f, 1.0f));
                // v17: dark pure color at base -> pure color at top,
                // no white lerp (saturation 100)
                r = lerpf(c[0] * 0.45f, c[0], k);
                g = lerpf(c[1] * 0.45f, c[1], k);
                b = lerpf(c[2] * 0.45f, c[2], k);
            }
        };
        const int STRIPS = 10;
        for (int i = 0; i < NBARS; i++) {
            float v = clampf(g_barVal[i], 0.0f, 1.08f);
            float bx = x0 + slot * i + (slot - bw) * 0.5f;
            float topF = std::max(v, 0.004f);
            for (int sg = 0; sg < STRIPS; sg++) {
                float fA = topF * sg / STRIPS;
                float fB = topF * (sg + 1) / STRIPS;
                float rA, gA, bA, rB, gB, bB;
                presetCol(i, fA, v, rA, gA, bA);
                presetCol(i, fB, v, rB, gB, bB);
                float bright = 0.82f + 0.26f * smooth01(fB); // v17 mild
                pushQuadUV(g_bBars.v, bx, baseY + fA * maxH,
                           bx + bw, baseY + fA * maxH,
                           bx, baseY + fB * maxH,
                           bx + bw, baseY + fB * maxH,
                           0.0f, fA, 1.0f, fB,
                           rA * amp, gA * amp, bA * amp, amp,
                           rB * amp * bright, gB * amp * bright,
                           bB * amp * bright);
            }
            // faint reflection below the baseline (full mode only)
            if (full && v > 0.01f) {
                float rf = std::min(v, 0.16f);
                float rA, gA, bA;
                presetCol(i, 0.02f, v, rA, gA, bA);
                pushQuadUV(g_bBars.v, bx, baseY - rf * maxH,
                           bx + bw, baseY - rf * maxH,
                           bx, baseY, bx + bw, baseY,
                           0.0f, 0.0f, 1.0f, 0.02f,
                           rA * amp * 0.02f, gA * amp * 0.02f,
                           bA * amp * 0.02f, amp,
                           rA * amp * 0.20f, gA * amp * 0.20f,
                           bA * amp * 0.20f);
            }
            // peak-hold cap, color from the gradient at that height
            float pk = clampf(g_barPeak[i], 0.0f, 1.08f);
            if (pk > 0.01f) {
                float py = baseY + pk * maxH;
                float capH = full ? 0.007f : 0.005f;
                float cr, cg, cb;
                presetCol(i, pk, pk, cr, cg, cb);
                cr = lerpf(cr, 1.0f, 0.05f); // v17: keep cap saturated
                cg = lerpf(cg, 1.0f, 0.05f);
                cb = lerpf(cb, 1.0f, 0.05f);
                pushQuadUV(g_bBars.v, bx, py, bx + bw, py,
                           bx, py + capH, bx + bw, py + capH,
                           0.0f, pk, 1.0f, pk + capH / maxH,
                           cr * amp, cg * amp, cb * amp, amp * 0.95f,
                           cr * amp, cg * amp, cb * amp);
            }
        }
        // baseline hairline with soft glow
        {
            float lr, lg, lb;
            presetCol(NBARS / 2, 0.0f, 1.0f, lr, lg, lb);
            pushQuadUV(g_bBars.v, x0, baseY - 0.0035f, x1, baseY - 0.0035f,
                       x0, baseY - 0.0012f, x1, baseY - 0.0012f,
                       0.0f, 0.0f, 1.0f, 0.0f,
                       lr * 0.55f, lg * 0.55f, lb * 0.55f, amp,
                       lr * 0.55f, lg * 0.55f, lb * 0.55f);
        }
    }

    // ---- mode indicator dots (fade out, never dirty the show) ----
    if (g_modeLabelT > 0.0f) {
        float alpha = clampf(g_modeLabelT / 0.8f, 0.0f, 1.0f) * 0.9f;
        float r, g, b; paletteRGB(a.palette, 0, r, g, b);
        for (int i = 0; i < VM_COUNT; i++) {
            float cx = (i - (VM_COUNT - 1) * 0.5f) * 0.042f / aspect;
            float cy = -0.93f;
            float gs = i == g_viewMode ? 0.014f : 0.008f;
            float amp = (i == g_viewMode ? 1.4f : 0.35f) * alpha * gain;
            pushQuad(g_bGlows.v, cx - gs / aspect, cy - gs, cx + gs / aspect, cy - gs,
                     cx - gs / aspect, cy + gs, cx + gs / aspect, cy + gs,
                     r, g, b, amp, r, g, b);
        }
    }
}

static HWND g_hwndFwd = nullptr; // set in WinMain (g_hwnd is defined below)
static void applyOutputs(bool force = false); // defined in window section
#define g_hwnd g_hwndFwd
static void releaseRenderer() {
    releaseTargets();
    safeRelease(g_r.backRTV);
    safeRelease(g_r.vsQuad); safeRelease(g_r.vsGeom);
    safeRelease(g_r.psHaze); safeRelease(g_r.psBeam); safeRelease(g_r.psSheet);
    safeRelease(g_r.psGlow); safeRelease(g_r.psBar);
    safeRelease(g_r.psFlash); safeRelease(g_r.psBackdrop);
    safeRelease(g_r.psRibbon); safeRelease(g_r.psOrb);
    safeRelease(g_r.psBlur); safeRelease(g_r.psBright);
    safeRelease(g_r.psTaa); safeRelease(g_r.psFinal);
    for (auto& o : g_outputs) {
        if (!o.isMain) { safeRelease(o.backRTV); safeRelease(o.swap); }
        else { o.backRTV = nullptr; o.swap = nullptr; }
    }
    safeRelease(g_r.geomLayout);
    safeRelease(g_r.cbParams); safeRelease(g_r.cbPost); safeRelease(g_r.geomVB);
    safeRelease(g_r.blendAdd); safeRelease(g_r.blendNone);
    safeRelease(g_r.sampler); safeRelease(g_r.raster); safeRelease(g_r.depthOff);
    safeRelease(g_r.swap); safeRelease(g_r.ctx); safeRelease(g_r.dev);
    g_r.ok = false;
}
static bool initD3D(HWND hwnd, int w, int h);
static void renderFrame(float time, float dt) {
    if (!g_r.ok) return;
    Analysis& a = g_an;
    float aspect = (float)g_r.width / (float)std::max(1, g_r.height);
    ParamsCB pc = {};
    pc.misc[0] = time;
    pc.misc[1] = a.blackout ? 0.0f : a.intensity * renderGain();
    pc.misc[2] = a.bass; pc.misc[3] = a.pulse;
    paletteRGB(a.palette, 0, pc.col0[0], pc.col0[1], pc.col0[2]);
    if (g_viewMode == VM_ORB) { // backdrop glow = frozen ring color
        pc.col0[0] = g_orbCol[0]; pc.col0[1] = g_orbCol[1];
        pc.col0[2] = g_orbCol[2];
    }
    paletteRGB(a.palette, 1, pc.col1[0], pc.col1[1], pc.col1[2]);
    pc.misc2[0] = aspect; pc.misc2[1] = (float)a.state;
    pc.misc2[2] = a.level; pc.misc2[3] = a.treble;
    pc.misc3[0] = a.loud; pc.misc3[1] = a.kickPulse;
    pc.misc3[2] = a.snarePulse; pc.misc3[3] = g_explode;
    pc.misc4[0] = (float)g_viewMode; pc.misc4[1] = (float)g_barColor;
    pc.misc4[2] = g_flashEnv; pc.misc4[3] = g_flashEnvSlow;
    for (int i = 0; i < NLOGBAND; i++)
        pc.bands[i] = clampf(g_logBand[i] * 2.35f * a.sensitivity, 0.0f, 1.2f);
    // v21 TAA jitter: 8-frame Halton(2,3) subpixel sequence on the
    // geometry only. Pure BARS keeps a stable grid (no jitter, and
    // the resolve below runs at full current weight there).
    static int frameIdx = 0;
    static const float JX[8] = {0.0f, -0.25f, 0.25f, -0.375f,
                                0.125f, -0.125f, 0.375f, -0.4375f};
    static const float JY[8] = {-0.1667f, 0.1667f, -0.3889f, -0.0556f,
                                0.2778f, -0.2778f, 0.0556f, 0.3889f};
    static int lastMode = -1;
    if (g_viewMode != lastMode) { lastMode = g_viewMode; g_r.taaReset = true; }
    bool jitterOn = g_viewMode != VM_BARS && !a.blackout
                 && g_master > 0.003f;
    float jx = jitterOn ? JX[frameIdx & 7] : 0.0f;
    float jy = jitterOn ? JY[frameIdx & 7] : 0.0f;
    frameIdx++;
    pc.jitter[0] = 2.0f * jx / std::max(1, g_r.innerW);
    pc.jitter[1] = -2.0f * jy / std::max(1, g_r.innerH); // NDC y is up
    updateCB(g_r.cbParams, &pc, sizeof(pc));

    buildGeometry(aspect);

    auto* ctx = g_r.ctx;
    ctx->RSSetState(g_r.raster);
    ctx->OMSetDepthStencilState(g_r.depthOff, 0);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->PSSetSamplers(0, 1, &g_r.sampler);
    ctx->PSSetConstantBuffers(0, 1, &g_r.cbParams);
    ctx->PSSetConstantBuffers(1, 1, &g_r.cbPost);

    // 1) scene -> supersampled HDR target (pure black base)
    float clear[4] = {0, 0, 0, 1};
    ctx->OMSetRenderTargets(1, &g_r.sceneRTV, nullptr);
    ctx->ClearRenderTargetView(g_r.sceneRTV, clear);
    setViewport(g_r.innerW, g_r.innerH);
    ctx->OMSetBlendState(g_r.blendAdd, nullptr, 0xFFFFFFFF);
    if (!a.blackout && g_master > 0.003f && g_viewMode != VM_BARS) {
        ctx->IASetInputLayout(nullptr);
        ctx->VSSetShader(g_r.vsQuad, nullptr, 0);
        ctx->PSSetShader(g_viewMode == VM_FLASH ? g_r.psFlash
                         : modeIsImage(g_viewMode) ? g_r.psBackdrop
                                                   : g_r.psHaze,
                         nullptr, 0);
        ctx->Draw(3, 0);
    }

    // 2) geometry batches in one upload
    size_t total = g_bSheets.v.size() + g_bBeams.v.size()
                 + g_bGlows.v.size() + g_bBars.v.size()
                 + g_bFx.v.size() + g_bRibbon.v.size() + g_bDots.v.size()
                 + g_bOrb.v.size();
    if (total > 0 && total <= MAX_VERTS) {
        D3D11_MAPPED_SUBRESOURCE m;
        if (SUCCEEDED(ctx->Map(g_r.geomVB, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
            GVertex* dst = (GVertex*)m.pData;
            size_t off = 0;
            auto copyBatch = [&](Batch& bt) {
                memcpy(dst + off, bt.v.data(), bt.v.size() * sizeof(GVertex));
                off += bt.v.size();
            };
            copyBatch(g_bRibbon); copyBatch(g_bSheets); copyBatch(g_bBeams);
            copyBatch(g_bFx); copyBatch(g_bDots); copyBatch(g_bOrb);
            copyBatch(g_bGlows); copyBatch(g_bBars);
            ctx->Unmap(g_r.geomVB, 0);
            UINT stride = sizeof(GVertex), offset = 0;
            ctx->IASetInputLayout(g_r.geomLayout);
            ctx->IASetVertexBuffers(0, 1, &g_r.geomVB, &stride, &offset);
            ctx->VSSetShader(g_r.vsGeom, nullptr, 0);
            size_t start = 0;
            auto drawBatch = [&](Batch& bt, ID3D11PixelShader* ps) {
                if (!bt.v.empty()) {
                    ctx->PSSetShader(ps, nullptr, 0);
                    ctx->Draw((UINT)bt.v.size(), (UINT)start);
                }
                start += bt.v.size();
            };
            drawBatch(g_bRibbon, g_r.psRibbon);
            drawBatch(g_bSheets, g_r.psSheet);
            drawBatch(g_bBeams, g_r.psBeam);
            drawBatch(g_bFx, g_r.psBeam);
            drawBatch(g_bDots, g_r.psGlow);
            drawBatch(g_bOrb, g_r.psOrb);
            drawBatch(g_bGlows, g_r.psGlow);
            drawBatch(g_bBars, g_r.psBar);
        }
    }

    // 3) v21 TAA resolve: jittered scene + history -> resolved HDR.
    // Current weight is low when steady (integrate subpixel
    // phases), high on hits so kicks/drops never smear.
    ctx->IASetInputLayout(nullptr);
    ctx->VSSetShader(g_r.vsQuad, nullptr, 0);
    ctx->OMSetBlendState(g_r.blendNone, nullptr, 0xFFFFFFFF);
    PostCB post = {};
    int taaCur = 1 - g_r.taaHist;
    {
        float alpha = 0.42f;
        if (modeIsImage(g_viewMode) || g_viewMode == VM_FLASH)
            alpha = 0.50f;
        if (g_viewMode == VM_LASER_BARS) alpha = 0.65f;
        if (a.kickPulse > 0.55f || g_explode > 0.25f || a.evDrop)
            alpha = 0.85f;
        if (!jitterOn || g_r.taaReset) alpha = 1.0f;
        post.blur[2] = 1.0f / std::max(1, g_r.innerW);
        post.blur[3] = 1.0f / std::max(1, g_r.innerH);
        post.comp[3] = alpha;
        post.extra[2] = jx / std::max(1, g_r.innerW);
        post.extra[3] = jy / std::max(1, g_r.innerH);
        updateCB(g_r.cbPost, &post, sizeof(post));
        ID3D11ShaderResourceView* nullSrvs2[2] = {nullptr, nullptr};
        ctx->PSSetShaderResources(0, 2, nullSrvs2);
        ctx->OMSetRenderTargets(1, &g_r.taaRTV[taaCur], nullptr);
        setViewport(g_r.innerW, g_r.innerH);
        ctx->PSSetShader(g_r.psTaa, nullptr, 0);
        ID3D11ShaderResourceView* taaSrvs[2] = {g_r.sceneSRV,
                                                g_r.taaSRV[g_r.taaHist]};
        ctx->PSSetShaderResources(0, 2, taaSrvs);
        ctx->Draw(3, 0);
        ctx->PSSetShaderResources(0, 2, nullSrvs2);
        g_r.taaHist = taaCur;
        g_r.taaReset = false;
    }

    // 4) bloom pyramid: soft-knee bright-pass first, then
    // separable blur down the chain (from the resolved picture)
    ctx->PSSetShader(g_r.psBlur, nullptr, 0);
    auto blurPass = [&](ID3D11ShaderResourceView* src, ID3D11RenderTargetView* dst,
                        int dstW, int dstH, float dx, float dy, float tx, float ty) {
        post.blur[0] = dx; post.blur[1] = dy; post.blur[2] = tx; post.blur[3] = ty;
        updateCB(g_r.cbPost, &post, sizeof(post));
        ID3D11ShaderResourceView* nullSrv = nullptr;
        ctx->PSSetShaderResources(0, 1, &nullSrv);
        ctx->OMSetRenderTargets(1, &dst, nullptr);
        setViewport(dstW, dstH);
        ctx->PSSetShaderResources(0, 1, &src);
        ctx->Draw(3, 0);
    };
    ID3D11ShaderResourceView* src = g_r.taaSRV[taaCur];
    int srcW = g_r.innerW, srcH = g_r.innerH;
    for (int i = 0; i < BLOOM_LEVELS; i++) {
        if (i == 0) {
            // bright-pass + horizontal blur in one pass
            post.extra[0] = 0.85f;  // threshold (HDR)
            post.extra[1] = 0.55f;  // soft knee width
            ctx->PSSetShader(g_r.psBright, nullptr, 0);
        }
        blurPass(src, g_r.bloomRTVA[i], g_r.bloomW[i], g_r.bloomH[i],
                 1, 0, 1.0f / srcW, 1.0f / srcH);
        if (i == 0) ctx->PSSetShader(g_r.psBlur, nullptr, 0);
        blurPass(g_r.bloomSRVA[i], g_r.bloomRTVB[i], g_r.bloomW[i], g_r.bloomH[i],
                 0, 1, 1.0f / g_r.bloomW[i], 1.0f / g_r.bloomH[i]);
        src = g_r.bloomSRVB[i]; srcW = g_r.bloomW[i]; srcH = g_r.bloomH[i];
    }

    // 5) composite: downsample + bloom + tonemap + flash
    post.flash[0] = g_flash.r; post.flash[1] = g_flash.g;
    post.flash[2] = g_flash.b;
    // FLASH mode is already a full-screen brightness show; soften the
    // composite flash there (white rate limit itself is unchanged)
    post.flash[3] = a.blackout ? 0.0f
        : g_flash.value * g_master * (g_viewMode == VM_FLASH ? 0.55f : 1.0f);
    // silence = pitch black; v21 pre-drop blackout beat cuts all modes
    post.comp[0] = std::max(a.blackout ? 1.0f : (1.0f - g_master),
                            1.0f - g_preDropDim);
    float peak = 0.72f + 0.55f * a.kickPulse + 0.45f * g_explode
               + 0.25f * a.snarePulse;
    post.comp[1] = 0.95f * g_brightness * peak; // bloom stabs on hits
    post.comp[2] = time;
    post.comp[3] = 1.18f * g_brightness * (0.90f + 0.28f * a.kickPulse
                                          + 0.20f * g_explode); // exposure
    updateCB(g_r.cbPost, &post, sizeof(post));
    ID3D11ShaderResourceView* nullSrvs[5] = {nullptr, nullptr, nullptr, nullptr, nullptr};
    ctx->PSSetShaderResources(0, 5, nullSrvs);
    ctx->PSSetShader(g_r.psFinal, nullptr, 0);
    ID3D11ShaderResourceView* srvs[5] = {g_r.taaSRV[taaCur], g_r.bloomSRVB[0], g_r.bloomSRVB[1],
                                        g_r.bloomSRVB[2], g_r.bloomSRVB[3]};
    ctx->PSSetShaderResources(0, 5, srvs);
    // composite the same scene to every selected display (mirror).
    // Viewport = that display's size, so resolution differences are
    // absorbed by resampling; aspect differences stretch slightly.
    bool drewMain = false;
    for (auto& o : g_outputs) {
        ID3D11RenderTargetView* rtv = o.isMain ? g_r.backRTV : o.backRTV;
        if (!rtv || !o.hwnd || !IsWindowVisible(o.hwnd)) continue;
        int ow = o.isMain ? g_r.width : o.w;
        int oh = o.isMain ? g_r.height : o.h;
        if (!o.isMain) { ow = o.w; oh = o.h; }
        else {
            RECT cr; GetClientRect(o.hwnd, &cr);
            ow = std::max(1L, cr.right - cr.left);
            oh = std::max(1L, cr.bottom - cr.top);
        }
        ctx->OMSetRenderTargets(1, &rtv, nullptr);
        setViewport(ow, oh);
        ctx->Draw(3, 0);
        if (o.isMain) drewMain = true;
    }
    if (!drewMain && g_r.backRTV) { // fallback: never leave main blank
        ctx->OMSetRenderTargets(1, &g_r.backRTV, nullptr);
        setViewport(g_r.width, g_r.height);
        ctx->Draw(3, 0);
    }
    ctx->PSSetShaderResources(0, 5, nullSrvs);
    // present extras first without vsync wait, main last with vsync:
    // one vblank wait per frame regardless of display count/refresh mix
    for (auto& o : g_outputs) {
        if (o.isMain || !o.swap || !IsWindowVisible(o.hwnd)) continue;
        HRESULT ehr = o.swap->Present(0, 0);
        if (ehr == DXGI_ERROR_DEVICE_REMOVED
            || ehr == DXGI_ERROR_DEVICE_RESET) {
            logf_("extra output device lost (0x%08lx); recreating", ehr);
            releaseRenderer();
            if (initD3D(g_hwnd, g_r.width, g_r.height)) applyOutputs(true);
            return;
        }
    }
    HRESULT hr = g_r.swap->Present(1, 0); // vsync: stable 60/120, no tearing
    if (hr == DXGI_STATUS_OCCLUDED) {
        static double lastOccLog = -100;
        if (time - lastOccLog > 10.0) { lastOccLog = time; logf_("Present occluded (window covered/minimized)"); }
        Sleep(10); // avoid busy-spin when hidden
    }
    else if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
        logf_("D3D11 device lost (0x%08lx); recreating renderer", hr);
        releaseRenderer();
        if (!initD3D(g_hwnd, g_r.width, g_r.height))
            logf_("renderer recreation failed; see log");
        else applyOutputs(true); // recreate extra swapchains too
    } else if (FAILED(hr)) {
        static double lastLog = 0;
        if (time - lastLog > 5.0) { lastLog = time; logf_("Present failed 0x%08lx", hr); }
    }
}

// ---------------------------------------------------------------- window / displays
struct MonitorInfo { RECT rc; bool primary; std::wstring devName; };
static std::vector<MonitorInfo> g_monitors;
static std::vector<bool> g_monSelected; // per-monitor mirror selection
static int g_monitorIdx = 0;            // main output's monitor
static bool g_fullscreen = true;
static HINSTANCE g_hInst = nullptr;
static void updateGuiControls();
static void refreshDisplayCheckboxes();
// g_hwnd is g_hwndFwd (macro above)
static BOOL CALLBACK enumMonProc2(HMONITOR hMon, HDC, LPRECT, LPARAM) {
    MONITORINFOEXW mi = {}; mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(hMon, &mi)) {
        MonitorInfo m; m.rc = mi.rcMonitor;
        m.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
        m.devName = mi.szDevice;
        g_monitors.push_back(m);
    }
    return TRUE;
}
static void refreshMonitors() {
    g_monitors.clear();
    EnumDisplayMonitors(nullptr, nullptr, enumMonProc2, 0);
    if (g_monitors.empty()) {
        MonitorInfo m; m.rc = {0, 0, GetSystemMetrics(SM_CXSCREEN),
                               GetSystemMetrics(SM_CYSCREEN)};
        m.primary = true; m.devName = L"DISPLAY1";
        g_monitors.push_back(m);
    }
    if (g_monSelected.size() != g_monitors.size()) {
        std::vector<bool> next(g_monitors.size(), false);
        for (size_t i = 0; i < std::min(next.size(), g_monSelected.size()); i++)
            next[i] = g_monSelected[i];
        g_monSelected = next;
    }
}
static int pickProjectorMonitor() {
    int best = 0; long bestArea = -1;
    for (int i = 0; i < (int)g_monitors.size(); i++) {
        if (g_monitors[i].primary) continue;
        RECT& r = g_monitors[i].rc;
        long area = (long)(r.right - r.left) * (r.bottom - r.top);
        if (area > bestArea) { bestArea = area; best = i; }
    }
    if (bestArea < 0) {
        for (int i = 0; i < (int)g_monitors.size(); i++)
            if (g_monitors[i].primary) return i;
        return 0;
    }
    return best;
}
static std::vector<int> selectedMonitors() {
    std::vector<int> sel;
    for (int i = 0; i < (int)g_monitors.size(); i++)
        if (i < (int)g_monSelected.size() && g_monSelected[i]) sel.push_back(i);
    if (sel.empty() && !g_monitors.empty()) {
        int pick = pickProjectorMonitor();
        if ((int)g_monSelected.size() != (int)g_monitors.size())
            g_monSelected.assign(g_monitors.size(), false);
        g_monSelected[pick] = true;
        sel.push_back(pick);
    }
    return sel;
}
static bool isShowWindow(HWND hwnd) {
    if (!hwnd) return false;
    for (auto& o : g_outputs) if (o.hwnd == hwnd) return true;
    return hwnd == g_hwnd;
}
// Cursor visibility is per-window via WM_SETCURSOR + SetCursor, never via
// ShowCursor: its display counter is global, so ShowCursor(FALSE) for the
// fullscreen show also hid the cursor over the control GUI and the desktop.
static HCURSOR arrowCursor() {
    static HCURSOR cur = LoadCursor(nullptr, IDC_ARROW);
    return cur;
}
// Re-apply the right cursor for wherever the mouse currently is (used after
// fullscreen/windowed/display switches, when no mouse move may follow).
static void refreshCursor() {
    POINT pt;
    if (!GetCursorPos(&pt)) return;
    HWND under = WindowFromPoint(pt);
    HWND root = under ? GetAncestor(under, GA_ROOT) : nullptr;
    if (isShowWindow(root) && g_fullscreen) SetCursor(nullptr);
    else SetCursor(arrowCursor());
}
static void updateTitle() {
    if (!g_hwnd) return;
    char buf[160];
    snprintf(buf, sizeof(buf), "ProjectClub - %s - palette %d%s",
             viewModeName(g_viewMode), g_an.palette + 1,
             g_an.autoPalette ? " (AUTO)" : "");
    SetWindowTextA(g_hwnd, buf);
    for (auto& o : g_outputs)
        if (!o.isMain && o.hwnd) SetWindowTextA(o.hwnd, buf);
}
// Reconcile output windows with the monitor selection: main window takes
// the first selected display, extra borderless windows cover the rest.
static void ensureOutputs() {
    std::vector<int> sel = selectedMonitors();
    if (sel.empty()) return;
    g_monitorIdx = sel[0];
    if (g_outputs.empty()) {
        Output main; main.hwnd = g_hwnd; main.isMain = true;
        g_outputs.push_back(main);
    }
    g_outputs[0].isMain = true;
    g_outputs[0].hwnd = g_hwnd;
    g_outputs[0].monIdx = sel[0];
    // destroy extras no longer selected
    for (int i = (int)g_outputs.size() - 1; i >= 1; i--) {
        bool wanted = false;
        for (size_t k = 1; k < sel.size(); k++)
            if (sel[k] == g_outputs[i].monIdx) wanted = true;
        if (!wanted) {
            safeRelease(g_outputs[i].backRTV);
            safeRelease(g_outputs[i].swap);
            if (g_outputs[i].hwnd) DestroyWindow(g_outputs[i].hwnd);
            g_outputs.erase(g_outputs.begin() + i);
        }
    }
    // create missing extras
    for (size_t k = 1; k < sel.size(); k++) {
        bool have = false;
        for (auto& o : g_outputs) if (!o.isMain && o.monIdx == sel[k]) have = true;
        if (have) continue;
        RECT& r = g_monitors[sel[k]].rc;
        HWND hwnd = CreateWindowExA(0, "ProjectorLaserWnd", "ProjectClub",
                                    WS_POPUP, r.left, r.top,
                                    r.right - r.left, r.bottom - r.top,
                                    nullptr, nullptr, g_hInst, nullptr);
        if (!hwnd) { logf_("extra output window creation failed (monitor %d)",
                           sel[k]); continue; }
        Output o; o.hwnd = hwnd; o.monIdx = sel[k]; o.isMain = false;
        g_outputs.push_back(o);
        logf_("extra output window created for monitor %d", sel[k]);
    }
}
// Apply selection + fullscreen/windowed state to all outputs and size
// the shared scene to the largest selected display.
static void applyOutputs(bool force) {
    if (!g_hwnd) return;
    ensureOutputs();
    int sceneW = 0, sceneH = 0;
    if (g_fullscreen) {
        for (auto& o : g_outputs) {
            RECT& r = g_monitors[o.monIdx].rc;
            int w = r.right - r.left, h = r.bottom - r.top;
            SetWindowLong(o.hwnd, GWL_STYLE, WS_POPUP | WS_VISIBLE);
            SetWindowPos(o.hwnd, HWND_TOP, r.left, r.top, w, h,
                         SWP_FRAMECHANGED | SWP_SHOWWINDOW | SWP_NOACTIVATE);
            ShowWindow(o.hwnd, o.isMain ? SW_SHOW : SW_SHOWNOACTIVATE);
            if (o.isMain) resizeSwapFor(o, w, h);
            else {
                if (force) { safeRelease(o.backRTV); safeRelease(o.swap); }
                createExtraSwap(o, w, h);
            }
            sceneW = std::max(sceneW, w);
            sceneH = std::max(sceneH, h);
        }
    } else {
        // windowed: main only, extras hidden (selection kept for return)
        RECT& r = g_monitors[g_monitorIdx].rc;
        int w = 1280, h = 720;
        int x = r.left + ((r.right - r.left) - w) / 2;
        int y = r.top + ((r.bottom - r.top) - h) / 2;
        SetWindowLong(g_hwnd, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
        SetWindowPos(g_hwnd, HWND_TOP, x, y, w, h,
                     SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        for (auto& o : g_outputs)
            if (!o.isMain && o.hwnd) ShowWindow(o.hwnd, SW_HIDE);
        RECT cr; GetClientRect(g_hwnd, &cr);
        sceneW = std::max(1L, cr.right - cr.left);
        sceneH = std::max(1L, cr.bottom - cr.top);
        for (auto& o : g_outputs) if (o.isMain) resizeSwapFor(o, sceneW, sceneH);
    }
    if (sceneW > 0 && sceneH > 0) resizeScene(sceneW, sceneH);
    refreshCursor();
    updateTitle();
    updateGuiControls();
    refreshDisplayCheckboxes();
    std::string selStr;
    for (int idx : selectedMonitors()) {
        char b[32]; snprintf(b, sizeof(b), "%s%d", selStr.empty() ? "" : ",",
                             idx + 1);
        selStr += b;
    }
    logf_("outputs: monitors [%s] %s, scene %dx%d", selStr.c_str(),
          g_fullscreen ? "fullscreen mirror" : "windowed (main only)",
          g_r.width, g_r.height);
}
static void applyWindowMode() { applyOutputs(); }

static int g_pendingW = 0, g_pendingH = 0;
static double g_pendingResizeAt = -1;
static HWND g_gui = nullptr;
static void createGui(HINSTANCE hInst);
static bool g_guiSync = false; // true while syncing controls (suppress events)
static bool g_demoAuto = false; // demo was auto-enabled by WASAPI failure
static void setViewMode(int m) {
    g_viewMode = ((m % VM_COUNT) + VM_COUNT) % VM_COUNT;
    g_modeLabelT = 2.5f;
    updateTitle(); updateGuiControls();
    logf_("view mode -> %s", viewModeName(g_viewMode));
}
static void setBarColor(int c) {
    g_barColor = ((c % BC_COUNT) + BC_COUNT) % BC_COUNT;
    updateGuiControls();
    logf_("bar color -> %s", barColorName(g_barColor));
}
static void setPaletteSel(int sel) { // 0=AUTO, 1..5 manual
    if (sel <= 0) { g_an.autoPalette = true; logf_("palette AUTO"); }
    else { g_an.palette = sel - 1; g_an.autoPalette = false;
           logf_("palette %d (manual)", sel); }
    updateTitle(); updateGuiControls();
}
static void manualDrop() {
    g_an.blackout = false;
    if (g_an.state == ST_DROP || g_an.state == ST_FINALE) {
        g_explode = 1.0f;
        triggerFlash(g_nowSec, 1, 1, 1, 0.85f, 0.10f, true);
    } else triggerDrop(g_nowSec, true);
    updateGuiControls();
}
static void startEndshow() {
    g_an.blackout = false;
    g_an.state = ST_FINALE; g_an.stateTime = 0;
    g_explode = 1.0f;
    if (g_autoPattern) switchPattern(true);
    triggerFlash(g_nowSec, 1, 1, 1, 0.90f, 0.11f, true);
    logf_("ENDSHOW finale started (30 s, ends in blackout; B/Space/E to resume)");
    updateGuiControls();
}
static void toggleBlackout() {
    g_an.blackout = !g_an.blackout;
    logf_("blackout %s (manual)", g_an.blackout ? "ON" : "OFF");
    updateGuiControls();
}
static void toggleDemo() {
    g_demoAuto = false; // manual choice wins over auto hand-back
    g_an.demoMode = !g_an.demoMode;
    g_demoActive.store(g_an.demoMode);
    logf_("demo signal %s", g_an.demoMode ? "ON" : "OFF");
    updateGuiControls();
}
static void cycleDisplay() {
    // P key: single-display cycle (selection becomes just the next one)
    refreshMonitors();
    int next = (g_monitorIdx + 1) % (int)g_monitors.size();
    g_monSelected.assign(g_monitors.size(), false);
    g_monSelected[next] = true;
    g_fullscreen = true;
    applyOutputs();
    logf_("display -> monitor %d (%s, single)", next,
          g_monitors[next].primary ? "primary" : "non-primary");
}
static void setAllDisplays() {
    refreshMonitors();
    g_monSelected.assign(g_monitors.size(), true);
    g_fullscreen = true;
    applyOutputs();
    logf_("display -> ALL %d monitors (mirror)", (int)g_monitors.size());
}
static void setSingleProjector() {
    refreshMonitors();
    g_monSelected.assign(g_monitors.size(), false);
    g_monSelected[pickProjectorMonitor()] = true;
    g_fullscreen = true;
    applyOutputs();
    logf_("display -> projector single (monitor %d)",
          pickProjectorMonitor() + 1);
}
static void toggleAllDisplays() {
    refreshMonitors();
    bool all = (int)selectedMonitors().size() == (int)g_monitors.size()
               && g_monitors.size() > 1;
    if (all) setSingleProjector(); else setAllDisplays();
}
static void clubPreset() {
    // v8: one-click club settings (brightness/aggression near max)
    g_brightness = 1.95f;
    g_aggression = 1.75f;
    logf_("CLUB preset (brightness %.2f aggression %.2f)", g_brightness, g_aggression);
    updateGuiControls();
}
static void manualPattern() {
    switchPattern(false, true);
    g_explode = std::max(g_explode, 0.55f);
    for (int i = 0; i < NBEAM; i++)
        g_beams[i].angVel += ((i % 2 == 0) ? 1.0f : -1.0f) * 1.8f * g_aggression;
}
static void maybeAutoPattern(bool randomJump) {
    if (g_autoPattern) switchPattern(randomJump);
}
// The radial convergence picture belongs to the build climax: force it
// once when the build is nearly done, so it reads as tightening toward
// the drop (then the gap freeze + explosion release it).
static void forceBuildRadial() {
    if (!g_autoPattern) return;
    int next = (g_pattern == 2) ? 6 : 2;
    // alternate between the two radial figures across builds
    for (int h = (int)g_patternHistory.size() - 1; h >= 0; h--) {
        if (g_patternHistory[h] == 2) { next = 6; break; }
        if (g_patternHistory[h] == 6) { next = 2; break; }
    }
    g_pattern = next;
    g_beatsSincePattern = 0;
    g_patternHistory.push_back(next);
    while (g_patternHistory.size() > 24) g_patternHistory.pop_front();
    logf_("pattern -> %d %s (build climax)", g_pattern, PATTERN_NAMES[g_pattern]);
}

// ---------------------------------------------------------------- GUI re-show
// The GUI must always be bring-back-able: G key (show window focus),
// Ctrl+Shift+G (global hotkey, any focus), right-click menu on the show,
// double-click on the show, and the tray icon. Closing the GUI only hides
// it; if it somehow got destroyed, showGui recreates it.
static void showGui() {
    if (!g_gui || !IsWindow(g_gui)) {
        g_gui = nullptr;
        createGui(g_hInst);
        if (!g_gui) { logf_("GUI recreation failed"); return; }
    }
    if (IsIconic(g_gui)) ShowWindow(g_gui, SW_RESTORE);
    ShowWindow(g_gui, SW_SHOW);
    SetWindowPos(g_gui, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    SetForegroundWindow(g_gui);
    BringWindowToTop(g_gui);
    updateGuiControls();
    refreshDisplayCheckboxes();
    logf_("control GUI shown");
}
static void toggleGui() {
    if (g_gui && IsWindow(g_gui) && IsWindowVisible(g_gui)
        && !IsIconic(g_gui)) {
        ShowWindow(g_gui, SW_HIDE);
        logf_("control GUI hidden (G / Ctrl+Shift+G / right-click / tray "
              "to bring it back)");
    } else showGui();
}

// Tray icon: left-click shows the GUI, right-click opens the same menu
// as the show window. Re-added on Explorer restart (TaskbarCreated).
static const UINT WM_TRAYICON = WM_APP + 17;
static UINT g_taskbarCreatedMsg = 0;
static NOTIFYICONDATAW g_nid = {};
static bool g_trayAdded = false;
static void addTrayIcon() {
    if (!g_hwnd) return;
    if (!g_taskbarCreatedMsg)
        g_taskbarCreatedMsg = RegisterWindowMessageW(L"TaskbarCreated");
    memset(&g_nid, 0, sizeof(g_nid));
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = g_hwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAYICON;
    g_nid.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    wcsncpy(g_nid.szTip, L"ProjectClub（クリックで操作GUI）",
            sizeof(g_nid.szTip) / sizeof(wchar_t) - 1);
    g_trayAdded = Shell_NotifyIconW(NIM_ADD, &g_nid) != FALSE;
    if (g_trayAdded) {
        g_nid.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &g_nid);
    }
    logf_("tray icon %s", g_trayAdded ? "added" : "FAILED to add");
}
static void removeTrayIcon() {
    if (g_trayAdded) {
        Shell_NotifyIconW(NIM_DELETE, &g_nid);
        g_trayAdded = false;
    }
}

// Context menu (show right-click / tray right-click)
enum {
    IDM_GUI = 2001, IDM_MODE_BASE = 2100, IDM_BARCOLOR_BASE = 2200,
    IDM_DISP_ALL = 2301, IDM_DISP_SINGLE, IDM_DISP_NEXT, IDM_DISP_TOGGLE_ALL,
    IDM_BLACKOUT = 2401, IDM_DEMO, IDM_CLUB, IDM_DROP, IDM_ENDSHOW,
    IDM_FULLSCREEN, IDM_EXIT
};
static void handleMenuCommand(int id) {
    if (id == IDM_GUI) showGui();
    else if (id >= IDM_MODE_BASE && id < IDM_MODE_BASE + VM_COUNT)
        setViewMode(id - IDM_MODE_BASE);
    else if (id >= IDM_BARCOLOR_BASE && id < IDM_BARCOLOR_BASE + BC_COUNT)
        setBarColor(id - IDM_BARCOLOR_BASE);
    else if (id == IDM_DISP_ALL) setAllDisplays();
    else if (id == IDM_DISP_SINGLE) setSingleProjector();
    else if (id == IDM_DISP_NEXT) cycleDisplay();
    else if (id == IDM_DISP_TOGGLE_ALL) toggleAllDisplays();
    else if (id == IDM_BLACKOUT) toggleBlackout();
    else if (id == IDM_DEMO) toggleDemo();
    else if (id == IDM_CLUB) clubPreset();
    else if (id == IDM_DROP) manualDrop();
    else if (id == IDM_ENDSHOW) startEndshow();
    else if (id == IDM_FULLSCREEN) {
        g_fullscreen = !g_fullscreen;
        applyOutputs();
    }
    else if (id == IDM_EXIT) DestroyWindow(g_hwnd);
}
static void showContextMenu(HWND owner, POINT pt) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, IDM_GUI, L"操作GUIを表示 (G)");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    HMENU modeMenu = CreatePopupMenu();
    static const wchar_t* modeNames[VM_COUNT] = {
        L"LASER", L"縦バー", L"LASER + バー", L"FLASH（音量で明滅）",
        L"WAVE RIBBON", L"TERRAIN", L"WIREFRAME WAVE", L"ORB"};
    for (int i = 0; i < VM_COUNT; i++)
        AppendMenuW(modeMenu, MF_STRING | (i == g_viewMode ? MF_CHECKED : 0),
                    IDM_MODE_BASE + i, modeNames[i]);
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)modeMenu, L"表示モード");
    HMENU barMenu = CreatePopupMenu();
    static const wchar_t* barNames[BC_COUNT] = {
        L"パレット連動", L"緑→黄→赤", L"グリーン", L"シアン",
        L"マゼンタ", L"ホワイト", L"オレンジ", L"青紫グラデーション"};
    for (int i = 0; i < BC_COUNT; i++)
        AppendMenuW(barMenu, MF_STRING | (i == g_barColor ? MF_CHECKED : 0),
                    IDM_BARCOLOR_BASE + i, barNames[i]);
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)barMenu, L"縦バーの色 (T)");
    HMENU dispMenu = CreatePopupMenu();
    AppendMenuW(dispMenu, MF_STRING, IDM_DISP_ALL, L"全画面へミラー出力");
    AppendMenuW(dispMenu, MF_STRING, IDM_DISP_SINGLE,
                L"プロジェクター単一");
    AppendMenuW(dispMenu, MF_STRING, IDM_DISP_NEXT,
                L"次の画面へ単一出力 (P)");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)dispMenu, L"出力ディスプレイ");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (g_an.blackout ? MF_CHECKED : 0),
                IDM_BLACKOUT, L"ブラックアウト (B)");
    AppendMenuW(menu, MF_STRING | (g_an.demoMode ? MF_CHECKED : 0),
                IDM_DEMO, L"デモ信号 (M)");
    AppendMenuW(menu, MF_STRING, IDM_CLUB, L"CLUBプリセット (L)");
    AppendMenuW(menu, MF_STRING, IDM_DROP, L"ドロップ発火 (Space)");
    AppendMenuW(menu, MF_STRING, IDM_ENDSHOW, L"ENDSHOW (E)");
    AppendMenuW(menu, MF_STRING | (g_fullscreen ? MF_CHECKED : 0),
                IDM_FULLSCREEN, L"全画面 (F)");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_EXIT, L"終了 (Esc)");
    SetCursor(arrowCursor()); // menu must be clickable on the show screen
    SetForegroundWindow(owner);
    int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
                             pt.x, pt.y, 0, owner, nullptr);
    PostMessage(owner, WM_NULL, 0, 0); // tray-menu dismissal quirk
    DestroyMenu(menu);
    refreshCursor();
    if (cmd) handleMenuCommand(cmd);
}

static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (g_taskbarCreatedMsg && msg == g_taskbarCreatedMsg) {
        g_trayAdded = false;
        addTrayIcon(); // Explorer restarted: put the tray icon back
        return 0;
    }
    switch (msg) {
    case WM_SETCURSOR:
        // Hide only over the fullscreen show's client area. Everywhere else
        // (windowed show, caption/borders, GUI, desktop) arrow stays.
        if (LOWORD(lp) == HTCLIENT) {
            SetCursor(g_fullscreen ? nullptr : arrowCursor());
            return TRUE;
        }
        break; // non-client: DefWindowProc gives resize arrows etc.
    case WM_ACTIVATEAPP:
        logf_("show window %s focus", wp ? "gained" : "lost");
        if (wp) refreshCursor();
        return 0;
    case WM_DESTROY:
        if (hwnd != g_hwnd) return 0; // extra output: selection changed
        SetCursor(arrowCursor()); // never leave a hidden cursor behind
        removeTrayIcon();
        UnregisterHotKey(hwnd, 1);
        g_quit.store(true);
        PostQuitMessage(0);
        return 0;
    case WM_SIZE:
        if (hwnd != g_hwnd) {
            // extra output resized (monitor change): resize its swapchain
            if (g_r.ok && wp != SIZE_MINIMIZED && LOWORD(lp) > 0
                && HIWORD(lp) > 0)
                for (auto& o : g_outputs)
                    if (o.hwnd == hwnd)
                        resizeSwapFor(o, LOWORD(lp), HIWORD(lp));
            return 0;
        }
        // Debounce: recreating swapchain+targets on every drag frame is a
        // hitch source. Apply once the size settles (main loop, 150 ms).
        if (g_r.ok && wp != SIZE_MINIMIZED && LOWORD(lp) > 0 && HIWORD(lp) > 0) {
            g_pendingW = LOWORD(lp); g_pendingH = HIWORD(lp);
            g_pendingResizeAt = g_nowSec;
        }
        return 0;
    case WM_DISPLAYCHANGE:
        // monitors plugged/unplugged/resolution changed: re-reconcile
        refreshMonitors();
        applyOutputs();
        return 0;
    case WM_RBUTTONUP: {
        POINT pt; GetCursorPos(&pt);
        showContextMenu(hwnd, pt);
        return 0;
    }
    case WM_CONTEXTMENU: {
        POINT pt = {(short)LOWORD(lp), (short)HIWORD(lp)};
        if (pt.x == -1 && pt.y == -1) GetCursorPos(&pt);
        showContextMenu(hwnd, pt);
        return 0;
    }
    case WM_LBUTTONDBLCLK:
        showGui(); // double-click the show: GUI back, no keys needed
        return 0;
    case WM_TRAYICON: {
        UINT ev = LOWORD(lp);
        // NOTIFYICON_VERSION_4 reports clicks as NIN_SELECT/NIN_KEYSELECT
        if (ev == WM_LBUTTONUP || ev == WM_LBUTTONDBLCLK
            || ev == NIN_SELECT || ev == NIN_KEYSELECT) showGui();
        else if (ev == WM_RBUTTONUP || ev == WM_CONTEXTMENU) {
            POINT pt; GetCursorPos(&pt);
            showContextMenu(g_hwnd, pt);
        }
        return 0;
    }
    case WM_HOTKEY:
        if (wp == 1) toggleGui(); // Ctrl+Shift+G, works from any focus
        return 0;
    case WM_KEYDOWN: {
        Analysis& a = g_an;
        switch (wp) {
        case VK_ESCAPE: case 'Q':
            DestroyWindow(g_hwnd); break;
        case VK_SPACE: manualDrop(); break; // assist; automatic detection is primary
        case 'E': startEndshow(); break;
        case 'B': toggleBlackout(); break;
        case 'L': clubPreset(); break; // club preset
        case 'M': toggleDemo(); break;
        case 'G': toggleGui(); break;
        case 'V': case VK_TAB:
            setViewMode(g_viewMode
                        + ((GetKeyState(VK_SHIFT) & 0x8000) ? -1 : 1));
            break;
        case 'T': setBarColor(g_barColor + 1); break;
        case 'C': setPaletteSel((a.palette + 1) % 5 + 1); break;
        case 'P': cycleDisplay(); break;
        case 'A': toggleAllDisplays(); break; // all-mirror <-> single
        case 'F':
            g_fullscreen = !g_fullscreen;
            applyOutputs();
            break;
        case '0': setPaletteSel(0); break;
        case '1': case '2': case '3': case '4': case '5':
            setPaletteSel((int)(wp - '0')); break;
        case VK_OEM_PLUS: case VK_ADD:
            a.sensitivity = clampf(a.sensitivity * 1.18f, 0.25f, 4.0f);
            logf_("sensitivity %.2f", a.sensitivity); updateGuiControls();
            break;
        case VK_OEM_MINUS: case VK_SUBTRACT:
            a.sensitivity = clampf(a.sensitivity / 1.18f, 0.25f, 4.0f);
            logf_("sensitivity %.2f", a.sensitivity); updateGuiControls();
            break;
        }
        return 0;
    }
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}


// ---------------------------------------------------------------- control GUI
// Small control window that lives on the primary display while the show runs
// borderless-fullscreen on the projector. Closing it only hides it (G reopens);
// it never ends the app and clicking it does not disturb the fullscreen show
// (borderless window, not exclusive fullscreen).
enum {
    IDC_MODE = 1001, IDC_PALETTE, IDC_BRIGHT, IDC_AGGRO, IDC_SENS,
    IDC_PATTERN, IDC_AUTOPAT, IDC_DROP, IDC_ENDSHOW, IDC_BLACKOUT,
    IDC_DEMO, IDC_DISPLAY, IDC_STATUS, IDC_CLUB,
    IDC_BARCOLOR, IDC_DISP_ALL, IDC_DISP_SINGLE, IDC_DISP_REFRESH,
    IDC_DISP0 = 1100 // + monitor index, up to 6 checkboxes
};
static const int MAX_DISP_CHECK = 6;
static HWND guiChild(int id) { return g_gui ? GetDlgItem(g_gui, id) : nullptr; }

static void updateGuiControls() {
    if (!g_gui || !IsWindow(g_gui)) return;
    g_guiSync = true;
    SendMessageW(guiChild(IDC_MODE), CB_SETCURSEL, g_viewMode, 0);
    SendMessageW(guiChild(IDC_BARCOLOR), CB_SETCURSEL, g_barColor, 0);
    for (int i = 0; i < MAX_DISP_CHECK; i++) {
        HWND c = guiChild(IDC_DISP0 + i);
        if (c) SendMessageW(c, BM_SETCHECK,
                            (i < (int)g_monSelected.size()
                             && g_monSelected[i]) ? BST_CHECKED
                                                   : BST_UNCHECKED, 0);
    }
    SendMessageW(guiChild(IDC_PALETTE), CB_SETCURSEL,
                 g_an.autoPalette ? 0 : g_an.palette + 1, 0);
    SendMessageW(guiChild(IDC_BRIGHT), TBM_SETPOS, TRUE,
                 (LPARAM)lroundf(g_brightness * 100.0f));
    SendMessageW(guiChild(IDC_AGGRO), TBM_SETPOS, TRUE,
                 (LPARAM)lroundf(g_aggression * 100.0f));
    SendMessageW(guiChild(IDC_SENS), TBM_SETPOS, TRUE,
                 (LPARAM)lroundf(g_an.sensitivity * 100.0f));
    SendMessageW(guiChild(IDC_AUTOPAT), BM_SETCHECK,
                 g_autoPattern ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(guiChild(IDC_BLACKOUT), BM_SETCHECK,
                 g_an.blackout ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(guiChild(IDC_DEMO), BM_SETCHECK,
                 g_an.demoMode ? BST_CHECKED : BST_UNCHECKED, 0);
    g_guiSync = false;
}

// Monitor checkbox labels/visibility (resolution, primary mark).
static void refreshDisplayCheckboxes() {
    if (!g_gui || !IsWindow(g_gui)) return;
    for (int i = 0; i < MAX_DISP_CHECK; i++) {
        HWND c = guiChild(IDC_DISP0 + i);
        if (!c) continue;
        if (i < (int)g_monitors.size()) {
            RECT& r = g_monitors[i].rc;
            wchar_t buf[96];
            swprintf(buf, 96, L"画面%d %dx%d%s", i + 1,
                     (int)(r.right - r.left), (int)(r.bottom - r.top),
                     g_monitors[i].primary ? L"（主）" : L"");
            SetWindowTextW(c, buf);
            ShowWindow(c, SW_SHOW);
        } else ShowWindow(c, SW_HIDE);
    }
}

static const wchar_t* stateNameW() {
    if (g_an.silent) return L"無音（暗転）";
    switch (g_an.section) {
    case SEC_INTRO:  return L"INTRO";
    case SEC_GROOVE: return L"GROOVE";
    case SEC_BREAK:  return L"BREAK";
    case SEC_BUILD:  return L"BUILD";
    case SEC_DROP:   return L"DROP";
    case SEC_ANTI:   return L"ANTICLIMAX";
    case SEC_FINALE: return L"ENDSHOW";
    }
    return L"通常";
}
static void updateGuiStatus() {
    if (!g_gui || !IsWindowVisible(g_gui)) return;
    wchar_t buf[256];
    static wchar_t lastBuf[256] = {0};
    const wchar_t* arrow = g_an.upDown > 0.18f ? L"▲" :
                           (g_an.upDown < -0.18f ? L"▼" : L"―");
    wchar_t loudBar[11];
    int filled = (int)(g_an.loud * 10.0f + 0.5f);
    for (int i = 0; i < 10; i++) loudBar[i] = i < filled ? L'\u2588' : L'\u2591';
    loudBar[10] = 0;
    swprintf(buf, 256,
             L"%hs / 状態: %s %s / %hs %.0f%% (%hs %.0f%%)%hs / %.0f BPM / %s / 音量 %s %.0f dB / Win音量 %.0f%% 補正x%.1f%s",
             viewModeName(g_viewMode),
             stateNameW(), arrow, genreName(g_an.genre),
             g_an.genreConf * 100.0f, genreName(g_an.genre2),
             g_an.genreScore[g_an.genre2] * 100.0f,
             g_an.zaag > 0.62f ? " ZAAG" : "", g_an.bpm,
             PATTERN_NAMES_W[g_pattern], loudBar, g_an.loudDb,
             g_endpointVol.load() * 100.0f, g_volCompGain.load(),
             g_endpointMute.load() ? L"（ミュート）" : L"");
    if (wcscmp(buf, lastBuf) != 0) {
        wcscpy(lastBuf, buf);
        SetWindowTextW(guiChild(IDC_STATUS), buf);
    }
}

static LRESULT CALLBACK guiProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_SETCURSOR:
        // Control GUI (and its buttons/sliders, whose WM_SETCURSOR forwards
        // here via DefWindowProc): always the normal arrow.
        SetCursor(arrowCursor());
        return TRUE;
    case WM_KEYDOWN:
        if (wp == 'G' || wp == VK_ESCAPE) { ShowWindow(hwnd, SW_HIDE); return 0; }
        if (wp == 'V') { setViewMode(g_viewMode + 1); return 0; }
        if (wp == 'T') { setBarColor(g_barColor + 1); return 0; }
        break;
    case WM_CLOSE: // hide only; the show keeps running.
        // Bring it back with G / Ctrl+Shift+G / show right-click /
        // double-click / tray icon.
        ShowWindow(hwnd, SW_HIDE);
        logf_("control GUI hidden via close (G / Ctrl+Shift+G / "
              "right-click / tray to reopen)");
        return 0;
    case WM_COMMAND: {
        if (g_guiSync) return 0;
        int id = LOWORD(wp), code = HIWORD(wp);
        if (id == IDC_MODE && code == CBN_SELCHANGE) {
            int sel = (int)SendMessageW((HWND)lp, CB_GETCURSEL, 0, 0);
            if (sel >= 0) setViewMode(sel);
        } else if (id == IDC_PALETTE && code == CBN_SELCHANGE) {
            int sel = (int)SendMessageW((HWND)lp, CB_GETCURSEL, 0, 0);
            if (sel >= 0) setPaletteSel(sel);
        } else if (id == IDC_BARCOLOR && code == CBN_SELCHANGE) {
            int sel = (int)SendMessageW((HWND)lp, CB_GETCURSEL, 0, 0);
            if (sel >= 0) setBarColor(sel);
        } else if (id >= IDC_DISP0 && id < IDC_DISP0 + MAX_DISP_CHECK) {
            // individual display selection (at least one must stay on)
            refreshMonitors();
            std::vector<bool> next(g_monitors.size(), false);
            for (int i = 0; i < (int)g_monitors.size()
                            && i < MAX_DISP_CHECK; i++) {
                HWND c = guiChild(IDC_DISP0 + i);
                next[i] = c && SendMessageW(c, BM_GETCHECK, 0, 0)
                               == BST_CHECKED;
            }
            bool any = false;
            for (bool b : next) any = any || b;
            if (!any) {
                logf_("display selection: last display cannot be turned off");
                updateGuiControls(); // restore checkbox state
            } else {
                g_monSelected = next;
                g_fullscreen = true;
                applyOutputs();
            }
        } else if (id == IDC_DISP_ALL) setAllDisplays();
        else if (id == IDC_DISP_SINGLE) setSingleProjector();
        else if (id == IDC_DISP_REFRESH) {
            refreshMonitors();
            applyOutputs();
            refreshDisplayCheckboxes();
        }
        else if (id == IDC_PATTERN) manualPattern();
        else if (id == IDC_AUTOPAT)
            g_autoPattern = SendMessageW((HWND)lp, BM_GETCHECK, 0, 0) == BST_CHECKED;
        else if (id == IDC_DROP) manualDrop();
        else if (id == IDC_ENDSHOW) startEndshow();
        else if (id == IDC_BLACKOUT) toggleBlackout();
        else if (id == IDC_DEMO) toggleDemo();
        else if (id == IDC_DISPLAY) cycleDisplay();
        else if (id == IDC_CLUB) clubPreset();
        return 0;
    }
    case WM_HSCROLL: {
        if (g_guiSync) return 0;
        HWND ctl = (HWND)lp;
        int pos = (int)SendMessageW(ctl, TBM_GETPOS, 0, 0);
        if (ctl == guiChild(IDC_BRIGHT)) g_brightness = clampf(pos / 100.0f, 0.4f, 2.6f);
        else if (ctl == guiChild(IDC_AGGRO)) g_aggression = clampf(pos / 100.0f, 0.3f, 2.2f);
        else if (ctl == guiChild(IDC_SENS)) g_an.sensitivity = clampf(pos / 100.0f, 0.25f, 4.0f);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void createGui(HINSTANCE hInst) {
    INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_BAR_CLASSES};
    InitCommonControlsEx(&icc);
    WNDCLASSW wc = {};
    wc.lpfnWndProc = guiProc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"ProjectorLaserGui";
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    RegisterClassW(&wc);
    // place on the primary display, top-left
    RECT pr = {0, 0, 1920, 1080};
    for (auto& m : g_monitors) if (m.primary) pr = m.rc;
    const int W = 340, H = 768;
    g_gui = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, wc.lpszClassName,
                            L"ProjectClub 操作",
                            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                            pr.left + 24, pr.top + 24, W, H,
                            nullptr, nullptr, hInst, nullptr);
    if (!g_gui) { logf_("GUI window creation failed"); return; }
    auto mk = [&](const wchar_t* cls, const wchar_t* text, DWORD style,
                  int x, int y, int w, int h, int id) {
        return CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style,
                               x, y, w, h, g_gui, (HMENU)(INT_PTR)id, hInst, nullptr);
    };
    int y = 12;
    auto label = [&](const wchar_t* t) {
        mk(L"STATIC", t, 0, 14, y, 300, 18, -1); y += 20;
    };
    auto combo = [&](int id, const wchar_t* const* items, int n) {
        HWND c = mk(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 14, y, 300, 200, id);
        for (int i = 0; i < n; i++) SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)items[i]);
        y += 32;
    };
    auto slider = [&](int id, int lo, int hi) {
        HWND c = mk(TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS, 14, y, 300, 28, id);
        SendMessageW(c, TBM_SETRANGE, TRUE, MAKELONG(lo, hi));
        y += 34;
    };
    auto button = [&](const wchar_t* t, int id, int x, int w, DWORD style = BS_PUSHBUTTON) {
        mk(L"BUTTON", t, style, x, y, w, 30, id);
    };

    label(L"表示モード (V)");
    { const wchar_t* it[] = {L"LASER", L"縦バー", L"LASER + バー",
                              L"FLASH（音量で明滅）", L"WAVE RIBBON",
                              L"TERRAIN", L"WIREFRAME WAVE", L"ORB"};
      combo(IDC_MODE, it, VM_COUNT); }
    label(L"縦バーの色 (T)");
    { const wchar_t* it[] = {L"パレット連動", L"緑→黄→赤", L"グリーン",
                              L"シアン", L"マゼンタ", L"ホワイト",
                              L"オレンジ", L"青紫グラデーション"};
      combo(IDC_BARCOLOR, it, BC_COUNT); }
    label(L"色パレット");
    { const wchar_t* it[] = {L"自動", L"UMFグリーン", L"Defqonレッド",
                              L"マゼンタ/シアン", L"アイス", L"サンセット"};
      combo(IDC_PALETTE, it, 6); }
    label(L"眩しさ");
    slider(IDC_BRIGHT, 40, 260);
    label(L"激しさ（切替頻度・速度）");
    slider(IDC_AGGRO, 30, 220);
    label(L"音の感度");
    slider(IDC_SENS, 25, 400);
    button(L"パターン切替", IDC_PATTERN, 14, 146);
    button(L"自動切替", IDC_AUTOPAT, 168, 146, BS_AUTOCHECKBOX);
    y += 38;
    button(L"ドロップ発火", IDC_DROP, 14, 146);
    button(L"ENDSHOW", IDC_ENDSHOW, 168, 146);
    y += 38;
    button(L"ブラックアウト", IDC_BLACKOUT, 14, 146, BS_AUTOCHECKBOX);
    button(L"デモ信号", IDC_DEMO, 168, 146, BS_AUTOCHECKBOX);
    y += 38;
    button(L"ディスプレイ切替", IDC_DISPLAY, 14, 146);
    button(L"CLUBプリセット", IDC_CLUB, 168, 146);
    y += 40;
    label(L"出力ディスプレイ（複数選択でミラー同時出力）");
    for (int i = 0; i < MAX_DISP_CHECK; i++) {
        int cx = (i % 2 == 0) ? 14 : 168;
        int cy = y + (i / 2) * 26;
        mk(L"BUTTON", L"", BS_AUTOCHECKBOX, cx, cy, 150, 24, IDC_DISP0 + i);
    }
    y += 3 * 26 + 4;
    button(L"全画面へ出力", IDC_DISP_ALL, 14, 96);
    button(L"単一（プロジェクター）", IDC_DISP_SINGLE, 114, 124);
    button(L"画面を再検出", IDC_DISP_REFRESH, 242, 74);
    y += 40;
    mk(L"STATIC", L"GUI再表示: G / Ctrl+Shift+G / 演出画面を右クリック・"
                   L"ダブルクリック / トレイアイコン",
       0, 14, y, 300, 30, -1);
    y += 34;
    mk(L"STATIC", L"", 0, 14, y, 300, 36, IDC_STATUS);
    // default GUI font on every child
    EnumChildWindows(g_gui, [](HWND child, LPARAM) -> BOOL {
        SendMessageW(child, WM_SETFONT,
                     (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
        return TRUE;
    }, 0);
    updateGuiControls();
    refreshDisplayCheckboxes();
    updateGuiStatus();
    ShowWindow(g_gui, SW_SHOWNOACTIVATE);
    logf_("control GUI created on primary display "
          "(G / Ctrl+Shift+G / right-click / tray reopens)");
}

// ---------------------------------------------------------------- analysis feed
static float bandAvg(const float* mag, int bins, int sampleRate, float loHz, float hiHz) {
    int lo = std::max(1, (int)(loHz / (sampleRate * 0.5f) * bins));
    int hi = std::min(bins - 1, (int)(hiHz / (sampleRate * 0.5f) * bins));
    double sum = 0;
    for (int i = lo; i <= hi; i++) sum += mag[i];
    return (float)(sum / std::max(1, hi - lo + 1));
}
static void analyzeAudio(float dt) {
    // FFT4096 for fine frequency resolution (64 log bands + 6 groups +
    // spectral flux). Window is ~85 ms at 48 kHz but we re-analyze every
    // frame on the latest samples, so onset timing stays frame-accurate.
    const int N = 4096;
    static float samples[N], re[N], im[N], mag[N / 2], prevMag[N / 2];
    // If no new samples arrive (playback paused/stopped: WASAPI loopback
    // simply stops delivering packets), the ring would keep replaying the
    // last audio forever. Treat a stale ring as true silence.
    static uint64_t lastWrite = 0;
    static float staleTime = 0;
    uint64_t w = g_ringWrite.load(std::memory_order_acquire);
    if (w == lastWrite) staleTime += dt; else { staleTime = 0; lastWrite = w; }
    float rms = ringSnapshot(samples, N);
    // 0.4 s tolerance: normal packet spacing and brief system hitches must
    // not read as silence (that caused sudden blackouts mid-track)
    if (staleTime > 0.40f) { memset(samples, 0, sizeof(samples)); rms = 0.0f; }
    g_an.rawRms = rms;
    {
        double acc = 0;
        for (int i = N - 1024; i < N; i++) acc += (double)samples[i] * samples[i];
        g_an.rawRmsFast = (float)sqrt(acc / 1024.0);
    }
    for (int i = 0; i < N; i++) {
        float hann = 0.5f - 0.5f * cosf(2.0f * (float)PI * i / (N - 1));
        re[i] = samples[i] * hann; im[i] = 0;
    }
    fft(re, im, N);
    for (int i = 0; i < N / 2; i++)
        mag[i] = sqrtf(re[i] * re[i] + im[i] * im[i]) / (N * 0.25f);
    int sr = g_sampleRate.load();
    float bass = sqrtf(bandAvg(mag, N / 2, sr, 25, 160)) * 1.55f;
    float mid = sqrtf(bandAvg(mag, N / 2, sr, 160, 2000)) * 1.9f;
    float treb = sqrtf(bandAvg(mag, N / 2, sr, 2000, 12000)) * 2.6f;
    auto smooth = [](float cur, float v, float up, float down) {
        return cur + (v - cur) * (v > cur ? up : down);
    };
    g_an.bass = smooth(g_an.bass, bass, 0.65f, 0.22f);
    g_an.mid = smooth(g_an.mid, mid, 0.5f, 0.18f);
    g_an.treble = smooth(g_an.treble, treb, 0.5f, 0.18f);
    g_an.rms = smooth(g_an.rms, rms, 0.6f, 0.25f);

    // spectral flux (half-wave rectified magnitude increase), frame-rate
    // normalized so thresholds do not depend on fps
    float fluxScale = clampf(1.0f / std::max(dt, 0.004f) / 60.0f, 0.5f, 2.5f);
    auto fluxAvg = [&](float loHz, float hiHz) {
        int lo = std::max(1, (int)(loHz / (sr * 0.5f) * (N / 2)));
        int hi = std::min(N / 2 - 1, (int)(hiHz / (sr * 0.5f) * (N / 2)));
        double sum = 0;
        for (int i = lo; i <= hi; i++) {
            float d = mag[i] - prevMag[i];
            if (d > 0) sum += d;
        }
        return (float)(sum / std::max(1, hi - lo + 1));
    };
    // 6 band groups: level + onset flux
    static const float grpLo[NGROUP] = {20, 60, 150, 400, 2000, 6000};
    static const float grpHi[NGROUP] = {60, 150, 400, 2000, 6000, 16000};
    static const float grpScale[NGROUP] = {1.6f, 1.55f, 1.7f, 1.9f, 2.4f, 2.8f};
    for (int gi = 0; gi < NGROUP; gi++) {
        float lvl = sqrtf(bandAvg(mag, N / 2, sr, grpLo[gi], grpHi[gi])) * grpScale[gi];
        g_an.grp[gi] = smooth(g_an.grp[gi], lvl, 0.60f, 0.20f);
        float fl = sqrtf(fluxAvg(grpLo[gi], grpHi[gi])) * grpScale[gi] * 2.6f * fluxScale;
        g_an.grpFlux[gi] = clampf(fl, 0.0f, 1.5f);
    }
    // 64 log-spaced bands 20 Hz..16 kHz: level + flux
    for (int i = 0; i < NLOGBAND; i++) {
        float f0 = 20.0f * powf(16000.0f / 20.0f, (float)i / NLOGBAND);
        float f1 = 20.0f * powf(16000.0f / 20.0f, (float)(i + 1) / NLOGBAND);
        float hi = std::max(f1, f0 * 1.08f);
        float lvl = sqrtf(bandAvg(mag, N / 2, sr, f0, hi));
        g_logBand[i] = smooth(g_logBand[i], lvl, 0.65f, 0.22f);
        g_logFlux[i] = clampf(sqrtf(fluxAvg(f0, hi)) * 5.0f * fluxScale, 0.0f, 1.5f);
    }
    // spectral centroid (log-normalized)
    {
        double num = 0, den = 0;
        for (int i = 1; i < N / 2; i++) {
            double f = (double)i / (N / 2) * sr * 0.5;
            if (f > 16000.0) break;
            num += f * mag[i]; den += mag[i];
        }
        float cent = den > 1e-9 ? (float)(num / den) : 100.0f;
        float norm = clampf(log2f(std::max(cent, 20.0f) / 100.0f) / 7.3f, 0.0f, 1.0f);
        g_an.centroid = smooth(g_an.centroid, norm, 0.35f, 0.35f);
    }
    memcpy(prevMag, mag, sizeof(mag));

    // vertical bars from the 64 log bands (interpolated to 128)
    float sens = g_an.sensitivity;
    for (int i = 0; i < NBARS; i++) {
        float pos = (float)i / (NBARS - 1) * (NLOGBAND - 1);
        int i0 = (int)pos;
        int i1 = std::min(NLOGBAND - 1, i0 + 1);
        float v = lerpf(g_logBand[i0], g_logBand[i1], pos - i0);
        float tilt = 0.85f + 0.55f * (float)i / NBARS; // gentle high-frequency lift
        g_barRaw[i] = clampf(v * 2.35f * tilt * sens, 0.0f, 1.15f);
    }
}

// ---------------------------------------------------------------- main
int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int) {
    g_hInst = hInst;
    initLogPath();
    srand((unsigned)GetTickCount());
    SetProcessDPIAware();
    SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED);
    logf_("ProjectClub starting (laser/flash/image modes, multi-display)");

    refreshMonitors();
    g_monitorIdx = pickProjectorMonitor();
    // default: single output on the projector (non-primary) display,
    // exactly as before; GUI/menu/A key can mirror to more displays
    g_monSelected.assign(g_monitors.size(), false);
    g_monSelected[g_monitorIdx] = true;
    logf_("monitors=%d chosen=%d (%s)", (int)g_monitors.size(), g_monitorIdx,
          g_monitors[g_monitorIdx].primary ? "primary" : "non-primary/projector");

    WNDCLASSA wc = {};
    wc.style = CS_DBLCLKS; // double-click show -> GUI back
    wc.lpfnWndProc = wndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = "ProjectorLaserWnd";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassA(&wc);
    RECT& mr = g_monitors[g_monitorIdx].rc;
    g_hwnd = CreateWindowExA(0, wc.lpszClassName, "ProjectClub",
                             WS_POPUP | WS_VISIBLE,
                             mr.left, mr.top, mr.right - mr.left, mr.bottom - mr.top,
                             nullptr, nullptr, hInst, nullptr);
    if (!g_hwnd) { logf_("CreateWindow failed"); return 1; }
    {
        Output main; main.hwnd = g_hwnd; main.isMain = true;
        main.monIdx = g_monitorIdx;
        main.w = mr.right - mr.left; main.h = mr.bottom - mr.top;
        g_outputs.push_back(main);
    }
    ShowWindow(g_hwnd, SW_SHOW);
    SetForegroundWindow(g_hwnd);
    updateTitle();

    if (!initD3D(g_hwnd, mr.right - mr.left, mr.bottom - mr.top)) {
        MessageBoxA(g_hwnd, "Direct3D 11 initialization failed.\nSee projectclub.log next to the exe.",
                    "ProjectClub", MB_OK | MB_ICONERROR);
        return 1;
    }
    createGui(hInst);
    applyOutputs(true);
    SetForegroundWindow(g_hwnd);
    refreshCursor();
    addTrayIcon();
    if (!RegisterHotKey(g_hwnd, 1, MOD_CONTROL | MOD_SHIFT, 'G'))
        logf_("Ctrl+Shift+G hotkey registration failed (in use?); "
              "G / right-click / tray still work");
    else logf_("global hotkey Ctrl+Shift+G registered (GUI toggle)");

    std::thread audio(wasapiThread);
    audio.detach();

    auto t0 = std::chrono::steady_clock::now();
    auto last = t0;
    double demoTime = 0;
    bool demoAutoChecked = false;
    float dtEma = 1.0f / 60.0f;
    int frameCount = 0;
    bool finaleFinalFlashDone = false;

    MSG msg = {};
    while (!g_quit.load()) {
        while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) { g_quit.store(true); break; }
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
        if (g_quit.load()) break;
        auto nowTp = std::chrono::steady_clock::now();
        double now = std::chrono::duration<double>(nowTp - t0).count();
        float rawDt = (float)std::chrono::duration<double>(nowTp - last).count();
        float dt = clampf(rawDt, 0.0005f, 0.05f);
        last = nowTp;
        g_nowSec = now;
        dtEma += (clampf(rawDt, 0.001f, 0.1f) - dtEma) * 0.03f;
        if (++frameCount % 60 == 0) adaptSupersample(dtEma, now);
        if (g_pendingResizeAt > 0 && now - g_pendingResizeAt > 0.15) {
            g_pendingResizeAt = -1;
            if (g_fullscreen) applyOutputs(); // scene = largest display
            else resizeD3D(g_pendingW, g_pendingH);
        }

        // if WASAPI never came up, fall back to demo signal (never a frozen black screen)
        if (!demoAutoChecked && now > 2.0) {
            demoAutoChecked = true;
            if (!g_audioOk.load() && !g_an.demoMode) {
                g_demoAuto = true;
                g_an.demoMode = true;
                g_demoActive.store(true);
                logf_("WASAPI unavailable -> demo signal ON (M toggles). See log above for cause.");
            }
        }
        // if the device comes back while demo fallback is running, hand back
        if (g_demoAuto && g_an.demoMode && g_audioOk.load() && now > 4.0) {
            static double audioBackSince = -1;
            if (audioBackSince < 0) audioBackSince = now;
            else if (now - audioBackSince > 2.0) {
                g_demoAuto = false;
                g_an.demoMode = false;
                g_demoActive.store(false);
                audioBackSince = -1;
                logf_("WASAPI back -> demo signal OFF, live audio resumed");
                updateGuiControls();
            }
        }
        if (g_an.demoMode) {
            int sr = 48000;
            g_sampleRate.store(sr);
            int n = (int)(dt * sr);
            static std::vector<float> buf;
            buf.resize(n);
            for (int i = 0; i < n; i++) buf[i] = demoSample(demoTime + (double)i / sr);
            demoTime += dt;
            ringPush(buf.data(), n);
        }

        analyzeAudio(dt);
        updateAnalysis(now, dt);
        Analysis& a = g_an;
        float pr, pg, pb;
        paletteRGB(a.palette, 0, pr, pg, pb);

        // ---- automatic laser + flash choreography ----
        if (a.evDrop) {
            // new color world lands with the drop (R10)
            if (a.autoPalette) {
                a.palette = (a.palette + 1) % 5;
                logf_("palette -> %d (drop)", a.palette + 1);
            }
            maybeAutoPattern(true);
            g_explode = 1.0f;
            for (int i = 0; i < NBEAM; i++)
                g_beams[i].angVel += ((i % 2 == 0) ? 1.0f : -1.0f)
                                   * (2.6f + 2.8f * g_aggression);
            triggerFlash(now, 1, 1, 1, 0.95f, 0.14f, true); // blinder burst
        }
        if (a.evLoudJump && a.state != ST_DROP) {
            // sudden loudness rise outside a drop: impact flash + burst
            g_explode = std::max(g_explode, 0.55f);
            triggerFlash(now, 1, 1, 1, 0.60f, 0.08f, true);
        }
        if (a.evBeat) {
            g_beatsSincePattern++;
            // Pattern changes land on beat boundaries: DROP every bar,
            // and at club aggression (>=1.3, the v8 default) every
            // 2 beats except techno, which keeps its hypnotic cadence
            // unless pushed to wild (>=1.6).
            bool wild = g_aggression >= 1.6f;
            GenreParams gp = genreParams(a.genre);
            int dropEvery = (wild || (g_aggression >= 1.3f
                                      && !genreHypnotic(a.genre)))
                          ? 2 : gp.cadDrop;
            // 2-color swap cue on its beat boundary (R9)
            if (a.beatIndex > 0 && a.beatIndex % gp.swapBeats == 0)
                g_colorSwap = !g_colorSwap;
            auto cadenceHit = [&](int every) {
                return a.beatIndex % every == 0 && g_beatsSincePattern >= every;
            };
            float sr, sg, sb;
            paletteRGB(a.palette, 1, sr, sg, sb);
            switch (a.state) {
            case ST_DROP:
                // strobe chase: alternate primary / secondary color flash
                if (a.beatIndex % 2 == 0)
                    triggerFlash(now, pr, pg, pb, 0.48f * gp.flash, 0.06f, false);
                else
                    triggerFlash(now, sr, sg, sb, 0.40f * gp.flash, 0.06f, false);
                if (cadenceHit(dropEvery)) {
                    maybeAutoPattern(false);
                    g_explode = std::max(g_explode, 0.65f);
                    triggerFlash(now, 1, 1, 1, 0.55f, 0.06f, true);
                }
                break;
            case ST_FINALE:
                triggerFlash(now, pr, pg, pb, 0.55f, 0.06f, false);
                if (cadenceHit(gp.cadNorm)) maybeAutoPattern(false);
                if (a.stateTime > 24.0f && a.beatIndex % 4 == 0)
                    triggerFlash(now, 1, 1, 1, 0.75f, 0.09f, true);
                break;
            case ST_BUILD:
                triggerFlash(now, pr, pg, pb,
                             (0.10f + 0.32f * a.intensity) * gp.flash, 0.06f, false);
                // beat-timer cadence; once the build is in its radial
                // climax (buildProg > 0.72) the timer stops so the
                // convergence holds until the gap/drop releases it
                if (a.buildProg <= 0.72f && cadenceHit(gp.cadNorm))
                    maybeAutoPattern(false);
                break;
            case ST_NORMAL:
                // techno: flash only on bar heads, restrained (R14/R15)
                if (!genreHypnotic(a.genre) || a.beatIndex % 4 == 0)
                    triggerFlash(now, pr, pg, pb, 0.18f * gp.flash, 0.06f, false);
                if (cadenceHit(wild ? 4 : gp.cadNorm)) maybeAutoPattern(false);
                break;
            case ST_BREAK:
                // near-dark: contrast is the effect; scene still turns
                // over on the slower break cadence (2 bars, techno 4)
                if (cadenceHit(gp.cadNorm * 2)) maybeAutoPattern(false);
                break;
            }
        }
        if (a.evSnare && (a.state == ST_DROP || a.state == ST_FINALE)) {
            float sr2, sg2, sb2;
            paletteRGB(a.palette, 1, sr2, sg2, sb2);
            triggerFlash(now, sr2, sg2, sb2,
                         0.28f + 0.16f * a.midOnset, 0.045f, false);
        }
        // v21 high voice -> flash: strong hat onsets tick a short
        // secondary-color flash in drops (never white, so the
        // photosensitivity rate limit is untouched)
        if (a.evHat && a.hatOnset > 0.50f
            && (a.state == ST_DROP || a.state == ST_FINALE)) {
            float hr, hg, hb;
            paletteRGB(a.palette, 1, hr, hg, hb);
            triggerFlash(now, hr, hg, hb,
                         0.16f * a.hatOnset, 0.030f, false);
        }
        if (a.evPhrase16 && a.state != ST_DROP && a.state != ST_FINALE) {
            // phrase boundary: palette may change here, never mid-drop (R10);
            // pattern switching runs on the beat cadence above
            if (a.autoPalette) {
                a.palette = (a.palette + 1) % 5;
                logf_("palette -> %d (phrase)", a.palette + 1);
            }
            if (a.intensity > 0.5f)
                triggerFlash(now, 1, 1, 1, 0.60f, 0.08f, true);
        }
        if (a.state == ST_FINALE) {
            if (a.stateTime < 1.0f) finaleFinalFlashDone = false;
            if (a.stateTime > 28.4f && !finaleFinalFlashDone) {
                finaleFinalFlashDone = true;
                g_explode = 1.0f; // final flash/explosion
                triggerFlash(now, 1, 1, 1, 0.95f, 0.16f, true);
            }
        }

        {
            // Pattern switching runs on the beat cadence in the evBeat
            // handler above (DROP 2 beats; elsewhere genre cadence on
            // bar heads). Two guards remain here: a pattern illegal in
            // the current section (radial outside BUILD) switches
            // immediately, and late BUILD forces the radial convergence
            // once (gap freeze -> drop explosion releases it).
            static bool buildRadialDone = false;
            static int illegalKey = -1; // pattern*8+section last handled
            if (a.section != SEC_BUILD) buildRadialDone = false;
            int key = g_pattern * 8 + (int)a.section;
            if (!patternAllowed(g_pattern, a.section)
                && a.section != SEC_DROP && key != illegalKey) {
                illegalKey = key;
                maybeAutoPattern(true);
                logf_("scene switch (section %d, illegal pattern)",
                      (int)a.section);
            }
            if (a.section == SEC_BUILD && !buildRadialDone
                && a.buildProg > 0.72f && g_pattern != 2 && g_pattern != 6) {
                buildRadialDone = true;
                forceBuildRadial();
            }
        }
        static double lastGuiStatus = 0;
        if (now - lastGuiStatus > 0.25) { lastGuiStatus = now; updateGuiStatus(); }
        float aspect = (float)g_r.width / (float)std::max(1, g_r.height);
        updateRig(dt, aspect);
        updateBars(dt);
        renderFrame((float)now, dt);
    }
    g_quit.store(true);
    removeTrayIcon();
    SetCursor(arrowCursor());
    SetThreadExecutionState(ES_CONTINUOUS);
    logf_("ProjectClub exiting");
    return 0;
}
