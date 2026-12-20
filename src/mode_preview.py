#!/usr/bin/env python3
"""Approximate preview of all 8 modes (LASER / BARS / LASER+BARS /
FLASH / WAVE RIBBON / TERRAIN / WIREFRAME WAVE / ORB), mirroring the
C++ geometry/shader formulas with a synthetic spectrum. Not a
screenshot: real output reacts to live audio. The LASER panel
mirrors v21: HDR additive accumulation (crossings sum), tip taper
(root x1.12 -> tip x0.34), soft-knee bloom, ACES tonemap.
Output: ../your_files/projector-laser-native/mode-preview.png
"""
import math, os, random
from PIL import Image, ImageDraw, ImageFilter, ImageFont

W, H = 640, 400          # panel size
COLS, ROWS = 4, 2
random.seed(7)
t = 3.7

def font(sz):
    for p in ("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
              "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"):
        if os.path.exists(p):
            return ImageFont.truetype(p, sz)
    return ImageFont.load_default()

# synthetic 128-band spectrum (bass-heavy with a screech bump)
band = []
for i in range(128):
    x = i / 127
    v = 0.95 * math.exp(-x * 3.2) + 0.45 * math.exp(-((x - 0.55) ** 2) / 0.01) \
        + 0.18 * math.exp(-x * 0.8) + 0.06 * random.random()
    band.append(min(v, 1.05))

def band_at(x01):
    pos = max(0.0, min(1.0, x01)) * 127
    i = int(pos)
    return band[i] * (1 - (pos - i)) + band[min(127, i + 1)] * (pos - i)

def _smooth(x):
    x = max(0.0, min(1.0, x))
    return x * x * (3 - 2 * x)

def _grad(tt, stops):
    c = stops[0][1]
    for (t0, c0), (t1, c1) in zip(stops, stops[1:]):
        k = _smooth((tt - t0) / max(t1 - t0, 1e-5))
        c = tuple(c[i] * (1 - k) + c1[i] * k for i in range(3))
    return c

def blue_purple(tt):
    return _grad(max(0.0, min(1.0, tt)),
                 [(0.0, (0.00, 0.05, 1.00)), (0.30, (0.00, 0.50, 1.00)),
                  (0.55, (0.35, 0.00, 1.00)), (0.80, (0.90, 0.00, 1.00)),
                  (1.0, (1.00, 0.00, 0.65))])

def _smoother(x):
    x = max(0.0, min(1.0, x))
    return x * x * x * (x * (x * 6 - 15) + 10)

def traffic(f):
    # v19: saturation-100 pure hues, green low (0-0.16), narrow
    # yellow raised to 0.45, orange 0.56, pure red from 0.68;
    # widened intervals + quintic interpolation (not abrupt).
    stops = [(0.0, (0.00, 1.00, 0.00)), (0.16, (0.00, 1.00, 0.00)),
             (0.31, (0.45, 1.00, 0.00)), (0.45, (1.00, 0.95, 0.00)),
             (0.56, (1.00, 0.42, 0.00)), (0.68, (1.00, 0.02, 0.00)),
             (1.15, (1.00, 0.00, 0.00))]
    c = stops[0][1]
    for (t0, c0), (t1, c1) in zip(stops, stops[1:]):
        k = _smoother((f - t0) / max(t1 - t0, 1e-5))
        c = tuple(c[i] * (1 - k) + c1[i] * k for i in range(3))
    return c

def ribbon_color(x, lower=False):
    c = _grad(max(0.0, min(1.0, x)),
              [(0.0, (0.10, 0.85, 0.90)), (0.15, (0.15, 0.65, 0.95)),
               (0.30, (0.35, 0.35, 0.95)), (0.45, (0.75, 0.25, 0.95)),
               (0.55, (0.80, 0.30, 0.95)), (0.70, (0.45, 0.30, 0.95)),
               (0.85, (0.15, 0.60, 0.95)), (1.0, (0.10, 0.80, 0.92))])
    if lower:
        c = tuple(c[i] * 0.72 + (0.55, 0.22, 0.95)[i] * 0.28 for i in range(3))
    return c

