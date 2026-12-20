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
        float hw0 = bm.width * 1.12f, hw1 = bm.width * 0.34f;
        // uv.x = along, uv.y = lateral -1..1  (custom corners, not pushQuad)
        GVertex q[6] = {
            {bm.ox - px * hw0, bm.oy - py * hw0, 0.0f, -1.0f, r, g, b, bm.inten * gain},
            {bm.ox + px * hw0, bm.oy + py * hw0, 0.0f,  1.0f, r, g, b, bm.inten * gain},
            {ex - px * hw1,    ey - py * hw1,    1.0f, -1.0f, r, g, b, bm.inten * gain},
            {bm.ox + px * hw0, bm.oy + py * hw0, 0.0f,  1.0f, r, g, b, bm.inten * gain},
            {ex + px * hw1,    ey + py * hw1,    1.0f,  1.0f, r, g, b, bm.inten * gain},
            {ex - px * hw1,    ey - py * hw1,    1.0f, -1.0f, r, g, b, bm.inten * gain},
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
