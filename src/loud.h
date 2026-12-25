// Плавно — loudness measurement (ITU-R BS.1770 / EBU R128) for tracks the server sends no loudness data for
#pragma once

struct LoudBiquad { double b0, b1, b2, a1, a2; };
struct LoudMeter {
    LoudBiquad shelf, hp; double z[2][2][2]; // [channel][stage][delay]
    int sub_len, sub_n; double sub_acc; double last[4]; int nsub;
    Vec<float> blocks; // energy of every 400 ms block (75 % overlap)
    float peak; i64 frames; int rate;
};
static void loud_init(LoudMeter* m, int rate) {
    memset(m, 0, sizeof *m); m->rate = rate; m->sub_len = Max(1, rate / 10);
    double K = tan(3.14159265358979323846 * 1681.974450955533 / rate), Q = 0.7071752369554196;
    double Vh = pow(10.0, 3.999843853973347 / 20.0), Vb = pow(Vh, 0.4996667741545416), a0 = 1 + K / Q + K * K;
    m->shelf = { (Vh + Vb * K / Q + K * K) / a0, 2 * (K * K - Vh) / a0, (Vh - Vb * K / Q + K * K) / a0, 2 * (K * K - 1) / a0, (1 - K / Q + K * K) / a0 };
    K = tan(3.14159265358979323846 * 38.13547087602444 / rate); Q = 0.5003270373238773; a0 = 1 + K / Q + K * K;
    m->hp = { 1, -2, 1, 2 * (K * K - 1) / a0, (1 - K / Q + K * K) / a0 };
}
static inline double loud_bq(const LoudBiquad& f, double* z, double x) {
    double y = f.b0 * x + z[0];
    z[0] = f.b1 * x - f.a1 * y + z[1];
    z[1] = f.b2 * x - f.a2 * y;
    return y;
}
static void loud_feed(LoudMeter* m, const float* in, int n) { // interleaved stereo
    for (int i = 0; i < n; i++) {
        for (int c = 0; c < 2; c++) {
            float x = in[i * 2 + c], ax = fabsf(x); if (ax > m->peak) m->peak = ax;
            double y = loud_bq(m->hp, m->z[c][1], loud_bq(m->shelf, m->z[c][0], x));
            m->sub_acc += y * y;
        }
        m->frames++;
        if (++m->sub_n == m->sub_len) {
            m->last[m->nsub & 3] = m->sub_acc / m->sub_len; m->nsub++; m->sub_acc = 0; m->sub_n = 0;
            if (m->nsub >= 4) m->blocks.push((float)((m->last[0] + m->last[1] + m->last[2] + m->last[3]) / 4));
        }
    }
}
// integrated loudness with the absolute (-70) and relative (-10 LU) gates; false = only silence so far
static bool loud_result(const LoudMeter* m, float* lufs) {
    const double abs_gate = pow(10.0, (-70.0 + 0.691) / 10.0);
    double sum = 0; int n = 0;
    for (int i = 0; i < m->blocks.n; i++) if (m->blocks.d[i] > abs_gate) { sum += m->blocks.d[i]; n++; }
    if (!n) return false;
    double rel = sum / n * 0.1; sum = 0; n = 0;
    for (int i = 0; i < m->blocks.n; i++) if (m->blocks.d[i] > abs_gate && m->blocks.d[i] > rel) { sum += m->blocks.d[i]; n++; }
    if (!n) return false;
    *lufs = (float)(-0.691 + 10.0 * log10(sum / n));
    return true;
}
static void loud_free(LoudMeter* m) { m->blocks.free_(); }
// linear gain that brings a track to -14 LUFS without clipping (same rule as for the server's R128 data)
static float loud_gain(float lufs, float peak_db) {
    float gdb = Clamp(-14.f - lufs, -12.f, 6.f);
    if (gdb > 0) gdb = Min(gdb, Max(0.f, -1.f - peak_db));
    return powf(10.f, gdb / 20.f);
}

// ---- measured values are remembered, so the next play starts at the right level ----
struct LoudItem { char id[48]; float lufs, peak; };
static Vec<LoudItem> g_loud;
static SRWLOCK g_loud_lock = SRWLOCK_INIT;
static bool g_loud_loaded;
#define LOUD_MAX 4000
static void loud_path(wchar_t* p) { swprintf(p, MAX_PATH, L"%s\\loudness.txt", g_dir_app); }
static void loud_load_locked() {
    if (g_loud_loaded) return;
    g_loud_loaded = true;
    wchar_t p[MAX_PATH]; loud_path(p);
    FILE* f = _wfopen(p, L"rb"); if (!f) return;
    char line[128]; LoudItem it;
    while (fgets(line, sizeof line, f)) if (sscanf(line, "%47s %f %f", it.id, &it.lufs, &it.peak) == 3) g_loud.push(it);
    fclose(f);
}
static bool loud_lookup(const char* id, float* lufs, float* peak) {
    bool found = false;
    AcquireSRWLockExclusive(&g_loud_lock); loud_load_locked();
    for (int i = g_loud.n - 1; i >= 0; i--) if (!strcmp(g_loud[i].id, id)) { *lufs = g_loud[i].lufs; *peak = g_loud[i].peak; found = true; break; }
    ReleaseSRWLockExclusive(&g_loud_lock);
    return found;
}
static void loud_store(const char* id, float lufs, float peak) {
    AcquireSRWLockExclusive(&g_loud_lock); loud_load_locked();
    for (int i = 0; i < g_loud.n; i++) if (!strcmp(g_loud[i].id, id)) { g_loud.remove(i); break; }
    LoudItem it; scopy(it.id, sizeof it.id, id); it.lufs = lufs; it.peak = peak; g_loud.push(it);
    while (g_loud.n > LOUD_MAX) g_loud.remove(0);
    wchar_t p[MAX_PATH]; loud_path(p);
    FILE* f = _wfopen(p, L"wb");
    if (f) { for (int i = 0; i < g_loud.n; i++) fprintf(f, "%s %.2f %.2f\n", g_loud[i].id, g_loud[i].lufs, g_loud[i].peak); fclose(f); }
    ReleaseSRWLockExclusive(&g_loud_lock);
}