def rgb(c, a=1.0):
    return tuple(int(max(0, min(1, v * a)) * 255) for v in c)

def backdrop(img):
    px = img.load()
    for y in range(H):
        u = 1 - y / H * 2
        if u > 0:
            c = tuple((0.030 + (0.010 - 0.030) * u, 0.015 + (0.012 - 0.015) * u,
                       0.085 + (0.045 - 0.085) * u))
        else:
            c = (0.030 + (0.004 - 0.030) * -u, 0.015 + (0.004 - 0.015) * -u,
                 0.085 + (0.018 - 0.085) * -u)
        hor = math.exp(-abs(u + 0.08) * 5) * 0.05
        c = (c[0] + 0.10 * hor, c[1] + 0.25 * hor, c[2] + 0.85 * hor)
        col = rgb(c, 2.2)
        for x in range(W):
            px[x, y] = col
    return img

def glow(base, draw_fn, blur=6):
    layer = Image.new("RGB", (W, H), (0, 0, 0))
    draw_fn(ImageDraw.Draw(layer))
    base.paste(Image.blend(base, layer, 0.0), (0, 0))  # no-op keep size
    from PIL import ImageChops
    base.paste(ImageChops.add(base, layer.filter(ImageFilter.GaussianBlur(blur))), (0, 0))
    base.paste(ImageChops.add(base, layer), (0, 0))
    return base

def panel_laser(dim=1.0):
    # v21 mirror: float HDR accumulation, beams added (crossings
    # sum to 2x and push over the bloom knee), tapered profile,
    # warped-fbm-like haze (blurred value noise), ACES finish.
    import numpy as np
    rng = np.random.default_rng(11)
    img = np.zeros((H, W, 3), float)
    # haze: two blurred noise octaves, denser low in the frame
    hz = np.zeros((H, W), float)
    for gw, gh, amp in ((9, 6, 0.65), (19, 12, 0.35)):
        small = Image.fromarray(
            (rng.random((gh, gw)) * 255).astype("uint8"))
        hz += np.asarray(small.resize((W, H), Image.BICUBIC),
                         float) / 255.0 * amp
    yy = np.linspace(1.0, 0.35, H)[:, None]
    img += (np.array([0.05, 0.55, 0.65]) * (hz * hz * yy)[:, :, None]
            * 0.10 * dim)
    Y, X = np.mgrid[0:H, 0:W].astype(float)
    beams = []
    # bottom fan (cyan, dominant) + top fan (magenta, accent):
    # CROSS-like figure so intersections land mid-frame
    for i in range(13):
        fx = -0.92 + 1.84 * i / 12
        # modest inward tilt: crossings form a lattice across the
        # frame, never a single radial convergence point (that
        # figure is BUILD-only in the real show)
        beams.append(((fx * 0.5 + 0.5) * W, H + 6,
                      (0.5 + fx * 0.16) * W, -H * 0.25,
                      (0.05, 0.95, 1.0), 0.85))
        if i % 2 == 0:
            beams.append(((fx * 0.5 + 0.5) * W, -6,
                          (0.5 + fx * 0.20) * W, H * 1.25,
                          (1.0, 0.10, 0.85), 0.62))
    for x0, y0, x1, y1, col, amp in beams:
        dx, dy = x1 - x0, y1 - y0
        L2 = dx * dx + dy * dy
        tt = np.clip(((X - x0) * dx + (Y - y0) * dy) / L2, 0, 1)
        dist = np.abs((X - x0) * dy - (Y - y0) * dx) / math.sqrt(L2)
        # taper: half-width root 10px -> tip 3px (x0.30), and the
        # shader profile narrows further toward the tip
        hw = 10.0 * (1.0 - 0.70 * tt)
        taper = 1.0 - 0.62 * np.clip((tt - 0.15) / 0.85, 0, 1) ** 2
        vv = dist / np.maximum(hw, 0.5) / np.maximum(taper, 0.2)
        halo = np.clip(1 - np.abs(vv), 0, 1) ** 3 * 0.22
        mid = np.exp(-vv * vv * 24.0)
        core = np.exp(-vv * vv * 220.0) * 2.60
        along = ((1 - np.clip((tt - 0.60) / 0.40, 0, 1) ** 2 * 0.94)
                 / (1 + tt * 0.65))
        prof = (halo + mid)[:, :, None] * np.array(col) \
            + core[:, :, None] * (np.array(col) * 0.45 + 0.55)
        img += prof * (along * amp * dim)[:, :, None]
    # soft-knee bloom (threshold 0.85, knee 0.55, as in PSBright)
    lum = img.max(axis=2)
    soft = np.clip(lum - 0.85 + 0.55, 0, 1.10) ** 2 / (4 * 0.55)
    contrib = np.clip(np.maximum(soft, lum - 0.85)
                      / np.maximum(lum, 1e-4), 0, 1)
    bright = img * contrib[:, :, None]
    bloom = np.asarray(Image.fromarray(
        (np.clip(bright, 0, 1) * 255).astype("uint8")).filter(
        ImageFilter.GaussianBlur(7)), float) / 255.0
    out = img * 1.15 + bloom * 0.85
    out = out * (2.51 * out + 0.03) / (out * (2.43 * out + 0.59) + 0.14)
    return Image.fromarray((np.clip(out, 0, 1) * 255).astype("uint8"))

