// Plavno — stereo ten-band equalizer. No platform dependencies; shared with DSP tests.
// RBJ peaking filters, transposed direct form II, double-precision state.
#pragma once
#include <math.h>
#include <string.h>

static const int EQ_N = 10;
static const double EQ_PI = 3.14159265358979323846;
static const float eq_freq[EQ_N] = { 31.25f, 62.5f, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 };
struct EqParams {
    bool enabled, auto_level;
    float preamp, gain[EQ_N];
};
struct EqCoeff { double b0, b1, b2, a1, a2; };
static EqCoeff eq_coeff(double freq, double db, int rate) {
    // Keep high-frequency bands stable even on unusual / low-rate output devices.
    double f = freq < rate * 0.465 ? freq : rate * 0.465;
    double w = 2.0 * EQ_PI * f / rate, cs = cos(w), sn = sin(w);
    double A = pow(10.0, db / 40.0), alpha = sn / (2.0 * 1.4142135623730951);
    double a0 = 1.0 + alpha / A;
    return { (1.0 + alpha * A) / a0, -2.0 * cs / a0, (1.0 - alpha * A) / a0,
             -2.0 * cs / a0, (1.0 - alpha / A) / a0 };
}
static double eq_coeff_db(const EqCoeff& c, double freq, int rate) {
    double w = 2.0 * EQ_PI * freq / rate, c1 = cos(w), s1 = sin(w), c2 = cos(2*w), s2 = sin(2*w);
    double nr = c.b0 + c.b1*c1 + c.b2*c2, ni = -c.b1*s1 - c.b2*s2;
    double dr = 1.0 + c.a1*c1 + c.a2*c2, di = -c.a1*s1 - c.a2*s2;
    double v = (nr*nr + ni*ni) / (dr*dr + di*di + 1e-30);
    return 10.0 * log10(v > 1e-20 ? v : 1e-20);
}
static double eq_response_db(const EqParams& p, double f, int rate = 48000) {
    double db = 0;
    for (int b = 0; b < EQ_N; b++) db += eq_coeff_db(eq_coeff(eq_freq[b], p.gain[b], rate), f, rate);
    return db;
}
static float eq_trim_db(const EqParams& p, int rate = 48000) {
    if (!p.auto_level) return 0;
    EqCoeff c[EQ_N];
    for (int b = 0; b < EQ_N; b++) c[b] = eq_coeff(eq_freq[b], p.gain[b], rate);
    double peak = 0, end = rate * 0.475 < 20000 ? rate * 0.475 : 20000;
    // Account for overlap between adjacent bands, not just the largest slider.
    for (int i = 0; i < 160; i++) {
        double f = 20.0 * pow(end / 20.0, i / 159.0), v = 0;
        for (int b = 0; b < EQ_N; b++) v += eq_coeff_db(c[b], f, rate);
        if (v > peak) peak = v;
    }
    double trim = peak + p.preamp;
    return trim > 0.1 ? (float)(trim + 0.35) : 0.f;
}
static bool eq_same(const EqParams& a, const EqParams& b) {
    if (a.enabled != b.enabled || a.auto_level != b.auto_level || a.preamp != b.preamp) return false;
    for (int i = 0; i < EQ_N; i++) if (a.gain[i] != b.gain[i]) return false;
    return true;
}
struct EqDSP {
    EqParams target;
    EqCoeff c[EQ_N];
    double z1[EQ_N][2], z2[EQ_N][2];
    double db[EQ_N], pre, pre_target, wet;
    int rate; bool ready;
};
static void eq_process(EqDSP* e, const EqParams& p, float* stereo, int frames, int rate) {
    if (rate < 8000 || frames <= 0) return;
    if (!e->ready || e->rate != rate) {
        memset(e, 0, sizeof *e);
        e->rate = rate; e->ready = true; e->pre = e->pre_target = 1;
        for (int b = 0; b < EQ_N; b++) e->c[b] = eq_coeff(eq_freq[b], 0, rate);
        // Force configuration on first use, including when the saved preset is disabled.
        e->target.preamp = 10000;
    }
    if (!eq_same(e->target, p)) {
        e->target = p;
        e->pre_target = pow(10.0, (p.preamp - eq_trim_db(p, rate)) / 20.0);
    }
    if (!p.enabled && e->wet < 1e-6) {
        e->wet = 0;
        memset(e->z1, 0, sizeof e->z1); memset(e->z2, 0, sizeof e->z2);
        return; // true bit-identical bypass; no filters or allocations when off
    }
    double slew = 1.0 - exp(-1.0 / (0.035 * rate)), wet_target = p.enabled ? 1.0 : 0.0;
    for (int off = 0; off < frames; off += 64) {
        int n = frames - off < 64 ? frames - off : 64;
        double k = 1.0 - exp(-n / (0.035 * rate));
        EqCoeff dc[EQ_N], end[EQ_N];
        for (int b = 0; b < EQ_N; b++) {
            e->db[b] += (p.gain[b] - e->db[b]) * k;
            if (fabs(e->db[b] - p.gain[b]) < 0.0001) e->db[b] = p.gain[b];
            end[b] = eq_coeff(eq_freq[b], e->db[b], rate);
            dc[b] = { (end[b].b0-e->c[b].b0)/n, (end[b].b1-e->c[b].b1)/n,
                      (end[b].b2-e->c[b].b2)/n, (end[b].a1-e->c[b].a1)/n, (end[b].a2-e->c[b].a2)/n };
        }
        for (int i = off; i < off+n; i++) {
            e->pre += (e->pre_target - e->pre) * slew;
            e->wet += (wet_target - e->wet) * slew;
            for (int ch = 0; ch < 2; ch++) {
                double dry = stereo[2*i+ch], x = dry;
                for (int b = 0; b < EQ_N; b++) {
                    const EqCoeff& c = e->c[b];
                    double y = c.b0*x + e->z1[b][ch];
                    e->z1[b][ch] = c.b1*x - c.a1*y + e->z2[b][ch];
                    e->z2[b][ch] = c.b2*x - c.a2*y;
                    if (fabs(e->z1[b][ch]) < 1e-24) e->z1[b][ch] = 0;
                    if (fabs(e->z2[b][ch]) < 1e-24) e->z2[b][ch] = 0;
                    x = y;
                }
                stereo[2*i+ch] = (float)(dry + e->wet * (x*e->pre - dry));
            }
            for (int b = 0; b < EQ_N; b++) {
                e->c[b].b0 += dc[b].b0; e->c[b].b1 += dc[b].b1; e->c[b].b2 += dc[b].b2;
                e->c[b].a1 += dc[b].a1; e->c[b].a2 += dc[b].a2;
            }
        }
        for (int b = 0; b < EQ_N; b++) e->c[b] = end[b];
    }
}