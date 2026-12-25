// Plavno — real-time spectrum analysis for the visuals (an AnalyserNode analogue).
// Runs entirely on the audio thread: the mixer pushes the post-EQ, pre-volume mono signal into a ring, and once per
// device period a 2048-point FFT (Hann window) analyses the samples that are leaving the speakers right now
// (the output latency is compensated). Bands are normalised against a slowly adapting ceiling, so quiet and loud
// masters move the picture alike; a bass onset detector produces a short beat pulse. The UI only copies a few floats
// through a seqlock — no locks, no allocations, no work on the main thread.
#pragma once
#define VIZ_FFT 2048
#define VIZ_RING 16384     // mono history: FFT window + the largest output latency we compensate
#define VIZ_BANDS 8        // octave bands 40 Hz .. 10 kHz (the fine ripple along the ribbons)
struct VizOut { float bass, mid, high, level, beat; float band[VIZ_BANDS]; u32 beats; };
struct Viz {
    float ring[VIZ_RING]; u64 wpos;
    float win[VIZ_FFT], re[VIZ_FFT], im[VIZ_FFT], cs[VIZ_FFT / 2], sn[VIZ_FFT / 2]; u16 rev[VIZ_FFT];
    bool ready; int rate;
    float ceil_db[4 + VIZ_BANDS]; float bass_slow, bass_prev; i64 since_beat; float beat; u32 beats;
    volatile LONG lat;          // frames between the mixer and the DAC (written by the device loop)
    i64 hop;                    // frames since the last FFT
    volatile LONG seq; VizOut out;
};
static Viz g_viz;
static void viz_init(int rate) {
    Viz* v = &g_viz;
    v->rate = rate > 0 ? rate : 48000;
    for (int i = 0; i < VIZ_FFT; i++) v->win[i] = 0.5f - 0.5f * cosf(2 * PI_F * i / (VIZ_FFT - 1));
    for (int i = 0; i < VIZ_FFT / 2; i++) { v->cs[i] = cosf(2 * PI_F * i / VIZ_FFT); v->sn[i] = -sinf(2 * PI_F * i / VIZ_FFT); }
    int bits = 0; while ((1 << bits) < VIZ_FFT) bits++;
    for (int i = 0; i < VIZ_FFT; i++) { int r = 0; for (int b = 0; b < bits; b++) if (i & (1 << b)) r |= 1 << (bits - 1 - b); v->rev[i] = (u16)r; }
    for (int i = 0; i < 4 + VIZ_BANDS; i++) v->ceil_db[i] = -30.f;
    v->ready = true;
}
// audio thread: one mono sample per frame (already scaled by the pause fade, not by the user volume)
static inline void viz_put(int i, float m) { g_viz.ring[(g_viz.wpos + (u64)i) & (VIZ_RING - 1)] = m; }
static void viz_fft(float* re, float* im) {
    Viz* v = &g_viz; const int N = VIZ_FFT;
    for (int i = 0; i < N; i++) { int j = v->rev[i]; if (j > i) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; } }
    for (int len = 2; len <= N; len <<= 1) {
        int half = len >> 1, step = N / len;
        for (int s = 0; s < N; s += len) for (int k = 0; k < half; k++) {
            float wr = v->cs[k * step], wi = v->sn[k * step];
            int a = s + k, b = a + half;
            float xr = re[b] * wr - im[b] * wi, xi = re[b] * wi + im[b] * wr;
            re[b] = re[a] - xr; im[b] = im[a] - xi; re[a] += xr; im[a] += xi;
        }
    }
}
// normalise a band power against its adaptive ceiling (fast attack, ~4 s release); range in dB below the ceiling
static float viz_norm(int slot, double pw, float range, float dt) {
    Viz* v = &g_viz;
    float db = 10.f * log10f((float)pw + 1e-12f);
    float c = v->ceil_db[slot];
    if (db > c) c += (db - c) * Min(1.f, dt / 0.05f); else c -= Min(c - db, dt * 3.0f); // 3 dB/s release
    c = Max(c, -46.f); v->ceil_db[slot] = c;
    return sat((db - (c - range)) / range);
}
static void viz_analyze(int n) {
    Viz* v = &g_viz;
    v->wpos += (u64)n;
    if (!v->ready) return;
    v->hop += n;
    if (v->hop < v->rate / 200) return; // at most ~200 analyses per second
    float dt = (float)v->hop / v->rate; v->hop = 0;
    const int N = VIZ_FFT;
    // the window is centred on the sample being heard right now (+ ~1 frame of display latency)
    i64 lat = (i64)v->lat - N / 2 - v->rate / 40; lat = Clamp<i64>(lat, 0, VIZ_RING - N - 1);
    if ((i64)v->wpos < N + lat) return;
    u64 end = v->wpos - (u64)lat;
    for (int i = 0; i < N; i++) { v->re[i] = v->ring[(end - N + (u64)i) & (VIZ_RING - 1)] * v->win[i]; v->im[i] = 0; }
    viz_fft(v->re, v->im);
    // band powers (normalised so that a full-scale sine is ~0 dB)
    const float hz = (float)v->rate / N, nk = 4.f / N;
    double pb = 0, pm = 0, ph = 0, pl = 0, ob[VIZ_BANDS] = { 0 };
    for (int k = 1; k < N / 2; k++) {
        float f = k * hz;
        if (f > 16000) break;
        float mr = v->re[k] * nk, mi = v->im[k] * nk; double p = (double)mr * mr + (double)mi * mi;
        pl += p;
        if (f >= 30 && f < 150) pb += p; else if (f >= 250 && f < 2000) pm += p; else if (f >= 2000 && f < 10000) ph += p;
        if (f >= 40) { int b = (int)floorf(log2f(f / 40.f)); if (b >= 0 && b < VIZ_BANDS) ob[b] += p; }
    }
    float bass = viz_norm(0, pb, 26.f, dt), mid = viz_norm(1, pm, 30.f, dt), high = viz_norm(2, ph, 30.f, dt), level = viz_norm(3, pl, 30.f, dt);
    float band[VIZ_BANDS]; for (int b = 0; b < VIZ_BANDS; b++) band[b] = viz_norm(4 + b, ob[b], 30.f, dt);
    // bass onsets: energy clearly above its recent average, at most ~4 per second
    float e = sqrtf((float)pb);
    v->bass_slow += (e - v->bass_slow) * Min(1.f, dt / 0.45f);
    v->since_beat += (i64)(dt * 1000);
    bool rising = e > v->bass_prev;
    if (rising && e > v->bass_slow * 1.32f && e > 0.004f && v->since_beat > 230) {
        float k = sat((e / Max(v->bass_slow, 1e-5f) - 1.f) * 1.6f);
        v->beat = Max(v->beat, 0.55f + 0.45f * k); v->beats++; v->since_beat = 0;
    }
    v->bass_prev = e;
    v->beat *= expf(-dt / 0.16f);
    // publish (seqlock: odd while writing)
    __atomic_add_fetch(&v->seq, 1, __ATOMIC_ACQ_REL);
    v->out.bass = bass; v->out.mid = mid; v->out.high = high; v->out.level = level; v->out.beat = v->beat; v->out.beats = v->beats;
    for (int b = 0; b < VIZ_BANDS; b++) v->out.band[b] = band[b];
    __atomic_add_fetch(&v->seq, 1, __ATOMIC_ACQ_REL);
}
// UI thread
static bool viz_read(VizOut* o) {
    for (int tries = 0; tries < 4; tries++) {
        LONG s0 = __atomic_load_n(&g_viz.seq, __ATOMIC_ACQUIRE);
        if (s0 & 1) continue;
        *o = g_viz.out;
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(&g_viz.seq, __ATOMIC_ACQUIRE) == s0) return true;
    }
    memset(o, 0, sizeof *o); return false;
}
// seconds between the mixer position and what is audible (lyrics sync)
static double viz_latency_sec() { return g_viz.rate > 0 ? (double)g_viz.lat / g_viz.rate : 0.0; }
// what the "My Wave" ribbons need for one frame (built on the UI thread from VizOut, see wave_drive)
struct WaveFx { float amp, thick, glow, rip, vib, beat, bright, bass, mid, high; float band[VIZ_BANDS]; };