def panel_laser_bars():
    img = panel_laser(dim=0.62)
    d = ImageDraw.Draw(img)
    base_y, max_h = H - 4, H * 0.20
    slot = W * 0.94 / 128
    for i in range(128):
        v = min(band[i], 1.08)
        x0 = W * 0.03 + slot * i
        top = base_y - max(v, 0.004) * max_h
        for y in range(int(top), int(base_y)):
            f = (base_y - y) / (H * 0.74)  # absolute height fraction
            d.rectangle([x0, y, x0 + slot * 0.74, y + 1],
                        fill=rgb(traffic(f), 0.95))
    return img

def panel_flash():
    img = Image.new("RGB", (W, H), (0, 0, 0))
    px = img.load()
    env, loud = 0.95, 0.85
    c0, c1 = (0.02, 1.0, 0.18), (0.0, 0.80, 1.0)  # UMF palette
    for y in range(H):
        for x in range(W):
            u = (x / W * 2 - 1, 1 - y / H * 2)
            r = math.hypot(u[0] * 1.6, u[1]) / 1.6
            core = math.exp(-r * r * (2.6 - 1.5 * env))
            halo = math.exp(-r * r * 0.55) * 0.55
            smoke = 0.75 + 0.25 * math.sin(u[0] * 4 + t) * math.cos(u[1] * 3 - t * 0.7)
            mixv = 0.5 + u[0] * 0.18
            base = tuple(c0[i] * (1 - mixv) + c1[i] * mixv for i in range(3))
            amp = (0.05 + 1.55 * env * env) * smoke
            col = tuple(base[i] * amp * (0.35 + core + halo * env) for i in range(3))
            white = core * core * max(0, env - 0.82) * 1.4
            col = tuple(col[i] + white for i in range(3))
            # ACES-ish
            col = tuple(v * (2.51 * v + 0.03) / (v * (2.43 * v + 0.59) + 0.14) for v in col)
            px[x, y] = rgb(col)
    return img

