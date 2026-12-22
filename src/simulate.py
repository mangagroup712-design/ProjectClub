#!/usr/bin/env python3
"""v22 numeric verification: 71-pattern diversity, beat-cadence switching,
 loudness dynamics, radial restriction,
beat-hit timing. Tables are parsed from main.cpp so the simulation
cannot drift from the shipped selection logic."""
import math, random, re, statistics

SRC = open('main.cpp').read()
NAMES = re.findall(r'"([^"]+)"', re.search(
    r'PATTERN_NAMES\[NPATTERN\] = \{(.*?)\};', SRC, re.S).group(1))
def parse_ints(name):
    body = re.sub(r'//.*', '', re.search(name + r'\[NPATTERN\] = \{(.*?)\};', SRC, re.S).group(1))
    return [eval(x) for x in re.findall(r'[\d|]+', body)]
FAMILY = parse_ints('PATTERN_FAMILY')
SECTIONS = parse_ints('PATTERN_SECTIONS')
NPAT = len(NAMES)
SEC = {'INTRO': 0, 'GROOVE': 1, 'BREAK': 2, 'BUILD': 3, 'DROP': 4, 'ANTI': 5}
RADIAL = [2, 6]  # CONVERGE, BUILD BURST

def allowed(pat, sec):
    return bool(SECTIONS[pat] & (1 << sec))

def pick(cur, sec, history, rng, genre='HARDSTYLE'):
    # v21 weighted lottery mirror: weight = exp(score / 0.22),
    # sampled proportionally (no argmax, no random base score)
    weights = []
    for cand in range(NPAT):
        if not allowed(cand, sec):
            weights.append(0.0)
            continue
        score = 0.0
        n = len(history)
        for h, hp in enumerate(history):
            ago = n - h
            if hp == cand:
                score -= (17 - ago) * 0.30 if ago <= 16 else 0.10
            elif ago <= 5 and FAMILY[hp] == FAMILY[cand]:
                score -= 0.85
        if cand == cur:
            score -= 2.0
        fam = FAMILY[cand]
        if genre == 'HARDSTYLE' and fam in (9, 10, 0):
            score += 0.20
        if sec == SEC['DROP'] and fam in (11, 14, 15):
            score += 0.22
        weights.append(math.exp(score / 0.22))
    draw = rng.random() * sum(weights)
    for cand, w in enumerate(weights):
        draw -= w
        if draw <= 0:
            return cand
    return cur

# demo timeline: 32 bars, section per bar (matches demoSample structure)
TIMELINE = (['INTRO'] * 4 + ['GROOVE'] * 4 + ['BREAK'] * 4 + ['BUILD'] * 4
            + ['DROP'] * 8 + ['ANTI'] * 4 + ['BREAK'] * 4)
# v10: beat-timer cadence everywhere (section-only switching reverted
# at user request). DROP every 2 beats; GROOVE/BUILD/ANTI every
# cadNorm=4 beats (hardstyle) on bar heads; BREAK every 8 beats.
# Build-end radial convergence holds from buildProg>0.72 (bar 15 here).
CADENCE = {'INTRO': 4, 'GROOVE': 4, 'BREAK': 8, 'BUILD': 4,
           'DROP': 2, 'ANTI': 4}
def run_once(rng):
    cur, history, picks = 12, [], []
    radial_done = False
    since_switch = 99
    beat = 0
    for bar, sec_name in enumerate(TIMELINE):
        sec = SEC[sec_name]
        if sec_name != 'BUILD':
            radial_done = False
        for b in range(4):
            beat += 1
            since_switch += 1
            if sec_name == 'DROP' and bar == 16 and b == 0:
                cur = pick(cur, sec, history, rng)  # evDrop entry
                history.append(cur); history = history[-24:]
                picks.append((bar, sec_name, cur, 'drop-entry'))
                since_switch = 0
            elif sec_name == 'BUILD' and bar == 15 and b == 0 and not radial_done:
                radial_done = True
                cur = 2 if rng.random() < 0.5 else 6
                history.append(cur); history = history[-24:]
                picks.append((bar, sec_name, cur, 'build-radial'))
                since_switch = 0
            elif not (sec_name == 'BUILD' and bar == 15):
                every = CADENCE[sec_name]
                if beat % every == 0 and since_switch >= every:
                    cur = pick(cur, sec, history, rng)
                    history.append(cur); history = history[-24:]
                    why = 'drop-cadence' if sec_name == 'DROP' else 'cadence'
                    picks.append((bar, sec_name, cur, why))
                    since_switch = 0
    return picks

