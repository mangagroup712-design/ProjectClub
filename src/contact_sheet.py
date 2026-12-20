#!/usr/bin/env python3
"""Contact sheet for ProjectorLaser patterns (v9 self-critique tool).

Parses pattern tables from main.cpp and mirrors the geometry formulas in
computeTargets() at a representative beat (downbeat, kick=0.85) so all
65 patterns can be compared side by side: are they actually different
pictures? Also reports pairwise mask IoU similarity.
"""
import math, re, sys
from PIL import Image, ImageDraw, ImageFont

SRC = open('main.cpp').read()

def parse_names():
    m = re.search(r'PATTERN_NAMES\[NPATTERN\] = \{(.*?)\};', SRC, re.S)
    return re.findall(r'"([^"]+)"', m.group(1))

def parse_ints(name):
    m = re.search(name + r'\[NPATTERN\] = \{(.*?)\};', SRC, re.S)
    body = re.sub(r'//.*', '', m.group(1))
    return [eval(x) for x in re.findall(r'[\d|]+', body)]

def parse_floats(name):
    m = re.search(name + r'\[NPATTERN\] = \{(.*?)\};', SRC, re.S)
    return [float(x) for x in re.findall(r'[\d.]+(?=f)', m.group(1))]

NAMES = parse_names()
FAMILY = parse_ints('PATTERN_FAMILY')
SECTIONS = parse_ints('PATTERN_SECTIONS')
MAXLIT = parse_floats('PATTERN_MAXLIT')
NPAT = len(NAMES)
assert NPAT == 65 and len(FAMILY) == NPAT and len(SECTIONS) == NPAT, (NPAT, len(FAMILY), len(SECTIONS))

SEC_NAMES = ['INTRO', 'GROOVE', 'BREAK', 'BUILD', 'DROP', 'ANTI', 'FINALE']
def sec_label(mask):
    return '/'.join(SEC_NAMES[i] for i in range(7) if mask & (1 << i))

# representative section per pattern (first allowed, preferring DROP/BUILD)
def rep_section(pat):
    for pref in (4, 3, 1, 5, 2, 0, 6):  # DROP strength first, BUILD-only stays BUILD
        if SECTIONS[pat] & (1 << pref):
            return pref
    return 1

SEC_LIT = {0: 0.32, 1: 0.62, 2: 0.08, 3: 0.50, 4: 0.88, 5: 0.78, 6: 0.92}
ASPECT = 16 / 9
PI = math.pi

def aim(ox, oy, tx, ty):
    return math.atan2(ty - oy, (tx - ox) * ASPECT)