def panel_ribbon():
    # v15: twisted single ribbon from reference-image analysis --
    # antiphase edge strands pinching into eyes, bright core band,
    # smoke ghosts, x-symmetric cyan->violet->cyan, dark-top bg.
    import numpy as np
    loud, kick, flow = 0.8, 0.4, 0.0
    amp = 0.80 + 0.45 * loud
    # background (analysis 4.2)
    yy, xx = np.mgrid[0:H, 0:W]
    px, py = xx / W, yy / H
    base = np.zeros((H, W, 3))
    k = np.clip((py - 0.25) / 0.5, 0, 1); k = k * k * (3 - 2 * k)
    for i, (a, b) in enumerate(zip((0.004, 0.006, 0.008),
                                   (0.050, 0.020, 0.090))):
        base[:, :, i] = a + (b - a) * k
    base += np.array((0.13, 0.015, 0.19)) * np.exp(
        -(((px - 0.53) / 0.40) ** 2 + ((py - 1.05) / 0.45) ** 2))[:, :, None]
    base += np.array((0.01, 0.07, 0.08)) * np.exp(
        -(((px + 0.08) / 0.30) ** 2 + ((py - 0.50) / 0.38) ** 2))[:, :, None]
    base += np.array((0.01, 0.08, 0.09)) * np.exp(
        -(((px - 1.08) / 0.32) ** 2 + ((py - 0.58) / 0.40) ** 2))[:, :, None]
    acc = base * 1.15
    SEG = 340
    pts = []
    for i in range(SEG + 1):
        x01 = -0.06 + 1.12 * i / SEG
        band = band_at(max(0.0, min(1.0, x01)))
        phase = 2 * math.pi * (1.41 * x01 + 0.64 * x01 * x01 + 0.046) - flow
        asym = 1 + 0.22 * math.sin(x01 * 5.1 + 1.3) \
            + 0.13 * math.sin(x01 * 11.7)
        A = (0.27 - 0.13 * max(0.0, min(1.0, x01))) * asym * \
            (0.78 + 0.50 * band + 0.18 * kick)
        yc = 0.02 - 0.14 * x01 + (band - 0.32) * 0.10 \
            + 0.035 * math.sin(x01 * 4.3 + 0.7)
        sn = math.sin(phase)
        pts.append((x01, yc + A * sn, yc - A * sn,
                    yc + 0.03 * math.sin(2 * math.pi * 1.4 * x01 + 1.0),
                    band))
    def to_px(x01, yndc):
        return ((x01) * W, (1 - (yndc + 1) / 2) * H)
    def add_layer(draw_fn, blur):
        nonlocal acc
        layer = Image.new("RGB", (W, H), (0, 0, 0))
        draw_fn(ImageDraw.Draw(layer))
        if blur:
            layer = layer.filter(ImageFilter.GaussianBlur(blur))
        acc = acc + np.asarray(layer, dtype=float) / 255.0
    def strip(get_y, halfw, kind_alpha, lower, blur, white=0.0):
        def draw(d):
            for i in range(SEG):
                x0, x1 = pts[i][0], pts[i + 1][0]
                c = ribbon_color(max(0.0, min(1.0, (x0 + x1) / 2)), lower)
                c = tuple(c[j] + (1 - c[j]) * white for j in range(3))
                a = kind_alpha * amp * (0.75 + 0.5 * pts[i][4])
                p = [to_px(x0, get_y(pts[i]) - halfw),
                     to_px(x1, get_y(pts[i + 1]) - halfw),
                     to_px(x1, get_y(pts[i + 1]) + halfw),
                     to_px(x0, get_y(pts[i]) + halfw)]
                d.polygon(p, fill=rgb(c, a))
        add_layer(draw, blur)
    def fill(dy, alpha):
        def draw(d):
            for i in range(SEG):
                c = ribbon_color(max(0.0, min(1.0, pts[i][0])))
                a = alpha * amp * (0.75 + 0.45 * pts[i][4])
                p = [to_px(pts[i][0], pts[i][2] + dy),
                     to_px(pts[i + 1][0], pts[i + 1][2] + dy),
                     to_px(pts[i + 1][0], pts[i + 1][1] + dy),
                     to_px(pts[i][0], pts[i][1] + dy)]
                d.polygon(p, fill=rgb(c, a))
        add_layer(draw, 6)
    # ghosts
    fill(0.24, 0.06); fill(-0.30, 0.09)
    strip(lambda p: p[1] + 0.24, 0.055, 0.09, False, 10)
    strip(lambda p: p[2] - 0.30, 0.055, 0.11, True, 10)
    # surface fill + strands + core (core = wide soft + narrow hot)
    fill(0.0, 0.20)
    strip(lambda p: p[2], 0.055, 0.24, True, 7)
    strip(lambda p: p[1], 0.055, 0.32, False, 7)
    strip(lambda p: p[2], 0.016, 0.36, True, 3, white=0.35)
    strip(lambda p: p[1], 0.016, 0.50, False, 3, white=0.42)
    strip(lambda p: p[3], 0.038, 0.38, False, 8, white=0.28)
    strip(lambda p: p[3], 0.014, 0.62, False, 3, white=0.55)
    # ACES-ish tonemap
    acc = acc * (2.51 * acc + 0.03) / (acc * (2.43 * acc + 0.59) + 0.14)
    return Image.fromarray((np.clip(acc, 0, 1) * 255).astype("uint8"))

