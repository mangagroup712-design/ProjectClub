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
    snprintf(buf, sizeof(buf), "ProjectorLaser - %s - palette %d%s",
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
        HWND hwnd = CreateWindowExA(0, "ProjectorLaserWnd", "ProjectorLaser",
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
    wcsncpy(g_nid.szTip, L"ProjectorLaser（クリックで操作GUI）",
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
                            L"ProjectorLaser 操作",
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
    logf_("ProjectorLaser starting (laser/flash/image modes, multi-display)");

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
    g_hwnd = CreateWindowExA(0, wc.lpszClassName, "ProjectorLaser",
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
        MessageBoxA(g_hwnd, "Direct3D 11 initialization failed.\nSee projector-laser.log next to the exe.",
                    "ProjectorLaser", MB_OK | MB_ICONERROR);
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
    logf_("ProjectorLaser exiting");
    return 0;
}
