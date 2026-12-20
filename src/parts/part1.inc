// ProjectorLaser - Windows native audio-reactive laser show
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
    g_logPath = (pos == std::string::npos ? std::string("projector-laser.log")
                                         : p.substr(0, pos + 1) + "projector-laser.log");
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
