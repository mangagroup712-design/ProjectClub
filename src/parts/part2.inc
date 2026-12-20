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
static const int NPATTERN = 65; // v9: unified + replacement figures, still 65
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
    "SPLIT V DROP", "SPLIT INVERTED V", "CROSSHATCH WEAVE"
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
    L"CROSSHATCH WEAVE"
};
// family: 0 fan, 1 cross, 2 converge(radial), 3 sheet, 4 ring, 5 wave,
// 6 burst(radial), 7 grid/geo, 8 parallel, 9 oppose, 10 chase,
// 11 step/blink, 12 (unused), 13 diagonal, 14 split, 15 rotor
static const int PATTERN_FAMILY[NPATTERN] = {
    0,1,2,3,4,5,6,0,
    0,9,5,3,3,10,7,7,
    8,1,3,8,8,9,9,11,
    11,7,11,13,10,14,15,0,
    0,0,0,0,0,0,1,1,
    1,1,1,8,8,8,8,8,
    10,10,10,10,10,1,0,8,
    1,9,11,7,13,8,14,14,
    7,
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
    112,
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
    0.48f,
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
    0.95f,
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
    1.25f,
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
    0.92f,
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
            float wavePh = ph * 2.0f + (group == 2 ? fy * 2.2f : fx * 2.6f)
                         + (group == 1 ? (float)PI : 0.0f);
            T.angle += sinf(wavePh) * sweepAmp
                     + sinf(ph * 4.0f + i * 0.37f) * 0.030f * motion;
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
            T.angle += sgn * g_explode * 0.60f;
            T.len += g_explode * 1.0f;
            amp *= 1.0f + g_explode * 0.85f;
        }
        // Kick snap: beams jump open and lengthen on the hit, then
        // critically-damped springs settle them (quantized, not sway).
        if (g_pattern != 2 && g_pattern != 6) {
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
        if (group != 2 && chaseAmt > 0.0f) {
            float center = -1.05f + 2.10f * fmodf(stepPos, 4.0f) / 4.0f;
            float d = fx - center;
            amp *= 1.0f + chaseAmt * expf(-d * d / 0.10f);
        }
        // Y-bounce lands on the kick instead of free-running.
        float bounce = (drop ? 0.075f : (a.section == SEC_GROOVE ? 0.040f
                       : (a.state == ST_BUILD ? 0.018f + 0.036f * a.buildProg : 0.0f)))
                     * gp.bounce;
        if (group != 2) T.oy += (group == 0 ? 1.0f : -1.0f) * bounce * kick;
        if (group == 2) amp *= 0.35f + 1.55f * a.hatPulse; // hats tick the sides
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
        next = (g_pattern + 1) % NPATTERN; // GUI/key cycles through all 65 (manual = immediate)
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
    for (int i = 0; i < NBEAM; i++) {
        Beam& b = g_beams[i];
        BeamTarget& T = bt[i];
        b.ox = smoothDamp(b.ox, T.ox, b.ovx, glide, dt);
        b.oy = smoothDamp(b.oy, T.oy, b.ovy, glide, dt);
        b.angle = smoothDamp(b.angle, wrapAngleNear(T.angle, b.angle), b.angVel, glide, dt);
        b.len = smoothDamp(b.len, T.len, b.lenVel, 0.30f, dt);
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
    bool isLine = tRaw > 1.5;
    float t = isLine ? tRaw - 2.0 : tRaw;
    float v = i.uv.y;          // -1..1 across the quad
    float taper = isLine ? 1.0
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
    float along = isLine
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
