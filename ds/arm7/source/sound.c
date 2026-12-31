// The GBA's four sound channels on the DS's: the squares on 8 and 9, the wave on 0, noise on 14 (or, with the
// short pattern, which the DS can't make, on 1 as a sample). The ARM9 copies the GBA's registers here once a
// frame; the envelopes, lengths and the sweep that the GBA's hardware does run here at 256 Hz.
#include <calico.h>
#include "shared.h"

#define R(reg) s_r[((reg) - 0x60) / 2]
static const volatile Shared* s_sh;
static u16 s_r[0x20];
static u32 s_seen;
static struct { u8 on, vol, env; u16 left; } s_ch[4];
static u16 s_freq; // of the first square, which can sweep
static u8 s_step, s_sweep;
static s8 s_wave[32] __attribute__((aligned(4))), s_short[128] __attribute__((aligned(4)));

static const u16 s_env[4] = { 0x62, 0x68, 0, 0x78 }, s_trig[4] = { 0x64, 0x6C, 0x74, 0x7C };

static void set(unsigned hw, unsigned n, unsigned timer, unsigned vol15, u32 format) {
    unsigned master = R(0x80), sides = master >> (8 + n); // bit 0 right, bit 4 left
    unsigned right = sides & 1 ? (master & 7) + 1 : 0, left = sides & 0x10 ? (master >> 4 & 7) + 1 : 0;
    unsigned vol = vol15 * (left + right) * 127 / (15 * 16);
    if (!s_ch[n].on || !vol) { REG_SOUNDxCNT(hw) = 0; return; }
    if (timer < 16) timer = 16;
    if (timer > 0xFFFF) timer = 0xFFFF;
    REG_SOUNDxTMR(hw) = -timer;
    u32 cnt = 1U << 31 | format | (right * 127 / (left + right)) << 16 | vol; // 0 left, 127 right
    if (REG_SOUNDxCNT(hw) != cnt) REG_SOUNDxCNT(hw) = cnt; // restarts only if it was off
}

static void trigger(int n) {
    unsigned env = n == 2 ? 0 : R(s_env[n]);
    s_ch[n].on = n == 2 ? R(0x70) >> 7 & 1 : (env & 0xF800) != 0; // no volume and not rising: the channel is off
    s_ch[n].vol = env >> 12;
    s_ch[n].env = env >> 8 & 7;
    if (!s_ch[n].left) s_ch[n].left = n == 2 ? 256 : 64;
    if (n == 0) s_freq = R(0x64) & 0x7FF, s_sweep = R(0x60) >> 4 & 7;
    if (n == 2) {
        for (int i = 0; i < 32; i++) {
            unsigned b = ((const u8*)&R(0x90))[i / 2];
            s_wave[i] = ((i & 1 ? b & 15 : b >> 4) * 2 - 15) * 8;
        }
        REG_SOUNDxCNT(0) = 0;
        REG_SOUNDxSAD(0) = (u32)s_wave;
        REG_SOUNDxPNT(0) = 0;
        REG_SOUNDxLEN(0) = sizeof s_wave / 4;
    }
}

static void tick(TickTask* t) {
    if (s_sh->sounds != s_seen) {
        s_seen = s_sh->sounds;
        for (int i = 0; i < 0x20; i++) s_r[i] = s_sh->sound[i];
        for (int n = 0; n < 4; n++) {
            unsigned len = n == 2 ? 256 - (R(0x72) & 0xFF) : 64 - (R(s_env[n]) & 0x3F);
            if (R(s_trig[n]) & 0x8000) s_ch[n].left = len, trigger(n);
            else if (n != 2 && !(R(s_env[n]) & 0xF800)) s_ch[n].on = 0;
        }
        if (!(R(0x70) & 0x80)) s_ch[2].on = 0;
        if (!(R(0x60) >> 4 & 7) || !(R(0x60) & 7)) s_freq = R(0x64) & 0x7FF;
    }
    s_step++;
    for (int n = 0; n < 4; n++) {
        if ((R(s_trig[n]) & 0x4000) && s_ch[n].left && !--s_ch[n].left) s_ch[n].on = 0;
        if (n == 2 || s_step & 3) continue; // the envelope: 64 Hz
        unsigned env = R(s_env[n]), pace = env >> 8 & 7;
        if (pace && s_ch[n].env && !--s_ch[n].env) {
            s_ch[n].env = pace;
            if (env & 0x800 ? s_ch[n].vol < 15 : s_ch[n].vol > 0) s_ch[n].vol += env & 0x800 ? 1 : -1;
        }
    }
    unsigned sweep = R(0x60);
    if (!(s_step & 1) && s_sweep && (sweep & 7) && !--s_sweep) { // 128 Hz
        s_sweep = sweep >> 4 & 7;
        int by = s_freq >> (sweep & 7), f = s_freq + (sweep & 8 ? -by : by);
        if (f > 0x7FF) s_ch[0].on = 0;
        else if (f >= 0) s_freq = f;
    }

    // A square's 8 steps last 16 * (2048 - f) of the DS's sound clock ticks each.
    static const u8 duty[4] = { 0, 1, 3, 5 };
    const u32 psg = 3U << 29, loop8 = 1U << 27;
    set(8, 0, 16 * (2048 - s_freq), s_ch[0].vol, psg | duty[R(0x62) >> 6 & 3] << 24);
    set(9, 1, 16 * (2048 - (R(0x6C) & 0x7FF)), s_ch[1].vol, psg | duty[R(0x68) >> 6 & 3] << 24);
    static const u8 level[4] = { 0, 15, 7, 4 };
    set(0, 2, 8 * (2048 - (R(0x74) & 0x7FF)), R(0x72) & 0x8000 ? 11 : level[R(0x72) >> 13 & 3], loop8);
    unsigned noise = R(0x7C), r = noise & 7, period = (r ? 32 * r : 16) << (noise >> 4 & 15); // 2^19 Hz / r / 2^(s+1)
    period *= 2;
    bool shrt = noise & 8;
    unsigned vol = s_ch[3].vol;
    set(14, 3, period, shrt ? 0 : vol, psg);
    set(1, 3, period, shrt ? vol : 0, loop8);
}

void soundPower(bool on) {
    if (on) {
        pmPowerOn(POWCNT_SOUND);
        pmSoundSetAmpPower(true);
        svcSoundBias(true, 0x80);
        REG_SOUNDCNT = 0x8000 | 127;
    } else {
        for (int i = 0; i < 16; i++) REG_SOUNDxCNT(i) = 0;
        pmSoundSetAmpPower(false);
    }
}

void soundInit(const volatile Shared* sh) {
    s_sh = sh;
    unsigned lfsr = 0x7F; // the GBA's 7-bit pattern, 127 steps; 128 with one repeated, for whole words
    for (int i = 0; i < 128; i++) {
        s_short[i] = lfsr & 1 ? 120 : -120;
        lfsr = lfsr & 1 ? lfsr >> 1 ^ 0x60 : lfsr >> 1;
    }
    for (int i = 0; i < 16; i++) REG_SOUNDxCNT(i) = 0;
    soundPower(true);
    REG_SOUNDxSAD(1) = (u32)s_short;
    REG_SOUNDxPNT(1) = 0;
    REG_SOUNDxLEN(1) = sizeof s_short / 4;
    static TickTask task;
    tickTaskStart(&task, tick, ticksFromHz(256), ticksFromHz(256));
}