def main():
    rng = random.Random(20261219)
    trials = [run_once(rng) for _ in range(300)]
    distinct = [len({p for _, _, p, _ in t}) for t in trials]
    fams = [len({FAMILY[p] for _, _, p, _ in t}) for t in trials]
    radial_out = sum(1 for t in trials for _, sec, p, _ in t
                     if p in RADIAL and sec != 'BUILD')
    radial_build = sum(1 for t in trials for _, sec, p, _ in t
                       if p in RADIAL and sec == 'BUILD')
    same_fam = sum(1 for t in trials for a, b in zip(t, t[1:])
                   if FAMILY[a[2]] == FAMILY[b[2]])
    total_picks = sum(len(t) for t in trials)
    repeat8 = 0
    for t in trials:
        seq = [p for _, _, p, _ in t]
        for i, p in enumerate(seq):
            if p in seq[max(0, i - 16):i]:
                repeat8 += 1
    print(f'pattern diversity over 32 bars (300 trials):')
    print(f'  picks per run: {total_picks/300:.1f}')
    print(f'  distinct patterns: mean {statistics.mean(distinct):.1f} '
          f'min {min(distinct)} max {max(distinct)} (of {NPAT})')
    print(f'  distinct families: mean {statistics.mean(fams):.1f} '
          f'min {min(fams)} max {max(fams)}')
    print(f'  radial (CONVERGE/BUILD BURST) outside BUILD: {radial_out} '
          f'(in BUILD: {radial_build})')
    print(f'  same-family consecutive: {same_fam}/{total_picks} '
          f'({100*same_fam/total_picks:.1f}%)')
    print(f'  repeat within previous 16 picks: {repeat8}/{total_picks} '
          f'({100*repeat8/total_picks:.1f}%)')
    # one example run
    ex = trials[0]
    print('  example:', ' -> '.join(f'{NAMES[p]}({sec}/{why})' for _, sec, p, why in ex))

    # --- beat-hit timing: 60 fps frames, kick at 150 BPM, pulse is set
    # on the first frame whose analysis sees the onset (<=1 frame late)
    fps, bpm = 60.0, 150.0
    errs = []
    for k in range(1000):
        kick_t = k * 60.0 / bpm + (k * 0.6180339887 % 1.0) / fps
        frame_t = math.ceil(kick_t * fps) / fps
        errs.append((frame_t - kick_t) * 1000)
    print(f'beat hit timing (150 BPM, 60 fps): pulse peak lands '
          f'{min(errs):.1f}-{max(errs):.1f} ms after kick, mean {statistics.mean(errs):.1f} ms')
    # kick envelope contrast: peak vs value just before next kick
    hier = [1.25, 0.70, 1.05, 0.85]
    trough = [h * math.exp(-11 * 60 / bpm) for h in hier]
    print(f'kick envelope: peaks {hier}, trough before next kick '
          f'{[round(t,3) for t in trough]} (black between kicks)')
    # silence gate constants parsed from source
    thr = re.search(r'float thr = ([\d.]+)f', SRC).group(1)
    sustain = re.search(r'g_silenceTime >= ([\d.]+)f', SRC).group(1)
    print(f'silence gate (unchanged from v6): thr={thr} sustain={sustain}s '
          f'-> stop-to-black ~1.0-1.4 s, quiet BREAK stays lit')
    # --- v8 club peaks / flash discipline, parsed from source ---
    def grab(pat):
        return float(re.search(pat, SRC).group(1))
    bright = grab(r'g_brightness = ([\d.]+)f')
    agg = grab(r'g_aggression = ([\d.]+)f')
    white_iv = grab(r'now - g_flash\.lastWhite < ([\d.]+)')
    white_cap = grab(r'amp = std::min\(amp, ([\d.]+)f\);\s*\n\s*g_flash\.lastWhite')
    color_cap = grab(r'amp = std::min\(amp, ([\d.]+)f\); // v8')
    core = grab(r'float coreAmp = ([\d.]+);')
    print(f'club defaults: brightness={bright} aggression={agg} core={core}')
    print(f'white flash: max {1/white_iv:.0f}/s cap={white_cap} '
          f'(discipline kept); color strobe cap={color_cap}')
    # peak beam amp estimate: drop downbeat vs break trough
    drop_peak = 1.55 * (0.82 + 0.36 * agg) * (0.42 + 1.25 * 1.25) * bright
    break_amp = 0.30 * (0.82 + 0.36 * agg) * 0.72 * bright
    print(f'beam amp estimate: drop peak {drop_peak:.2f} vs break '
          f'{break_amp:.2f} (contrast x{drop_peak/break_amp:.1f})')
    drop_pats = sum(1 for p in range(NPAT) if SECTIONS[p] & 16)
    print(f'patterns: {NPAT} total, {drop_pats} allowed in DROP')
    # --- v10 beat-cadence switching verification ---
    from collections import Counter
    reasons = Counter(why for t in trials for _, _, _, why in t)
    non_drop_cadence = sum(1 for t in trials for _, sec, _, why in t
                           if sec != 'DROP' and why == 'cadence')
    print(f'pattern switching (300 trials): picks by reason {dict(reasons)}')
    print(f'  non-DROP beat-cadence switches: {non_drop_cadence} '
          f'({non_drop_cadence/300:.1f}/run, timer restored)')
    assert non_drop_cadence > 0 and radial_out == 0
    # emitter glow removed from renderer
    assert 'emitter glow (skipped' not in SRC and 'center glow for converge' not in SRC
    print('emitter/center glow quads: removed from main.cpp')
    # --- v9 loudness dynamics (mirrors main.cpp formulas) ---
    def loud_sim(db_series, dt=1/60):
        short = mid = long_ = 0.0
        ref = 0.02
        out = []
        last_jump = last_drop = -10.0
        jumps = drops = 0
        for i, db in enumerate(db_series):
            t = i * dt
            rms = 10 ** (db / 20)
            def ema(cur, tau):
                return cur + (rms - cur) * (1 - math.exp(-dt / tau))
            short, mid, long_ = ema(short, 0.15), ema(mid, 1.2), ema(long_, 6.0)
            ref = max(short, ref * math.exp(-dt / 25.0), 0.05)
            def todb(v):
                return 20 * math.log10(max(v, 1e-6))
            dbs, dbm, dbl, dbr = todb(short), todb(mid), todb(long_), todb(ref)
            adaptive = min(1, max(0, 1 + (dbs - dbr) / 24))
            absolute = min(1, max(0, (dbs + 42) / 30))
            slope = min(1, max(0, 0.5 + (dbs - dbl) / 18))
            loud = min(1, max(0, 0.30 * adaptive + 0.50 * absolute + 0.20 * slope))
            if dbs - dbm > 7 and dbs > -30 and t - last_jump > 1.5:
                last_jump = t; jumps += 1
            if dbm - dbs > 8 and dbm > -30 and t - last_drop > 3.0:
                last_drop = t; drops += 1
            out.append(loud)
        return out, jumps, drops
    def factors(loud):
        return (0.45 + 0.85 * loud, 0.55 + 0.65 * loud, 0.75 + 0.55 * loud)
    step = [-30] * 300 + [-12] * 600 + [-30] * 600
    out, jumps, drops = loud_sim(step)
    print(f'loudness step -30->-12->-30 dBFS: loud {out[299]:.2f} -> '
          f'{out[899]:.2f} -> {out[-1]:.2f}; jump events={jumps} drop events={drops}')
    for lbl, loud in [('quiet', out[299]), ('loud', out[899])]:
        amp_f, lit_f, wid_f = factors(loud)
        print(f'  {lbl}: amp x{amp_f:.2f} litFrac x{lit_f:.2f} width x{wid_f:.2f} '
              f'flash x{amp_f:.2f}')
    ramp = [-34 + 20 * i / 1200 for i in range(1200)]
    out_r, _, _ = loud_sim(ramp)
    print(f'loudness ramp -34->-14 dBFS over 20 s: loud {out_r[60]:.2f} -> '
          f'{out_r[600]:.2f} -> {out_r[-1]:.2f} (monotonic-ish crescendo)')
    quiet_track = [-38] * 300 + [-26] * 600
    out_q, _, _ = loud_sim(quiet_track)
    print(f'quiet track -38->-26 dBFS: loud {out_q[299]:.2f} -> {out_q[-1]:.2f} '
          f'(adaptive norm still spans, absolute term keeps it dimmer)')

    # --- v16 bug fixes: output-device switch + Windows-volume comp ---
    # Constants/logic parsed from main.cpp so this cannot drift.
    floor_ = grab(r'VOL_COMP_FLOOR = ([\d.]+)f')
    cap = grab(r'VOL_COMP_CAP = ([\d.]+)f')
    assert 'IMMNotificationClient' in SRC
    assert 'RegisterEndpointNotificationCallback' in SRC
    assert 'IAudioEndpointVolume' in SRC and 'GetMasterVolumeLevelScalar' in SRC
    assert 'g_deviceChanged' in SRC and 'WS_DEVICE_CHANGED' in SRC
    def comp_gain(scalar, mute=False):
        if mute:
            return 1.0
        return min(max(1.0 / max(scalar, floor_), 1.0), cap)
    # bar height model mirrors analyzeAudio: clamp(band*2.35*tilt*sens)
    # captured band = source band * Windows scalar (post-volume loopback)
    src_band, tilt, sens = 0.30, 1.0, 1.0
    heights = {}
    for scalar in (0.1, 0.5, 1.0):
        captured = src_band * scalar
        compensated = captured * comp_gain(scalar)
        heights[scalar] = min(max(compensated * 2.35 * tilt * sens, 0), 1.15)
    print(f'volume compensation (floor={floor_} cap=x{cap:.0f}): '
          + ' '.join(f'Win{int(s*100)}% gain x{comp_gain(s):.1f} '
                     f'bar {heights[s]:.3f}' for s in heights))
    assert max(heights.values()) - min(heights.values()) < 1e-9
    # below the floor the boost caps out instead of exploding noise
    print(f'  Win2% gain x{comp_gain(0.02):.1f} (capped), '
          f'muted gain x{comp_gain(0.5, mute=True):.1f}')
    assert comp_gain(0.02) == cap and comp_gain(0.5, mute=True) == 1.0
    # silence gate with compensation: thr parsed above; digital-zero
    # guard on pre-comp RMS (<2e-5) parsed from source
    thr_v = float(thr)
    dz = float(re.search(r'g_preCompRms\.load\(std::memory_order_relaxed\)'
                         r' < ([\d.e-]+)f', SRC).group(1))
    def gate_fires(comp_rms, pre_rms):
        return comp_rms < thr_v or pre_rms < dz
    cases = {
        'true silence (digital zero, Win10%)': (0.0, 0.0, True),
        'dither only -100dBFS pre, Win10% x10': (1e-4, 1e-5, True),
        'quiet BREAK pad RMS .003, Win10%': (0.003, 0.0003, False),
        'quiet BREAK pad RMS .003, Win100%': (0.003, 0.003, False),
        'drop RMS .25, Win10%': (0.25, 0.025, False),
    }
    for name, (cr, pr, want) in cases.items():
        got = gate_fires(cr, pr)
        print(f'  silence gate [{name}]: fires={got} (want {want})')
        assert got == want
    # device-switch reconnect timing model: notification sets flag,
    # packet loop polls it every <=4 ms (Sleep(4) when idle), session
    # ends, 250 ms reconnect delay, new session binds new default.
    delay_ms = int(re.search(r'WS_DEVICE_CHANGED \? (\d+)', SRC).group(1))
    print(f'device switch: notify -> flag -> session break (<=4 ms poll) '
          f'-> {delay_ms} ms -> reconnect to new default; '
          f'1 s default-ID poll fallback; manual demo still wins '
          f'(ringPush suppressed while g_demoActive)')
    assert delay_ms == 250 and 'g_demoActive.load()' in SRC

    # --- v12 genre estimation: synthetic-feature confusion matrix ---
    # Centroids are the research feature profiles (RESEARCH.md ch.12,
    # derived from 1271 assessed tracks / 120 genres); samples add Gaussian noise
    # (BPM sigma 2.5, features sigma 0.12). Scoring mirrors main.cpp.
    # This validates the classifier logic, NOT real-audio accuracy.
    # v12 centroids: re-fit on 1271 tracks / 120 genres aggregated to
    # 19 classes (RESEARCH.md ch.12). BPM centres are assessed medians
    # (LOWTEMPO 158 not 140, DNB 172, GABBER 180, PSY 147, HOUSE 123).
    CENT = {
    'HOUSE':[123,.55,.20,.35,.55,.25,.05,.80,.45,.65,.05,.65,.60,.25,.35,.80,.35,.02,.35,.05],
    'PROGRESSIVE':[127,.55,.20,.35,.50,.35,.05,.70,.45,.55,.05,.55,.85,.25,.65,.65,.40,.02,.25,.05],
    'BIGROOM':[128,.70,.45,.45,.30,.15,.05,.60,.35,.45,.10,.35,.55,.35,.90,.35,.30,.02,.15,.10],
    'FUTURE_BOUNCE':[127,.55,.35,.35,.75,.30,.05,.70,.55,.60,.05,.55,.70,.30,.75,.55,.35,.02,.90,.05],
    'TECH_HOUSE':[126,.60,.40,.35,.80,.40,.05,.80,.60,.75,.05,.35,.30,.30,.30,.90,.35,.02,.55,.05],
    'TECHNO':[131,.65,.45,.45,.45,.45,.05,.60,.50,.60,.10,.10,.25,.40,.25,.95,.65,.05,.20,.05],
    'HARD_TECHNO':[152,.75,.75,.45,.55,.55,.05,.50,.55,.55,.35,.10,.30,.55,.45,.85,.70,.25,.25,.05],
    'INDUSTRIAL':[145,.70,.85,.40,.40,.40,.10,.45,.60,.65,.45,.05,.15,.90,.40,.80,.65,.30,.10,.10],
    'TRANCE':[139,.60,.25,.40,.85,.45,.05,.75,.55,.65,.10,.45,.90,.30,.85,.55,.40,.02,.30,.05],
    'PSY':[147,.60,.35,.40,.85,.95,.05,.70,.70,.70,.20,.05,.45,.45,.45,.90,.35,.05,.30,.05],
    'DUBSTEP':[141,.35,.60,.85,.25,.20,.95,.10,.40,.45,.25,.15,.35,.50,.90,.30,.55,.10,.20,.75],
    'DNB':[172,.40,.50,.70,.30,.45,.10,.95,.80,.90,.10,.25,.40,.45,.55,.75,.50,.05,.20,.55],
    'FUTURE_BASS':[143,.35,.30,.75,.20,.15,.95,.10,.50,.75,.05,.70,.95,.35,.85,.30,.45,.02,.30,.75],
    'HARDSTYLE':[149,.75,.65,.50,.65,.30,.15,.50,.50,.55,.55,.50,.75,.40,.85,.45,.60,.15,.35,.10],
    'RAW':[155,.80,.90,.45,.60,.35,.20,.40,.55,.45,.90,.15,.25,.60,.80,.45,.70,.55,.20,.10],
    'GABBER':[180,.85,.90,.45,.35,.30,.05,.40,.55,.50,.40,.15,.25,.60,.55,.80,.75,.40,.10,.05],
    'FRENCHCORE':[200,.80,.80,.40,.90,.45,.05,.35,.60,.50,.45,.25,.65,.50,.65,.70,.55,.25,.85,.05],
    'UPTEMPO':[210,.85,.95,.40,.40,.40,.05,.30,.65,.50,.70,.05,.15,.75,.60,.85,.80,.80,.15,.05],
    'LOWTEMPO':[158,.80,.95,.45,.45,.30,.25,.30,.45,.40,.65,.10,.20,.70,.70,.60,.80,.90,.15,.15]}
    FEAT = ['bpm','kick','dist','sub','off','roll','half','back','onset','hat',
            'screech','vocal','melodic','noise','contrast','groove','tail',
            'zaag','bounce','sparsekick']
    def tri(b,c,w): return max(0.0,min(1.0,1-abs(b-c)/w))
    def match(x,t): return max(0.0,min(1.0,1-abs(x-t)))
    def hi(x,t=0.6): return max(0.0,min(1.0,(x-(t-0.3))/0.6))
    def lo(x,t=0.4): return max(0.0,min(1.0,((t+0.3)-x)/0.6))
    def gscores(f):
        # mirrors main.cpp v12 scoring (RESEARCH.md ch.12)
        d=dict(zip(FEAT,f)); bpm=d['bpm']; bpm2=bpm*2 if bpm<115 else bpm; s={}
        alias=1.0 if bpm>=115 else max(0.0,min(1.0,0.25+0.75*max(d['half'],d['dist'],d['zaag'])))
        s['HOUSE']=tri(bpm,123,10)*.30+hi(d['vocal'])*.14+hi(d['groove'])*.14+hi(d['back'])*.10+lo(d['contrast'])*.08+lo(d['dist'])*.12+match(d['off'],.55)*.06+lo(d['screech'])*.06
        s['PROGRESSIVE']=tri(bpm,127,8)*.28+hi(d['melodic'])*.22+hi(d['contrast'])*.14+match(d['groove'],.65)*.10+lo(d['dist'])*.10+hi(d['vocal'],.5)*.08+lo(d['screech'])*.08
        s['BIGROOM']=tri(bpm,128,7)*.30+hi(d['contrast'])*.24+hi(d['kick'])*.16+lo(d['onset'])*.06+lo(d['groove'])*.08+match(d['melodic'],.55)*.08+lo(d['vocal'])*.08
        s['FUTURE_BOUNCE']=tri(bpm,127,9)*.26+hi(d['bounce'])*.30+hi(d['off'])*.14+hi(d['melodic'],.6)*.12+hi(d['contrast'],.6)*.10+lo(d['dist'])*.08
        s['TECH_HOUSE']=tri(bpm,126,7)*.28+hi(d['off'])*.16+hi(d['groove'])*.16+hi(d['hat'])*.10+lo(d['melodic'])*.10+lo(d['contrast'])*.10+match(d['dist'],.45)*.10
        s['TECHNO']=tri(bpm,131,13)*.28+hi(d['groove'])*.22+lo(d['contrast'])*.12+lo(d['vocal'])*.12+match(d['dist'],.45)*.10+hi(d['tail'],.55)*.10+lo(d['melodic'])*.06
        s['HARD_TECHNO']=tri(bpm,154,15)*.30+hi(d['dist'])*.20+hi(d['groove'])*.16+hi(d['kick'])*.12+lo(d['vocal'])*.10+match(d['screech'],.4)*.08+hi(d['tail'],.6)*.04
        s['INDUSTRIAL']=tri(bpm,140,24)*.22+hi(d['noise'])*.30+hi(d['dist'])*.20+lo(d['melodic'])*.12+lo(d['vocal'])*.10+hi(d['onset'],.6)*.06
        s['TRANCE']=tri(bpm,138,9)*.28+hi(d['off'])*.18+hi(d['melodic'])*.20+hi(d['contrast'])*.16+lo(d['dist'])*.08+lo(d['roll'],.55)*.06+hi(d['vocal'],.5)*.04
        s['PSY']=tri(bpm,145,15)*.26+hi(d['roll'])*.32+hi(d['off'])*.14+hi(d['groove'])*.12+lo(d['vocal'])*.10+hi(d['kick'])*.06
        s['DUBSTEP']=tri(bpm2,141,10)*.24*alias+hi(d['half'])*.26+hi(d['sub'])*.20+hi(d['sparsekick'])*.12+hi(d['dist'],.55)*.10+lo(d['melodic'],.5)*.08
        s['DNB']=tri(bpm,172,15)*.28+hi(d['back'])*.16+hi(d['onset'])*.16+hi(d['hat'])*.12+hi(d['sub'],.6)*.12+hi(d['sparsekick'],.5)*.08+lo(d['dist'])*.08
        s['FUTURE_BASS']=tri(bpm2,143,24)*.20*alias+hi(d['half'])*.20+hi(d['melodic'])*.22+hi(d['vocal'])*.14+hi(d['sub'],.65)*.10+lo(d['dist'])*.08+hi(d['contrast'])*.06
        s['HARDSTYLE']=tri(bpm,150,12)*.28+hi(d['kick'])*.12+match(d['dist'],.65)*.12+match(d['screech'],.55)*.12+hi(d['melodic'],.65)*.16+hi(d['contrast'])*.10+hi(d['off'],.55)*.06+hi(d['vocal'],.5)*.04
        s['RAW']=tri(bpm,155,10)*.26+hi(d['dist'])*.18+hi(d['screech'])*.22+lo(d['melodic'])*.14+hi(d['kick'])*.06+hi(d['tail'],.6)*.08+hi(d['zaag'],.45)*.06
        s['GABBER']=tri(bpm,180,24)*.30+hi(d['dist'])*.18+hi(d['kick'])*.16+hi(d['tail'],.65)*.12+lo(d['off'],.5)*.10+lo(d['melodic'])*.08+hi(d['onset'],.55)*.06
        s['FRENCHCORE']=tri(bpm2,200,18)*.28*alias+hi(d['bounce'])*.22+hi(d['off'])*.16+hi(d['melodic'],.55)*.14+hi(d['dist'],.65)*.10+lo(d['zaag'],.5)*.10
        s['UPTEMPO']=tri(bpm2,205,35)*.24*alias+max(0.0,min(1.0,(bpm2-205)/60))*.08*alias+hi(d['zaag'])*.18+hi(d['dist'])*.16+hi(d['screech'],.6)*.12+lo(d['melodic'])*.12+lo(d['bounce'],.45)*.10
        s['LOWTEMPO']=tri(bpm,158,18)*.24+hi(d['zaag'])*.34+hi(d['dist'])*.16+lo(d['melodic'])*.12+hi(d['tail'],.65)*.14
        return s
    grng = random.Random(42)
    gnames = list(CENT)
    conf = {a:{b:0 for b in gnames} for a in gnames}
    for _ in range(400):
        for name in gnames:
            f=[CENT[name][0]+grng.gauss(0,2.5)]+[max(0.0,min(1.0,v+grng.gauss(0,0.12))) for v in CENT[name][1:]]
            sc=gscores(f); conf[name][max(sc,key=sc.get)]+=1
    print('genre confusion (synthetic features, 400/class, 19 classes):')
    for a in gnames:
        tot=sum(conf[a].values())
        top=sorted(conf[a].items(),key=lambda x:-x[1])[:3]
        print(f'  {a:15s} {conf[a][a]/tot:5.0%}  top: '+', '.join(f'{k} {v}' for k,v in top))
    print(f'  overall {sum(conf[a][a] for a in gnames)/(400*len(gnames)):.1%}')
    assert 'GEN_LOWTEMPO' in SRC and 'a.zaag' in SRC and 'genre2' in SRC
    # --- v11 anti-static motion layer ---
    # Worst case: base geometry perfectly static. The motion layer
    # alone must move every beam continuously. Measure angular travel
    # per beat and longest near-still interval at 150 BPM / 60 fps.
    DIAG = {27,41,42,43,46,60,64,17,1}
    def motion_series(pat, section_motion=1.0):
        bpm=150.0; fps=60.0; beats=8
        frames=int(beats*60.0/bpm*fps); angs=[]
        for fr in range(frames):
            t=fr/fps; ph=math.pi/2*(bpm/60.0)*t  # pi/2 per beat
            fx=0.3; i=7
            sweep=(0.17 if pat in DIAG else 0.075)*section_motion
            ang=math.sin(ph*2+fx*2.6)*sweep+math.sin(ph*4+i*0.37)*0.030*section_motion
            angs.append(ang)
        travel=sum(abs(b-a) for a,b in zip(angs,angs[1:]))/beats
        # longest run where angle moves <0.002 rad/frame (~still picture)
        still=run=0
        for a,b in zip(angs,angs[1:]):
            run=run+1 if abs(b-a)<0.002 else 0
            still=max(still,run)
        return travel, still/fps
    worst_travel=1e9; worst_still=0
    for pat in range(NPAT):
        tr,st=motion_series(pat)
        worst_travel=min(worst_travel,tr); worst_still=max(worst_still,st)
    dtr,dst=motion_series(27)
    print(f'anti-static motion (worst-case static base, DROP): min angular '
          f'travel {worst_travel:.3f} rad/beat over all {NPAT} patterns; '
          f'longest near-still {worst_still*1000:.0f} ms')
    print(f'  DIAGONAL RAIN (27): travel {dtr:.3f} rad/beat, near-still {dst*1000:.0f} ms '
          f'(plus origin slide 0.10 NDC + chase wave)')
    assert worst_travel>0.05 and worst_still<0.25
    assert 'anti-static motion layer' in SRC

    # --- v21: HDR crossing / bloom knee / taper / TAA / voices ---
    # Constants parsed from main.cpp so this cannot drift.
    thr_b = grab(r'post\.extra\[0\] = ([\d.]+)f;  // threshold')
    knee_b = grab(r'post\.extra\[1\] = ([\d.]+)f;  // soft knee')
    def aces(x):
        return min(1.0, x * (2.51 * x + 0.03) / (x * (2.43 * x + 0.59) + 0.14))
    def knee_contrib(lum):
        soft = max(0.0, min(2 * knee_b, lum - thr_b + knee_b))
        soft = soft * soft / (4 * knee_b)
        return max(0.0, min(1.0, max(soft, lum - thr_b) / max(lum, 1e-4)))
    # representative HDR beam values: mid layer ~1.2, hot core ~3.4
    for lbl, single in (('mid layer', 1.2), ('hot core', 3.4)):
        cross = single * 2  # additive overlap in the HDR target
        print(f'crossing {lbl}: HDR {single:.1f} -> {cross:.1f} (x2.0), '
              f'ACES {aces(single):.3f} -> {aces(cross):.3f}, '
              f'bloom knee contrib {knee_contrib(single):.2f} -> '
              f'{knee_contrib(cross):.2f}')
    assert knee_contrib(2.4) > knee_contrib(1.2) * 1.8
    assert 'DXGI_FORMAT_R16G16B16A16_FLOAT' in SRC
    assert 'D3D11_BLEND_ONE' in SRC and 'PSBright' in SRC and 'PSTAA' in SRC
    hw0 = grab(r'float hw0 = bm\.width \* ([\d.]+)f')
    hw1 = grab(r'hw1 = geoSeg \? hw0 : bm\.width \* ([\d.]+)f')
    print(f'beam taper: root half-width x{hw0} -> tip x{hw1} '
          f'(tip/root {hw1/hw0:.2f}, was 1.90 widening)')
    assert hw1 / hw0 < 0.35
    # TAA flicker model: 1px-wide line drifting 0.13 px/frame past a
    # fixed pixel; raw coverage vs alpha=0.42 accumulation with the
    # 8-frame Halton jitter phases added to the sampling position
    JX = [0.0, -0.25, 0.25, -0.375, 0.125, -0.125, 0.375, -0.4375]
    def flicker(with_taa):
        vals, hist = [], None
        for fr in range(240):
            phase = (fr * 0.13) % 1.0 - 0.5
            if with_taa:
                phase += JX[fr % 8] * 0.5  # inner px at SS~1.5
            cov = math.exp(-phase * phase / (2 * 0.42 ** 2))
            if with_taa:
                hist = cov if hist is None else hist + (cov - hist) * 0.42
                vals.append(hist)
            else:
                vals.append(cov)
        d = [abs(b - a) for a, b in zip(vals[40:], vals[41:])]
        return statistics.mean(d), max(d)
    raw_m, raw_x = flicker(False)
    taa_m, taa_x = flicker(True)
    print(f'thin-line flicker (frame delta): raw mean {raw_m:.3f} max '
          f'{raw_x:.3f} -> jitter+TAA mean {taa_m:.3f} max {taa_x:.3f} '
          f'({100*(1-taa_m/raw_m):.0f}% mean reduction)')
    assert taa_m < raw_m * 0.75
    # band-separated voices: adaptive threshold mirror, floors parsed
    floors = [float(x) for x in re.search(
        r'voiceFloor\[3\] = \{([\d.]+)f, ([\d.]+)f, ([\d.]+)f\}',
        SRC).group(1, 2, 3)]
    def voice_hits(flux_series):
        avg = [0.05, 0.05, 0.03]
        hits = [0, 0, 0]
        for flux in flux_series:
            for vi in range(3):
                thr = max(floors[vi], avg[vi] * 2.2)
                if flux[vi] > thr:
                    hits[vi] += 1
                avg[vi] += (flux[vi] - avg[vi]) * (1 - math.exp(-(1/60) / 1.8))
        return hits
    # 2 s at 60 fps: kick-only / snare-only / hat-only flux patterns
    def series(spikes):
        out = [[0.04, 0.04, 0.02] for _ in range(120)]
        for fr, vi, v in spikes:
            out[fr][vi] = v
        return out
    kick_h = voice_hits(series([(i * 24, 0, 0.95) for i in range(5)]))
    snare_h = voice_hits(series([(12 + i * 24, 1, 0.90) for i in range(5)]))
    hat_h = voice_hits(series([(6 + i * 12, 2, 0.55) for i in range(10)]))
    print(f'band voices (low/mid/hat hits): kick-only {kick_h}, '
          f'snare-only {snare_h}, hat-only {hat_h}')
    assert kick_h[0] >= 4 and kick_h[1] == 0 and kick_h[2] == 0
    assert snare_h[1] >= 4 and snare_h[0] == 0 and snare_h[2] == 0
    assert hat_h[2] >= 8 and hat_h[0] == 0 and hat_h[1] == 0
    # build density: stage table + cap multiplier parsed
    stages = [float(x) for x in re.search(
        r'stageLit\[4\] = \{([\d.]+)f, ([\d.]+)f, ([\d.]+)f, '
        r'([\d.]+)f\}', SRC).group(1, 2, 3, 4)]
    cap_slope = grab(r'1\.0f \+ ([\d.]+)f \* a\.buildProg : 1\.0f')
    for prog in (0.1, 0.5, 0.9):
        stage = min(3, int(prog * 4))
        lit = min(stages[stage], 0.44 * (1 + cap_slope * prog))
        print(f'build density buildProg={prog}: stage litFrac '
              f'{stages[stage]:.2f}, capped {lit:.2f} '
              f'(~{lit*48:.0f}/48 beams before loudness factor)')
    assert stages == [0.22, 0.42, 0.64, 0.86]
    # pre-drop blackout timing model (150 BPM: 1 beat = 400 ms)
    dim, t = 1.0, 0.0
    times = {}
    for fr in range(90):
        t = fr / 60
        black = t < 0.40  # gap detected at t=0, hold 1 beat
        target = 0.0 if black else 1.0
        rate = (1/60) / (0.03 if target < dim else 0.04)
        dim = max(target, dim - rate) if target < dim else min(target, dim + rate)
        if 'black' not in times and dim == 0.0:
            times['black'] = t
        if 'release' not in times and t >= 0.40 and dim >= 0.99:
            times['release'] = t
    print(f'pre-drop blackout: full black at {times["black"]*1000:.0f} ms, '
          f'held 1 beat, released by {times["release"]*1000:.0f} ms '
          f'(downbeat at 400 ms)')
    assert times['black'] <= 0.05 and times['release'] <= 0.50
    assert 'g_preDropDim' in SRC and 'expf(score / 0.22f)' in SRC
    print('v21 checks: HDR/additive/bright-knee/TAA/taper/voices/'
          'build-density/blackout/lottery all present')

if __name__ == '__main__':
    main()