def panel_terrain():
    img = backdrop(Image.new("RGB", (W, H)))
    ROWS_T, COLS_T = 46, 160
    hist = [[band_at(c / (COLS_T - 1)) * (0.75 + 0.25 * math.sin(r * 0.7 + c * 0.05))
             for c in range(COLS_T)] for r in range(ROWS_T)]
    def draw(d):
        gx = [[0] * COLS_T for _ in range(ROWS_T)]
        gy = [[0] * COLS_T for _ in range(ROWS_T)]
        gv = [[0] * COLS_T for _ in range(ROWS_T)]
        for r in range(ROWS_T):
            dd = r / (ROWS_T - 1)
            y_base = 0.40 - dd ** 1.55 * 1.58
            x_scale = 0.52 + 1.30 * dd
            h_scale = 0.05 + 0.95 * dd ** 1.7
            for c in range(COLS_T):
                x01 = c / (COLS_T - 1)
                ridge = abs(math.sin(c * 0.115 + 1.3 + r * 0.16)) ** 1.6 * 0.30 \
                    + abs(math.sin(c * 0.031 - r * 0.05)) ** 2 * 0.22
                v = min(hist[r][c] * 0.85 + ridge, 1.25)
                x = (x01 * 2 - 1) * x_scale
                y = y_base + v * h_scale * 1.30
                gx[r][c] = (x + 1) / 2 * W
                gy[r][c] = (1 - (y + 1) / 2) * H
                gv[r][c] = v
        for r in range(ROWS_T):
            dd = r / (ROWS_T - 1)
            for c in range(COLS_T - 1):
                v = (gv[r][c] + gv[r][c + 1]) / 2
                col = rgb(blue_purple(0.15 + v * 0.75),
                          (0.16 + 0.75 * dd) * (0.35 + 0.85 * v) * 1.6)
                d.line([gx[r][c], gy[r][c], gx[r][c + 1], gy[r][c + 1]], fill=col)
        for c in range(COLS_T):
            for r in range(ROWS_T - 1):
                dd = r / (ROWS_T - 1)
                v = (gv[r][c] + gv[r + 1][c]) / 2
                col = rgb(blue_purple(0.10 + v * 0.70),
                          (0.10 + 0.55 * dd) * (0.30 + 0.80 * v) * 1.4)
                d.line([gx[r][c], gy[r][c], gx[r + 1][c], gy[r + 1][c]], fill=col)
        for i in range(130):
            sx, sy = random.random() * W, random.random() * H * 0.25
            d.ellipse([sx, sy, sx + 2, sy + 2], fill=(140, 160, 220))
    return glow(img, draw, 4)