def beams(pat):
    """Mirror of computeTargets geometry. Returns list of
    (ox, oy, angle, length, alpha, colorSel) in NDC."""
    sec = rep_section(pat)
    drop = sec in (4, 6)
    build_prog = 0.7
    kick, snare, ph = 1.10, 0.5, 0.8  # drop-head hit
    bar_step, step_pos = 0, 1.15
    lit_frac = min(SEC_LIT[sec], MAXLIT[pat] * (1.30 if drop else 1.0))
    out = []
    for i in range(48):
        group = 0 if i < 20 else (1 if i < 40 else 2)
        gi = i if group == 0 else (i - 20 if group == 1 else i - 40)
        fx = -0.96 + 1.92 * gi / 19.0 if group != 2 else 0.0
        fy = -0.84 + 1.68 * (gi % 4) / 3.0 if group == 2 else 0.0
        side = 1.0 if (group == 2 and gi >= 4) else -1.0
        ox = fx if group != 2 else side * 1.02
        oy = -1.02 if group == 0 else (1.02 if group == 1 else fy)
        angle, length, alpha = PI / 2, 2.6, 1.0
        order = ((i * 17) % 48) / 48.0
        lit = 1.0 if order < lit_frac else 0.0
        if sec == 2:
            lit = 1.0 if (group == 0 and gi % 4 == 0) else 0.0

        if pat == 0:
            if group == 0:
                angle = PI/2 + math.sin(ph*0.5)*0.42 - fx*(0.16+0.16*0.8+0.16*kick)
            else: lit = 0
        elif pat == 1:
            if gi % 2 == 1 or group == 2: lit = 0
            if group == 0: angle = aim(ox, oy, -fx*0.92, 1.08)
            elif group == 1: angle = aim(ox, oy, -fx*0.92, -1.08)
        elif pat == 2:
            angle = aim(ox, oy, 0, 0.05)
            sgn = side if group == 2 else (1 if fx >= 0 else -1)
            angle += sgn * (1-(0.35+0.65*build_prog)) * 0.30
            length = 1.7 + 1.1*build_prog
        elif pat == 3:
            if group == 2:
                oy = fy + math.sin(ph*0.5 + (gi % 4)*0.55) * 0.10
                angle = 0 if side < 0 else PI
                lit = 1
            else: lit = 0
        elif pat == 4:
            lit = 1 if i % 3 == 0 else 0
            ang = ph*0.5 + i * 2*PI/48
            ox, oy = math.cos(ang)*0.40/ASPECT, 0.04 + math.sin(ang)*0.36
            angle, length = ang, 1.25 + 0.45*kick
        elif pat == 5:
            if group == 2: lit = 0
            if group == 0: angle = PI/2 + math.sin(ph + fx*1.6)*0.45
            else:
                angle = -PI/2 + math.sin(ph + fx*1.6 + PI)*0.45
                alpha = 0.45
        elif pat == 6:
            if i % 2 == 1: lit = 0
            ox, oy = 0, 0.02
            angle = ph*0.25 + i * 2*PI/48
            length = 0.85 + 1.35*build_prog + 0.35*kick
        elif pat == 7:
            if group == 2: lit = 0
            spread = 0.14 + 0.24*0.8
            if group == 0: angle = PI/2 + math.sin(ph)*0.62 - fx*spread
            else: angle = -PI/2 - math.sin(ph)*0.62 + fx*spread
        elif pat == 8:
            if group == 2 or abs(fx) < 0.22: lit = 0
            open_ = 0.08 + 0.34*kick + 0.25*(0.5+0.5*math.sin(ph))
            angle = (PI/2 - fx*open_) if group == 0 else (-PI/2 + fx*open_)
        elif pat == 9:
            if group == 2: lit = 0
            mine = (fx < 0) == (bar_step % 2 == 0)
            d = 1 if fx < 0 else -1
            if group == 0: angle = PI/2 + d*(0.55 if mine else 0.12) + fx*0.30
            else:
                angle = -PI/2 - d*(0.55 if mine else 0.12) + fx*0.30
                alpha = 0.55
            alpha *= 1.15 if mine else 0.35
        elif pat == 10:  # SAWTOOTH WALL
            if group == 2: lit = 0
            saw = ((fx+1)*1.5 - step_pos*0.25) % 1.0
            tilt = (math.floor(saw*4)/3 - 0.5) * 1.45
            if group == 0: angle = PI/2 + tilt
            else: angle, alpha = -PI/2 - tilt, 0.55
        elif pat == 11:
            if group == 2: lit = 0
            scan = math.sin(ph*0.5)*0.62
            if abs(fx - scan) > 0.42: lit = 0
            angle = PI/2 if group == 0 else -PI/2
            if group == 1: alpha = 0.5
        elif pat == 12:
            if group != 0: lit = 0
            angle = PI/2 + math.sin(ph + fx*4.2)*0.22
        elif pat == 13:
            if group != 0: lit = 0
            tri = 2*abs(2*((step_pos/4) % 1) - 1) - 1
            angle = aim(ox, oy, tri*0.85, 0.55 + 0.30*math.sin(ph))
        elif pat == 14:
            if group != 0: lit = 0
            apex = [-0.62, 0, 0.62][gi*3//20]
            angle = aim(ox, oy, apex, 0.82)
        elif pat == 15:
            if group == 0:
                angle = PI/2
                if gi % 3 != 0: lit = 0
            elif group == 1:
                angle = -PI/2
                if gi % 3 != 1: lit = 0
                alpha = 0.6
            else:
                angle = 0 if side < 0 else PI
                lit = 1 if gi % 4 in (0, 3) else 0
                alpha = 0.75
        elif pat == 16:
            lit = 1 if (group == 0 and 7 <= gi <= 12) else 0
            angle = PI/2 + math.sin(ph*0.5)*0.80 + (gi-9.5)*0.035
            alpha = 1.3
        elif pat == 17:
            if group == 2 or 6 <= gi <= 13: lit = 0
            tx = 0.98 if fx < 0 else -0.98
            if group == 0: angle = aim(ox, oy, tx, 1.08)
            elif group == 1: angle = aim(ox, oy, tx, -1.08)
        elif pat == 18:
            if group != 2: lit = 0
            row = gi % 4
            oy = -0.66 + row*0.44 + ((bar_step+row) % 4 - 1.5)*0.07
            angle = 0 if side < 0 else PI
            length = 1.15
            lit = 1 if group == 2 else 0
        elif pat == 19:
            if group == 2: lit = 0
            active = (gi//5) in (bar_step, (bar_step+1) % 4)
            angle = PI/2 if group == 0 else -PI/2
            if group == 1: alpha = 0.45
            alpha *= 1.20 if active else 0.22
            length *= 1.0 if active else 0.62
        elif pat == 20:
            if group == 2: lit = 0
            tilt = -0.90
            angle = (PI/2 if group == 0 else -PI/2) + tilt
            if group == 1: alpha = 0.55
            length *= 0.82 + 0.30*kick
        elif pat == 21:
            if group != 2: lit = 0
            mine = (side < 0) == (bar_step % 2 == 0)
            spread = 0.25 + 0.45*kick
            angle = (0 if side < 0 else PI) + fy*spread*(1 if side < 0 else -1)
            lit = 1 if group == 2 else 0
            alpha = 1.25 if mine else 0.45
        elif pat == 22:
            if group == 2: lit = 0
            spread = 0.18 + 0.22*0.8
            angle = (PI/2 - fx*spread) if group == 0 else (-PI/2 + fx*spread)
            length = 1.55 + 0.55*kick + 0.35*build_prog
        elif pat == 23:
            if group == 2: lit = 0
            climb = ((step_pos % 8) / 8.0)
            local = max(0.0, min(1.0, (fx+1)*0.5 - climb + 0.5))
            ang = -0.70 + 1.40 * math.floor(local*5)/5
            if group == 0: angle = PI/2 + ang
            else:
                angle = -PI/2 - ang
                alpha = 0.5
        elif pat == 24:
            if group == 2: lit = 0
            on = fx < 0 if bar_step == 0 else True
            angle = (PI/2 - fx*0.10) if group == 0 else (-PI/2 + fx*0.10)
            if group == 1: alpha = 0.6
            alpha *= (0.55 + 0.95*kick) if on else 0.05
        elif pat == 25:  # ZIPPER TEETH
            if group == 2: lit = 0
            bite = (1 if gi % 2 == 0 else -1) * (0.30 + 0.38*kick)
            if group == 0: angle = PI/2 + bite - fx*0.08
            else: angle, alpha = -PI/2 - bite + fx*0.08, 0.60
        elif pat == 26:  # DOMINO FALL
            if group == 2: lit = 0
            local = (step_pos*0.25 + (fx+1)*0.5) % 1.0
            tilt = -0.85 + 1.70 * (math.floor(local*4)/3)
            if group == 0: angle = PI/2 + tilt
            else: angle, alpha = -PI/2 + tilt, 0.45
        elif pat == 27:
            if group == 2: lit = 0
            angle = (PI/2 if group == 0 else -PI/2) + 0.62
            if group == 1: alpha = 0.65

        elif pat == 28:  # BOUNCE ARC
            if group != 0: lit = 0
            bt2 = (step_pos % 2) / 2
            angle = aim(ox, oy, -0.85 + 1.70*bt2, 0.05 + 2.6*bt2*(1-bt2))
        elif pat == 29:
            if group == 2 or abs(fx) < 0.10+0.28*kick: lit = 0
            sgn = -1 if fx < 0 else 1
            if group == 0: angle = aim(ox, oy, sgn*1.15, 0.95)
            else: angle, alpha = aim(ox, oy, sgn*1.15, -0.95), 0.6
        elif pat == 30:
            arm, along = i % 4, (i//4) % 6
            if along > 4: lit = 0
            base = math.floor(step_pos)*PI/4 + kick*0.16
            ang = base + arm*PI/2
            r = 0.14 + along*0.15
            ox, oy = math.cos(ang)*r/ASPECT, 0.02+math.sin(ang)*r
            angle, length = ang, 0.62+0.40*kick
        elif pat == 31:
            if group == 2: lit = 0
            inner = 5 <= gi <= 14
            spread = (0.10+0.12*kick) if inner else (0.55+0.45*(1-kick*0.5))
            sweep = math.sin(ph)*(0.18 if inner else -0.30)
            if group == 0: angle = PI/2 + sweep - fx*spread
            else: angle, alpha = -PI/2 - sweep + fx*spread, 0.55
            alpha *= 1.15 if inner else 0.85
        elif pat >= 32:
            p = pat
            if p <= 37:
                sub = p-32
                spread = 0.28+0.38*kick+0.07*sub
                sweep = math.sin(ph*(2 if sub % 2 else 1))*(0.22+0.08*sub)
                if sub == 0:
                    if group != 0 or gi % 3 == 2: lit = 0
                    angle = PI/2 + sweep - fx*spread + ((gi//3) % 3 - 1)*0.28
                elif sub == 1:
                    if group == 2: lit = 0
                    snap = 0.15+0.22*bar_step
                    if group == 0: angle = PI/2 - fx*(spread+snap)
                    else: angle, alpha = -PI/2 + fx*(spread+snap), 0.5
                elif sub == 2:
                    if group != 1: lit = 0
                    angle = -PI/2 + sweep + fx*spread
                elif sub == 3:
                    if group == 2: lit = 0
                    if group == 0: angle = PI/2 + sweep - fx*spread
                    else: angle, alpha = -PI/2 + sweep + fx*spread, 0.85
                elif sub == 4:
                    if group != 2: lit = 0
                    lit = 1 if group == 2 else 0
                    angle = (0 if side < 0 else PI) + fy*(0.55+0.55*kick)*(1 if side < 0 else -1)
                else:
                    if group == 2 or gi % 2 == 1: lit = 0
                    if group == 0: angle = PI/2 + math.sin(ph*2+fx*3)*0.55 - fx*spread
                    else: angle, alpha = -PI/2 - math.sin(ph*2+fx*3)*0.55 + fx*spread, 0.7
            elif p <= 42:
                sub = p-38
                if group == 2: lit = 0
                if sub in (0,2) and gi % 2 == 1: lit = 0
                ty = 0.35 if sub == 0 else (0.65 if sub == 1 else 0.85)
                shift = (0.45 if bar_step % 2 else -0.45) if sub == 2 else (-0.55 if sub == 3 else (0.55 if sub == 4 else 0))
                if sub == 1 and group != 0: lit = 0
                tx = -fx*0.95 + shift + math.sin(ph)*0.12
                if group == 0: angle = aim(ox, oy, tx, ty)
                elif group == 1:
                    angle = aim(ox, oy, tx, -ty); alpha = 0.35 if sub >= 3 else 0.8
            elif p <= 47:
                sub = p-43
                if sub == 0:
                    if group == 2: lit = 0
                    tilt = [-1.15, 0.85, -0.55, 1.20][0]
                    if group == 0: angle = PI/2 + tilt
                    else: angle, alpha = -PI/2 + tilt, 0.6
                elif sub == 1:
                    if group == 2: lit = 0
                    cg = gi*8//20
                    active = cg in (1, 5)
                    angle = PI/2 if group == 0 else -PI/2
                    if group == 1: alpha = 0.45
                    alpha *= 1.45 if active else 0.25
                    length *= 1.05 if active else 0.55
                elif sub == 2:
                    if group != 2: lit = 0
                    lit = 1 if group == 2 else 0
                    row = gi % 4
                    oy = -0.72 + row*0.48
                    angle = 0 if side < 0 else PI
                    length = 1.55+0.45*kick
                    alpha = 1.35 if (row+bar_step) % 2 == 0 else 0.25
                elif sub == 3:
                    if group == 2 or gi % 2 == 1: lit = 0
                    if group == 0: angle = PI/2+0.95
                    else: angle, alpha = -PI/2+0.95, 0.7
                else:
                    if group == 2 or abs(fx) < 0.05+0.35*kick: lit = 0
                    angle = (PI/2-fx*0.20) if group == 0 else (-PI/2+fx*0.20)
                    if group == 1: alpha = 0.55
            elif p <= 52:
                sub = p-48
                if group == 2: lit = 0
                u = (step_pos % 4)/4
                if sub == 0: center = -1.10+2.20*u
                elif sub == 1: center = 1.10-2.20*u
                elif sub == 2: center = (-1 if u < 0.5 else 1)*(1.10*(1-abs(u*2-1)))
                elif sub == 3: center = (-1 if u < 0.5 else 1)*(1.10*abs(u*2-1))
                else: center = math.sin(u*2*PI)*0.95
                d = fx-center
                win = math.exp(-d*d/(0.09 if sub == 4 else 0.04 if sub == 2 else 0.16 if sub == 3 else 0.10))
                if sub == 0 and group != 0: lit = 0
                if sub == 1 and group != 1: lit = 0
                fan_k = 0.05 if sub == 0 else 0.50 if sub == 3 else 0.45 if sub == 2 else 0.30
                angle = (PI/2-fx*fan_k) if group == 0 else (-PI/2+fx*fan_k)
                if group == 1: alpha = 1.0 if sub == 3 else 0.55
                if group == 0 and sub == 3: alpha = 0.45
                lit = 1 if win > 0.15 else 0
                alpha *= 0.25+1.65*win
            elif p <= 57:  # v9 replacements
                sub = p-53
                if sub == 0:  # SCISSORS PAIRS
                    if group == 2: lit = 0
                    blade = (1 if gi % 2 == 0 else -1) * (0.28 + 0.42*kick)
                    angle = PI/2 + blade if group == 0 else -PI/2 + blade
                    if group == 1: alpha = 0.70
                elif sub == 1:  # CROWN SPIKES
                    if group != 0: lit = 0
                    spike = min(4, gi//4)
                    hot = spike in (bar_step, bar_step+1)
                    angle = aim(ox, oy, -0.80 + spike*0.40, 1.05 if hot else 0.62)
                    alpha *= 1.30 if hot else 0.55
                elif sub == 2:  # WATERFALL CASCADE
                    if group != 1: lit = 0
                    step = (gi*7 + bar_step*3) % 10
                    angle = -PI/2 + 0.10*math.sin(ph + fx*2.0)
                    length = 0.65 + step*0.16 + 0.35*kick
                elif sub == 3:  # HOURGLASS WAIST
                    if group == 2 or gi % 2 == 1: lit = 0
                    wx = (1 if fx >= 0 else -1) * (0.04 + 0.10*kick)
                    angle = aim(ox, oy, wx, 0.02 if group == 0 else -0.02)
                    length *= 1.25
                else:  # BOWTIE SIDES
                    if group != 2: lit = 0
                    lit = 1 if group == 2 else 0
                    angle = aim(ox, oy, -side*1.05, -0.78 if fy >= 0 else 0.78)
                    length = 1.55 + 0.45*kick
            elif p <= 61:  # v9 replacements
                sub = p-58
                if sub == 0:  # ZIGZAG FENCE
                    if group == 2: lit = 0
                    zz = 0.72 if (gi//2 + bar_step) % 2 == 0 else -0.72
                    angle = PI/2 + zz if group == 0 else -PI/2 + zz
                    if group == 1: alpha = 0.55
                elif sub == 1:  # ARCH BRIDGE
                    if group == 2: lit = 0
                    lift = 0.72 + 0.28*kick
                    if group == 0: angle = aim(ox, oy, fx*0.45, lift - 0.68*fx*fx)
                    else: angle, alpha = aim(ox, oy, fx*0.45, -(lift - 0.68*fx*fx)), 0.40
                elif sub == 2:  # COMET TAILS
                    if group == 2 or gi % 2 == 1: lit = 0
                    tail = (gi//2 + bar_step*2) % 8
                    if group == 0: angle, oy = PI/2 + 0.95, -1.02 + tail*0.10
                    else: angle, alpha = -PI/2 + 0.95, 0.65
                    length = 0.45 + tail*0.13 + 0.30*kick
                else:  # EQ PULSE COLUMNS
                    if group == 2: lit = 0
                    h = 0.30 + 0.75*abs(math.sin(gi*2.3 + step_pos*PI/2)) + 0.35*kick
                    if group != 0: lit = 0
                    angle, length = PI/2 - fx*0.30, h*1.65
            else:
                sub = p-62
                if sub == 2:  # CROSSHATCH WEAVE
                    if group == 2: lit = 0
                    if group == 0 and gi % 2 == 1: lit = 0
                    if group == 1 and gi % 2 == 0: lit = 0
                    st = 0.16 if bar_step % 2 else -0.16
                    angle = PI/2 + 0.72 + st if group == 0 else -PI/2 - 0.72 + st
                else:
                    if group == 2 or abs(fx) < 0.14+0.22*kick: lit = 0
                    sgn = -1 if fx < 0 else 1
                    if sub == 0:
                        lit = 1 if group == 0 else 0
                        if abs(fx) < 0.14+0.22*kick: lit = 0
                        angle = aim(ox, oy, sgn*0.25, 1.10)
                    else:
                        lit = 1 if group == 1 else 0
                        if abs(fx) < 0.14+0.22*kick: lit = 0
                        angle = aim(ox, oy, sgn*0.25, -1.10)

        if lit <= 0 or alpha <= 0.03:
            continue
        rank = ((i * 13) % 48) / 48.0
        white_frac = 0.05 if drop else 0.0
        color = 0 if rank < 0.70 else (1 if rank < 0.70 + (1-0.70-white_frac) else 2)
        out.append((ox, oy, angle, length, min(alpha, 1.3), color))
    return out

COLORS = [(40, 255, 90), (0, 215, 255), (235, 255, 240)]

def render_tile(pat, w=480, h=270):
    img = Image.new('RGB', (w, h), (0, 0, 0))
    glow = Image.new('RGB', (w, h), (0, 0, 0))
    dg, d = ImageDraw.Draw(glow), ImageDraw.Draw(img)
    for ox, oy, angle, length, alpha, color in beams(pat):
        x0 = (ox * 0.5 + 0.5) * w
        y0 = (0.5 - oy * 0.5) * h
        ex = ox + math.cos(angle) * length / ASPECT
        ey = oy + math.sin(angle) * length
        x1 = (ex * 0.5 + 0.5) * w
        y1 = (0.5 - ey * 0.5) * h
        c = COLORS[color]
        a = min(alpha, 1.0)
        dg.line([x0, y0, x1, y1], fill=tuple(int(v * a * 0.50) for v in c), width=9)
        d.line([x0, y0, x1, y1], fill=tuple(min(255,int(v * a * 1.25)) for v in c), width=3)
    # additive-ish composite
    px_g, px = glow.load(), img.load()
    for y in range(h):
        for x in range(w):
            g, c = px_g[x, y], px[x, y]
            px[x, y] = tuple(min(255, g[k] + c[k]) for k in range(3))
    return img

def main():
    cols, rows = 8, 9  # 65 tiles
    tw, th, label_h = 400, 225, 42
    sheet = Image.new('RGB', (cols * tw, rows * (th + label_h)), (18, 18, 18))
    d = ImageDraw.Draw(sheet)
    try:
        font = ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf', 19)
        font_s = ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf', 15)
    except Exception:
        font = font_s = ImageFont.load_default()
    masks = []
    for pat in range(NPAT):
        tile = render_tile(pat, tw, th)
        cx, cy = (pat % cols) * tw, (pat // cols) * (th + label_h)
        sheet.paste(tile, (cx, cy))
        d.text((cx + 8, cy + th + 3), f'{pat} {NAMES[pat]}', fill=(255, 255, 255), font=font)
        d.text((cx + 8, cy + th + 21), sec_label(SECTIONS[pat]), fill=(150, 200, 255), font=font_s)
        small = tile.convert('L').resize((96, 54))
        masks.append([1 if v > 28 else 0 for v in small.getdata()])
        lit_n = len(beams(pat))
        print(f'{pat:2d} {NAMES[pat]:16s} fam={FAMILY[pat]:2d} lit={lit_n:2d} {sec_label(SECTIONS[pat])}')
    sheet.save('pattern-contact-sheet.png')
    print('saved pattern-contact-sheet.png', sheet.size)
    # pairwise similarity (mask IoU) - the "all look the same" check
    pairs = []
    for a in range(NPAT):
        for b in range(a + 1, NPAT):
            inter = sum(1 for x, y in zip(masks[a], masks[b]) if x and y)
            union = sum(1 for x, y in zip(masks[a], masks[b]) if x or y)
            pairs.append((inter / union if union else 0, a, b))
    pairs.sort(reverse=True)
    print('most similar pairs (IoU):')
    for iou, a, b in pairs[:8]:
        print(f'  {iou:.2f}  {a} {NAMES[a]}  vs  {b} {NAMES[b]}')
    cover = [sum(m) / len(m) for m in masks]
    print(f'screen coverage: min={min(cover):.2f} max={max(cover):.2f} '
          f'mean={sum(cover)/len(cover):.2f} (black space check)')

if __name__ == '__main__':
    main()