def panel_wire():
    img = backdrop(Image.new("RGB", (W, H)))
    def draw(d):
        for k in range(42):
            kf = k / 41
            y_off = (kf - 0.5) * 1.18
            cw = math.exp(-abs(y_off) * 1.6)
            pts = []
            for i in range(161):
                x01 = i / 160
                b = band_at(x01)
                env = math.sin(x01 * math.pi)
                y = y_off * 0.88 + (math.sin(x01 * 8.4 + t * 2.9 + k * 0.38) * 0.19
                    + math.sin(x01 * 19.0 - t * 4.4 + k * 0.83) * 0.075) \
                    * (0.35 + 1.25 * b + 0.44) * env \
                    + (b - 0.30) * 0.58 * cw * env
                pts.append(((x01 * 2 - 1) * 1.06, y))
            for i in range(160):
                b = band_at(i / 160)
                crest = min(b * 1.15, 1.0)
                col = rgb((0.10 + 0.78 * (crest * cw + 0.15),
                           0.38 + 0.57 * (crest * cw + 0.20), 1.0),
                          (0.20 + 0.55 * cw + 0.45 * b) * 1.5)
                p0 = ((pts[i][0] + 1) / 2 * W, (1 - (pts[i][1] + 1) / 2) * H)
                p1 = ((pts[i + 1][0] + 1) / 2 * W, (1 - (pts[i + 1][1] + 1) / 2) * H)
                d.line([p0, p1], fill=col, width=2)
    return glow(img, draw, 5)

def panel_orb():
    # NCS v20: soft-tube ring (gaussian core + glow shoulder +
    # inner fold fill, profile measured on reference crops),
    # Perlin/fBm displacement dot membrane (rotated 54x54 lattice,
    # spherical-shell warp, front + counter-flowing back layer +
    # motion-blur ghost), near-black bg with frozen-color glow.
    # Mirrors main.cpp VM_ORB geometry/shader formulas.
    import numpy as np
    env = 0.85
    R = min(0.84, 0.59 * (1 + 0.30 * env + 0.01)) / 2 * H  # px
    cx, cy = (0.412 + 1) / 2 * W, H / 2
    col = np.array([0.96, 0.98, 0.06])  # measured NCS yellow
    def hash2(ix, iy):
        x = np.sin(ix * 127.1 + iy * 311.7) * 43758.5453
        return x - np.floor(x)
    def vnoise(x, y):
        ix, iy = np.floor(x), np.floor(y)
        fx, fy = x - ix, y - iy
        ux, uy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
        a, b = hash2(ix, iy), hash2(ix + 1, iy)
        c, d = hash2(ix, iy + 1), hash2(ix + 1, iy + 1)
        return a + (b - a) * ux + (c - a) * uy + (a - b - c + d) * ux * uy
    def fbm(x, y):
        return (0.62 * vnoise(x, y)
                + 0.30 * vnoise(x * 2.13 + 5.2, y * 2.13 + 1.3)
                + 0.08 * vnoise(x * 4.41 + 9.1, y * 4.41 + 7.7))
    flow_ang = 0.6 + 0.11 * t
    fox, foy = math.cos(flow_ang) * t * 0.30, math.sin(flow_ang) * t * 0.30
    def field(nx, ny, sign=1.0, lag=0.0):
        eps = 0.055
        ox = sign * (fox - lag * math.cos(flow_ang))
        oy = sign * (foy - lag * math.sin(flow_ang))
        def F(x, y):
            return fbm(x * 1.05 + ox, y * 1.05 + oy)
        z = F(nx, ny)
        gx = (F(nx + eps, ny) - F(nx - eps, ny)) / (2 * eps)
        gy = (F(nx, ny + eps) - F(nx, ny - eps)) / (2 * eps)
        return z, gx, gy
    yy, xx = np.mgrid[0:H, 0:W].astype(float)
    dx, dy = (xx - cx) / R, (yy - cy) / R
    rr = np.hypot(dx, dy)
    ang = np.arctan2(-dy, dx)
    img = np.zeros((H, W, 3)) + np.array([0.003, 0.003, 0.006])
    img += col * (0.045 * np.exp(-rr * rr * 1.15)
                  + 0.030 * np.exp(-rr * rr * 0.22))[:, :, None]
    # ring (main + trailing ghost at 0.992R, alpha 0.20)
    for r_scale, a_scale in ((0.992, 0.20), (1.0, 1.0)):
        ca, sa = np.cos(ang), np.sin(ang)
        zrim, _, _ = field(ca * 0.97, sa * 0.97)
        fold = np.clip((zrim - 0.30) / 0.50, 0, 1)
        o4 = 0.5 + 0.5 * np.sin(4 * ang - 0.85 * t
                                + 1.2 * np.sin(2 * ang + 0.4 * t))
        lobe = np.clip(0.85 * fold ** 2 + 0.50 * o4 ** 3, 0, 1)
        thick = (0.035 + 0.58 * lobe ** 1.9) * (1.02 - 0.12 * env)
        d = rr / r_scale - 1.0
        inner_r = 1.0 - thick
        u = np.clip((rr / r_scale - inner_r) / np.maximum(thick, 1e-6),
                    0, 1)
        inner_fade = np.clip(u / 0.5, 0, 1)
        inner_fade = inner_fade * inner_fade * (3 - 2 * inner_fade)
        shadow = 1.0 - 0.20 * (0.5 + 0.5 * np.sin(2 * ang)) ** 2
        alpha_ang = (0.70 + 0.60 * lobe) * shadow * a_scale
        prof = (1.25 * np.exp(-(d / 0.045) ** 2)
                + 0.20 * np.exp(-np.abs(d) / 0.055)
                + 0.04 * np.exp(-np.abs(d) / 0.18)
                + np.where(d < 0, 0.95 * np.exp(d / 0.20) * inner_fade,
                           0.0)) * alpha_ang
        prof = prof * np.where(d < -0.03, 0.25 + 0.75 * inner_fade, 1.0)
        prof = np.where(rr / r_scale < inner_r, 0.0, prof)
        whitek = 0.32 * np.exp(-(d / 0.038) ** 2)
        ringcol = col[None, None, :] * (1 - whitek[:, :, None]) \
            + whitek[:, :, None]
        img += ringcol * prof[:, :, None]
    # dot membrane layers: back shell, ghost, front
    def dots_layer(sign, alpha_mul, size_mul, offset, lag):
        layer = Image.new("RGB", (W, H), (0, 0, 0))
        dr = ImageDraw.Draw(layer)
        GRID = 54
        warp_amp = 0.070 + 0.045 * env
        rot_c, rot_s = math.cos(0.32), math.sin(0.32)
        for gy in range(GRID):
            for gx in range(GRID):
                ux = (gx + 0.5 + offset) / GRID * 2 - 1
                uy = (gy + 0.5 + offset) / GRID * 2 - 1
                nx = ux * rot_c - uy * rot_s
                ny = ux * rot_s + uy * rot_c
                rr2 = nx * nx + ny * ny
                if rr2 > 0.96:
                    continue
                z, fgx, fgy = field(nx, ny, sign, lag)
                px2 = nx + sign * warp_amp * fgx
                py2 = ny + sign * warp_amp * fgy
                warp = 1.14 - 0.14 * rr2
                px2 *= warp; py2 *= warp
                rad = math.hypot(px2, py2)
                if rad > 0.985:
                    px2 *= 0.985 / rad; py2 *= 0.985 / rad
                facing = min(1.0, max(0.0, 0.5 + (z - 0.5) * 1.7))
                slope = min(1.0, math.hypot(fgx, fgy) * 1.1)
                rimf = 0.38 + 0.62 * rr2
                a = (0.022 + 0.105 * facing ** 3 * (0.45 + 0.65 * env)
                     + 0.060 * slope * slope) * rimf * alpha_mul
                sz = (0.55 + 0.65 * facing) * size_mul
                sx, sy = cx + px2 * R, cy - py2 * R
                c = tuple(int(min(1.0, (col[i] + (1 - col[i]) * 0.10)
                                  * a * 2.6) * 255) for i in range(3))
                dr.ellipse([sx - sz, sy - sz, sx + sz, sy + sz], fill=c)
        return layer
    for sign, am, sm, off, lag in ((-1, 0.38, 0.85, 0.5, 0.0),
                                   (1, 0.32, 1.15, 0.0, 0.040),
                                   (1, 1.0, 1.0, 0.0, 0.0)):
        layer = dots_layer(sign, am, sm, off, lag)
        img += np.asarray(layer.filter(ImageFilter.GaussianBlur(1.1)),
                          float) / 255.0 * 0.55
        img += np.asarray(layer, float) / 255.0 * 0.55
    img += col * (0.020 * np.exp(-((rr - 0.92) / 0.28) ** 2))[:, :, None]
    bloom = np.asarray(Image.fromarray(
        (np.clip(img, 0, 1) * 255).astype("uint8")).filter(
        ImageFilter.GaussianBlur(6)), float) / 255.0
    out = img + bloom * 0.35
    out = out * (2.51 * out + 0.03) / (out * (2.43 * out + 0.59) + 0.14)
    return Image.fromarray((np.clip(out, 0, 1) * 255).astype("uint8"))

def panel_bars():
    img = Image.new("RGB", (W, H), (0, 0, 0))
    px = img.load()
    base_y, max_h = H * 0.80, H * 0.74
    slot = W * 0.94 / 128
    for i in range(128):
        v = min(band[i], 1.08)
        x0 = int(W * 0.03 + slot * i)
        x1 = int(x0 + slot * 0.74)
        top = int(base_y - max(v, 0.004) * max_h)
        for y in range(top, int(base_y)):
            f = (base_y - y) / max_h
            col = rgb(traffic(f), 0.98 * (0.90 + 0.18 * _smooth(f)))
            for x in range(x0, max(x1, x0 + 1)):
                sheen = 0.90 + 0.18 * math.exp(-(((x - x0) / max(x1 - x0, 1) - 0.30) * 2.6) ** 2)
                px[x, y] = rgb(tuple(c / 255 * sheen for c in col))
        # reflection
        rf = min(v, 0.16)
        for y in range(int(base_y), int(base_y + rf * max_h)):
            fade = 1 - (y - base_y) / max(rf * max_h, 1)
            col = rgb(traffic(0.02), 0.20 * fade)
            for x in range(x0, max(x1, x0 + 1)):
                px[x, y] = col
    return glow(img, lambda d: None, 4)

panels = [("LASER", panel_laser), ("BARS: GREEN-YELLOW-RED", panel_bars),
          ("LASER+BARS", panel_laser_bars), ("FLASH", panel_flash),
          ("WAVE RIBBON", panel_ribbon), ("TERRAIN", panel_terrain),
          ("WIREFRAME WAVE", panel_wire), ("ORB", panel_orb)]
sheet = Image.new("RGB", (W * COLS + 8 * (COLS + 1), H * ROWS + 8 * (ROWS + 1)),
                  (12, 12, 16))
d = ImageDraw.Draw(sheet)
for idx, (name, fn) in enumerate(panels):
    img = fn()
    x = 8 + (idx % COLS) * (W + 8)
    y = 8 + (idx // COLS) * (H + 8)
    sheet.paste(img, (x, y))
    d.rectangle([x + 10, y + 10, x + 16 + d.textlength(name, font=font(22)),
                 y + 44], fill=(0, 0, 0))
    d.text((x + 16, y + 14), name, fill=(255, 255, 255), font=font(22))
out = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                   "..", "your_files", "projector-laser-native",
                   "mode-preview.png")
os.makedirs(os.path.dirname(out), exist_ok=True)
sheet.save(out)
sheet.save(os.path.join(os.path.dirname(os.path.abspath(__file__)),
                        "mode-preview.png"))
print("saved", os.path.normpath(out), sheet.size)
