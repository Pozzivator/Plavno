// Plavno — song lyrics: model, parsers (Enhanced LRC, TTML, plain text), sources and cache.
//
//   own files  %APPDATA%\Plavno\lyrics\  "<Artist> - <Title>.ttml|.lrc|.txt"  or  "<trackId>.ttml|.lrc|.txt"
//   network    Yandex Music (synced LRC, then plain text), LRCLIB (synced / plain) as a fallback
//   cache      %LOCALAPPDATA%\Plavno\lyrics\<hash>.lyr ("nothing found" is remembered for a few days) + a small LRU in memory
#define LYR_SIGN_KEY "p93jhgh689SBReK6ghtw62"          // Yandex Music lyrics request signature (HMAC-SHA256)
#define LYR_CLIENT   "Plavno 2.6 (Windows music player)" // LRCLIB asks clients to introduce themselves
#define LYR_NEG_TTL  (3 * 86400)                       // s: how long "no lyrics anywhere" is trusted
#define LYR_POS_TTL  (21 * 86400)                      // s: found lyrics are re-checked after this (the old copy stays on failure)
#define LYR_GAP_MIN  4.5f                              // s: an instrumental pause this long shows the "• • •" breather

enum { LY_NONE, LY_PLAIN, LY_LINE, LY_WORD };          // what the text knows about time
enum { LS_NONE, LS_LOCAL, LS_YANDEX, LS_LRCLIB };      // where it came from

struct LySeg { float t0, t1; int c0, c1; };           // a word / syllable: time span + characters [c0, c1) of its line
struct LyLine { float t0, t1; wchar_t* s; int len; int seg0, nseg; bool gap; wchar_t* tr; int tr_len; };
struct Lyrics {
    int kind, src; bool instrumental, neterr; // neterr: nothing found because the network failed (worth retrying)
    bool tr_done, tr_tried, tr_foreign, tr_neterr;
    Vec<LyLine> lines; Vec<LySeg> segs;
    wchar_t* credits;
    char id[48];
};
static void ly_free(Lyrics* L) {
    if (!L) return;
    for (int i = 0; i < L->lines.n; i++) { free(L->lines[i].s); free(L->lines[i].tr); }
    L->lines.free_(); L->segs.free_(); free(L->credits); free(L);
}
static void ly_clear(Lyrics* L) { for (int i = 0; i < L->lines.n; i++) { free(L->lines[i].s); free(L->lines[i].tr); } L->lines.clear(); L->segs.clear(); L->tr_done = L->tr_tried = L->tr_foreign = L->tr_neterr = false; }

// ---------------- text decoding: UTF-8 / UTF-16 (BOM) / legacy Windows-1251 .lrc files ----------------
static const u16 g_cp1251_hi[64] = {
    0x0402,0x0403,0x201A,0x0453,0x201E,0x2026,0x2020,0x2021,0x20AC,0x2030,0x0409,0x2039,0x040A,0x040C,0x040B,0x040F,
    0x0452,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,0x0020,0x2122,0x0459,0x203A,0x045A,0x045C,0x045B,0x045F,
    0x00A0,0x040E,0x045E,0x0408,0x00A4,0x0490,0x00A6,0x00A7,0x0401,0x00A9,0x0404,0x00AB,0x00AC,0x00AD,0x00AE,0x0407,
    0x00B0,0x00B1,0x0406,0x0456,0x0491,0x00B5,0x00B6,0x00B7,0x0451,0x2116,0x0454,0x00BB,0x0458,0x0405,0x0455,0x0457 };
static bool ly_utf8_ok(const u8* p, size_t n) {
    for (size_t i = 0; i < n;) {
        u8 c = p[i];
        if (c < 0x80) { i++; continue; }
        int k = (c >= 0xC2 && c < 0xE0) ? 1 : (c >= 0xE0 && c < 0xF0) ? 2 : (c >= 0xF0 && c < 0xF5) ? 3 : -1;
        if (k < 0 || i + (size_t)k >= n) return false;
        for (int j = 1; j <= k; j++) if ((p[i + j] & 0xC0) != 0x80) return false;
        i += k + 1;
    }
    return true;
}
static wchar_t* ly_decode(const u8* p, size_t n, int* outn) {
    wchar_t* w = (wchar_t*)xmalloc((n + 2) * sizeof(wchar_t)); int k = 0;
    if (n >= 2 && ((p[0] == 0xFF && p[1] == 0xFE) || (p[0] == 0xFE && p[1] == 0xFF))) {
        bool be = p[0] == 0xFE;
        for (size_t i = 2; i + 1 < n; i += 2) w[k++] = (wchar_t)(be ? (p[i] << 8 | p[i + 1]) : (p[i + 1] << 8 | p[i]));
    } else {
        if (n >= 3 && p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) { p += 3; n -= 3; }
        if (ly_utf8_ok(p, n)) {
            for (size_t i = 0; i < n;) {
                u32 c = p[i];
                if (c < 0x80) i++;
                else if (c < 0xE0) { c = (c & 0x1F) << 6 | (p[i + 1] & 0x3F); i += 2; }
                else if (c < 0xF0) { c = (c & 0x0F) << 12 | (p[i + 1] & 0x3F) << 6 | (p[i + 2] & 0x3F); i += 3; }
                else { c = (c & 0x07) << 18 | (p[i + 1] & 0x3F) << 12 | (p[i + 2] & 0x3F) << 6 | (p[i + 3] & 0x3F); i += 4; }
                if (c >= 0x10000) { c -= 0x10000; w[k++] = (wchar_t)(0xD800 + (c >> 10)); w[k++] = (wchar_t)(0xDC00 + (c & 0x3FF)); }
                else w[k++] = (wchar_t)c;
            }
        } else for (size_t i = 0; i < n; i++) { u8 c = p[i]; w[k++] = (wchar_t)(c < 0x80 ? c : c >= 0xC0 ? 0x0410 + (c - 0xC0) : g_cp1251_hi[c - 0x80]); }
    }
    for (int i = 0; i < k; i++) if (!w[i]) w[i] = ' ';
    w[k] = 0; *outn = k; return w;
}
static inline bool ly_sp(wchar_t c) { return c == ' ' || c == '\t' || c == '\r' || c == 0xA0 || c == 0x3000 || c == 0xFEFF || c == 0x200B; }
static inline bool ly_dig(wchar_t c) { return c >= '0' && c <= '9'; }
static bool ly_blank(const wchar_t* s, int n) { // empty or just a note symbol: an instrumental pause
    for (int i = 0; i < n; i++) { wchar_t c = s[i]; if (!ly_sp(c) && c != 0x266A && c != 0x266B && c != 0x266C && c != 0x2669 && c != '-' && c != 0x2026) return false; }
    return true;
}

// ---------------- building ----------------
static void ly_add(Lyrics* L, double t0, double t1, const wchar_t* s, int n, const LySeg* sg, int ns, double shift) {
    int a = 0, b = n;
    while (a < b && ly_sp(s[a])) a++;
    while (b > a && ly_sp(s[b - 1])) b--;
    LyLine ln; memset(&ln, 0, sizeof ln);
    ln.t0 = (float)t0; ln.t1 = (float)t1; ln.gap = t0 >= 0 && ly_blank(s + a, b - a);
    if (ln.gap) a = b;
    ln.len = b - a; ln.s = (wchar_t*)xmalloc(((size_t)ln.len + 1) * sizeof(wchar_t));
    if (ln.len) memcpy(ln.s, s + a, (size_t)ln.len * sizeof(wchar_t));
    ln.s[ln.len] = 0;
    ln.seg0 = L->segs.n;
    for (int i = 0; i < ns && !ln.gap; i++) {
        LySeg q = sg[i];
        q.c0 = Clamp(q.c0 - a, 0, ln.len); q.c1 = Clamp(q.c1 - a, 0, ln.len);
        while (q.c0 < q.c1 && ly_sp(ln.s[q.c0])) q.c0++;
        while (q.c1 > q.c0 && ly_sp(ln.s[q.c1 - 1])) q.c1--; // the space after a word is not sung
        if (q.c1 <= q.c0) continue;
        q.t0 += (float)shift; if (q.t1 >= 0) q.t1 += (float)shift;
        L->segs.push(q);
    }
    ln.nseg = L->segs.n - ln.seg0;
    L->lines.push(ln);
}
static void ly_sort(Lyrics* L) { // stable: equal stamps keep file order
    for (int i = 1; i < L->lines.n; i++) {
        LyLine x = L->lines[i]; int j = i - 1;
        while (j >= 0 && L->lines[j].t0 > x.t0) { L->lines[j + 1] = L->lines[j]; j--; }
        L->lines[j + 1] = x;
    }
}
static LyLine ly_gapline(float t0, float t1) { LyLine g; memset(&g, 0, sizeof g); g.t0 = t0; g.t1 = t1; g.gap = true; g.s = (wchar_t*)xcalloc(sizeof(wchar_t)); g.seg0 = 0; return g; }
// times, pauses and the kind of sync once all lines are in
static void ly_finalize(Lyrics* L, bool explicit_end) {
    bool timed = false;
    for (int i = 0; i < L->lines.n; i++) if (L->lines[i].t0 >= 0) { timed = true; break; }
    if (!timed) {
        // plain text: no blank runs, nothing blank at the ends
        Vec<LyLine> o = {};
        for (int i = 0; i < L->lines.n; i++) {
            LyLine& l = L->lines[i];
            bool empty = l.len == 0;
            if (empty && (!o.n || o[o.n - 1].len == 0)) { free(l.s); continue; }
            l.gap = false; l.nseg = 0; o.push(l);
        }
        while (o.n && o[o.n - 1].len == 0) { free(o[o.n - 1].s); o.n--; }
        L->lines.free_(); L->lines = o; L->segs.clear();
        L->kind = L->lines.n ? LY_PLAIN : LY_NONE;
        return;
    }
    // drop untimed leftovers, sort
    { int k = 0; for (int i = 0; i < L->lines.n; i++) { if (L->lines[i].t0 >= 0) L->lines[k++] = L->lines[i]; else free(L->lines[i].s); } L->lines.n = k; }
    ly_sort(L);
    int n = L->lines.n;
    for (int i = 0; i < n; i++) {
        LyLine& l = L->lines[i];
        float next = i + 1 < n ? L->lines[i + 1].t0 : l.t0 + 6.f;
        if (!explicit_end || l.t1 <= l.t0) l.t1 = Max(l.t0 + 0.05f, next);
        // words: open ends get the next word's start, the last one a believable length
        LySeg* sg = L->segs.d + l.seg0;
        for (int k = 0; k < l.nseg; k++) {
            if (sg[k].t1 < 0) {
                if (k + 1 < l.nseg) sg[k].t1 = sg[k + 1].t0;
                else {
                    float avg = l.nseg > 1 ? (sg[k].t0 - sg[0].t0) / (l.nseg - 1) : 0.6f;
                    sg[k].t1 = Min(Max(l.t1, sg[k].t0 + 0.2f), sg[k].t0 + Clamp(avg * 1.5f, 0.3f, 1.8f));
                }
            }
            if (sg[k].t1 < sg[k].t0 + 0.04f) sg[k].t1 = sg[k].t0 + 0.04f;
        }
    }
    // pauses: explicit empty lines that are long enough become breathers, short ones only end the previous line
    Vec<LyLine> o = {};
    for (int i = 0; i < n; i++) {
        LyLine l = L->lines[i];
        if (l.gap) {
            float end = i + 1 < n ? L->lines[i + 1].t0 : l.t1;
            if (i + 1 >= n || end - l.t0 < LYR_GAP_MIN || (o.n && o[o.n - 1].gap)) { free(l.s); continue; }
            l.t1 = end;
        }
        o.push(l);
    }
    L->lines.free_(); L->lines = o; n = L->lines.n;
    // silent stretches without an explicit empty line: a line ends with its last word (or a guess) and a breather follows
    for (int i = 0; i + 1 < L->lines.n; i++) {
        LyLine& l = L->lines[i];
        if (l.gap || L->lines[i + 1].gap) continue;
        float nx = L->lines[i + 1].t0, end;
        if (l.nseg) end = L->segs[l.seg0 + l.nseg - 1].t1 + 0.4f;
        else if (explicit_end) end = l.t1;
        else { int words = 1; for (int k = 0; k < l.len; k++) if (l.s[k] == ' ') words++; end = l.t0 + Clamp(0.42f * words + 1.4f, 2.5f, 8.f); if (nx - l.t0 < 14.f) end = nx; }
        if (nx - end >= LYR_GAP_MIN + 1.f) { l.t1 = end; L->lines.insert(i + 1, ly_gapline(end, nx)); i++; }
        else if (!explicit_end) l.t1 = nx;
    }
    // intro
    if (L->lines.n && !L->lines[0].gap && L->lines[0].t0 >= LYR_GAP_MIN) L->lines.insert(0, ly_gapline(0.f, L->lines[0].t0));
    bool words = false;
    for (int i = 0; i < L->lines.n; i++) if (L->lines[i].nseg) { words = true; break; }
    L->kind = !L->lines.n ? LY_NONE : words ? LY_WORD : LY_LINE;
}

// ---------------- LRC (incl. Enhanced/A2 word stamps <mm:ss.xx> and inline [mm:ss.xx]) ----------------
// [mm:ss] [mm:ss.x] [mm:ss.xx] [mm:ss.xxx] [mm:ss:xx]  (hh:mm:ss.xx tolerated)
static bool ly_lrc_time(const wchar_t* s, const wchar_t* e, double* out) {
    while (s < e && ly_sp(*s)) s++;
    while (e > s && ly_sp(e[-1])) e--;
    double g[3] = { 0, 0, 0 }, frac = 0; int ng = 0, lastd = 0; bool hasfrac = false;
    while (s < e) {
        if (!ly_dig(*s) || ng == 3) return false;
        double v = 0; int nd = 0;
        while (s < e && ly_dig(*s) && nd < 6) { v = v * 10 + (*s - '0'); s++; nd++; }
        g[ng++] = v; lastd = nd;
        if (s == e) break;
        if (*s == ':') { s++; if (s == e) return false; continue; }
        if (*s == '.' || *s == ',') {
            s++; double sc = 0.1; int fd = 0;
            while (s < e && ly_dig(*s)) { if (fd < 4) frac += (*s - '0') * sc; sc *= 0.1; s++; fd++; }
            if (!fd || s != e) return false;
            hasfrac = true; break;
        }
        return false;
    }
    if (ng < 2) return false;
    double t;
    if (ng == 2) t = g[0] * 60 + g[1] + frac;
    else if (hasfrac) t = g[0] * 3600 + g[1] * 60 + g[2] + frac;
    else t = g[0] * 60 + g[1] + g[2] / (lastd >= 3 ? 1000.0 : lastd == 2 ? 100.0 : 10.0);
    *out = t; return true;
}
static void ly_parse_plain(Lyrics* L, const wchar_t* w, int n) {
    const wchar_t* p = w; const wchar_t* end = w + n;
    while (p < end) {
        const wchar_t* le = p; while (le < end && *le != '\n') le++;
        const wchar_t* q = p; while (q < le && ly_sp(*q)) q++;
        // a stray metadata tag ("[ar: ...]") is not part of the song
        bool meta = false;
        if (q < le && *q == '[') { const wchar_t* c = q; while (c < le && *c != ']') c++; if (c < le) { const wchar_t* z = c + 1; while (z < le && ly_sp(*z)) z++; meta = z == le; } }
        if (!meta) ly_add(L, -1, -1, p, (int)(le - p), 0, 0, 0);
        p = le + 1;
    }
    ly_finalize(L, false);
}
static void ly_parse_lrc(Lyrics* L, const wchar_t* w, int n) {
    double offset = 0; int timed = 0;
    Vec<wchar_t> buf = {}; Vec<LySeg> ls = {}; Vec<double> times = {};
    const wchar_t* p = w; const wchar_t* end = w + n;
    while (p < end) {
        const wchar_t* le = p; while (le < end && *le != '\n') le++;
        const wchar_t* q = p;
        times.clear();
        for (;;) { // leading tags
            while (q < le && ly_sp(*q)) q++;
            if (q >= le || *q != '[') break;
            const wchar_t* c = q + 1; while (c < le && *c != ']') c++;
            if (c >= le) break;
            double t;
            if (ly_lrc_time(q + 1, c, &t)) { times.push(t); q = c + 1; continue; }
            if (times.n) break; // "[00:10.00][chorus]" -> text
            if (c - q > 8 && !_wcsnicmp(q + 1, L"offset:", 7)) { wchar_t tmp[32]; int k = 0; for (const wchar_t* z = q + 8; z < c && k < 31; z++) if (!ly_sp(*z)) tmp[k++] = *z; tmp[k] = 0; offset = wcstod(tmp, 0) / 1000.0; }
            q = c + 1;
        }
        if (!times.n) { p = le + 1; continue; }
        buf.clear(); ls.clear();
        int open = -1;
        while (q < le) {
            wchar_t c = *q;
            if (c == '<' || c == '[') {
                wchar_t cl = c == '<' ? '>' : ']';
                const wchar_t* e2 = q + 1; while (e2 < le && *e2 != cl && e2 - q < 20) e2++;
                double t;
                if (e2 < le && *e2 == cl && ly_lrc_time(q + 1, e2, &t)) {
                    if (open >= 0) { ls[open].c1 = buf.n; ls[open].t1 = (float)t; }
                    else if (!ly_blank(buf.d, buf.n)) { LySeg s0 = { (float)times[0], (float)t, 0, buf.n }; ls.push(s0); }
                    LySeg sg = { (float)t, -1.f, buf.n, buf.n }; ls.push(sg); open = ls.n - 1;
                    q = e2 + 1; continue;
                }
            }
            buf.push(c == '\t' ? (wchar_t)' ' : c); q++;
        }
        if (open >= 0) ls[open].c1 = buf.n;
        // pure end stamps and blank pieces are not words
        { int k = 0; for (int i = 0; i < ls.n; i++) if (ls[i].c1 > ls[i].c0 && !ly_blank(buf.d + ls[i].c0, ls[i].c1 - ls[i].c0)) ls[k++] = ls[i]; ls.n = k; }
        for (int i = 0; i < times.n; i++) ly_add(L, times[i] - offset, -1, buf.d ? buf.d : L"", buf.n, ls.d, ls.n, times[i] - times[0] - offset);
        timed++;
        p = le + 1;
    }
    buf.free_(); ls.free_(); times.free_();
    if (!timed) { ly_clear(L); ly_parse_plain(L, w, n); return; }
    for (int i = 0; i < L->lines.n; i++) if (L->lines[i].t0 < 0 && L->lines[i].t0 > -1.f) L->lines[i].t0 = 0; // negative offsets
    ly_finalize(L, false);
}

// ---------------- TTML (Apple-style: <p begin end> with word <span begin end>) ----------------
static double ly_ttml_time(const wchar_t* s, const wchar_t* e) {
    while (s < e && ly_sp(*s)) s++;
    while (e > s && ly_sp(e[-1])) e--;
    if (s >= e) return -1;
    bool colon = false; for (const wchar_t* c = s; c < e; c++) if (*c == ':') colon = true;
    if (colon) { // [[h:]m:]s[.fff]
        double g[3] = { 0, 0, 0 }; int ng = 0;
        while (s < e && ng < 3) {
            double v = 0; bool any = false;
            while (s < e && ly_dig(*s)) { v = v * 10 + (*s - '0'); s++; any = true; }
            if (s < e && *s == '.') { s++; double sc = 0.1; while (s < e && ly_dig(*s)) { v += (*s - '0') * sc; sc *= 0.1; s++; any = true; } }
            if (!any) return -1;
            g[ng++] = v;
            if (s < e && *s == ':') s++; else break;
        }
        if (s != e) return -1;
        return ng == 3 ? g[0] * 3600 + g[1] * 60 + g[2] : ng == 2 ? g[0] * 60 + g[1] : g[0];
    }
    double v = 0; bool any = false;
    while (s < e && ly_dig(*s)) { v = v * 10 + (*s - '0'); s++; any = true; }
    if (s < e && *s == '.') { s++; double sc = 0.1; while (s < e && ly_dig(*s)) { v += (*s - '0') * sc; sc *= 0.1; s++; any = true; } }
    if (!any) return -1;
    int u = (int)(e - s);
    if (u == 0 || (u == 1 && *s == 's')) return v;
    if (u == 2 && s[0] == 'm' && s[1] == 's') return v / 1000.0;
    if (u == 1 && *s == 'm') return v * 60;
    if (u == 1 && *s == 'h') return v * 3600;
    if (u == 1 && *s == 'f') return v / 30.0;
    return -1;
}
// attribute by local name (namespace prefixes ignored); returns value range or false
static bool ly_attr(const wchar_t* a, const wchar_t* ae, const wchar_t* name, const wchar_t** v, const wchar_t** ve) {
    int nl = (int)wcslen(name);
    while (a < ae) {
        while (a < ae && (ly_sp(*a) || *a == '\n' || *a == '/')) a++;
        const wchar_t* n0 = a; while (a < ae && *a != '=' && !ly_sp(*a) && *a != '\n' && *a != '>') a++;
        const wchar_t* n1 = a;
        while (a < ae && (ly_sp(*a) || *a == '\n')) a++;
        if (a >= ae || *a != '=') { if (a == n0) a++; continue; }
        a++; while (a < ae && (ly_sp(*a) || *a == '\n')) a++;
        if (a >= ae) break;
        wchar_t qc = *a; const wchar_t* v0; const wchar_t* v1;
        if (qc == '"' || qc == '\'') { v0 = ++a; while (a < ae && *a != qc) a++; v1 = a; if (a < ae) a++; }
        else { v0 = a; while (a < ae && !ly_sp(*a) && *a != '\n') a++; v1 = a; }
        const wchar_t* ln = n0; for (const wchar_t* c = n0; c < n1; c++) if (*c == ':') ln = c + 1;
        if ((int)(n1 - ln) == nl && !wcsncmp(ln, name, nl)) { *v = v0; *ve = v1; return true; }
    }
    return false;
}
static double ly_attr_time(const wchar_t* a, const wchar_t* ae, const wchar_t* name) { const wchar_t* v; const wchar_t* ve; return ly_attr(a, ae, name, &v, &ve) ? ly_ttml_time(v, ve) : -1; }
static void ly_xml_text(Vec<wchar_t>* b, const wchar_t* s, const wchar_t* e) {
    while (s < e) {
        wchar_t c = *s++;
        if (c == '&') {
            const wchar_t* z = s; while (z < e && *z != ';' && z - s < 10) z++;
            if (z < e && *z == ';') {
                int n = (int)(z - s); u32 v = 0;
                if (n == 3 && !wcsncmp(s, L"amp", 3)) v = '&'; else if (n == 2 && !wcsncmp(s, L"lt", 2)) v = '<';
                else if (n == 2 && !wcsncmp(s, L"gt", 2)) v = '>'; else if (n == 4 && !wcsncmp(s, L"quot", 4)) v = '"';
                else if (n == 4 && !wcsncmp(s, L"apos", 4)) v = '\''; else if (n == 4 && !wcsncmp(s, L"nbsp", 4)) v = ' ';
                else if (n > 1 && s[0] == '#') { bool hx = s[1] == 'x' || s[1] == 'X'; for (const wchar_t* d = s + (hx ? 2 : 1); d < z; d++) { int dv = ly_dig(*d) ? *d - '0' : hx && (*d | 32) >= 'a' && (*d | 32) <= 'f' ? (*d | 32) - 'a' + 10 : -1; if (dv < 0) { v = 0; break; } v = v * (hx ? 16 : 10) + dv; } }
                if (v) {
                    s = z + 1;
                    if (v >= 0x10000 && v < 0x110000) { v -= 0x10000; b->push((wchar_t)(0xD800 + (v >> 10))); b->push((wchar_t)(0xDC00 + (v & 0x3FF))); continue; }
                    c = (wchar_t)v;
                }
            }
        }
        if (ly_sp(c) || c == '\n') { if (b->n && (*b)[b->n - 1] != ' ') b->push(' '); continue; }
        b->push(c);
    }
}
static void ly_parse_ttml(Lyrics* L, const wchar_t* w, int n) {
    Vec<wchar_t> buf = {}; Vec<LySeg> ls = {};
    struct Sp { double b, e; int c0; bool timed, child; } st[16]; int nst = 0;
    bool in_p = false; double pb = -1, pe = -1;
    const wchar_t* p = w; const wchar_t* end = w + n;
    while (p < end) {
        if (*p != '<') { const wchar_t* q = p; while (q < end && *q != '<') q++; if (in_p) ly_xml_text(&buf, p, q); p = q; continue; }
        if (end - p >= 4 && !wcsncmp(p, L"<!--", 4)) { const wchar_t* q = p + 4; while (q + 2 < end && !(q[0] == '-' && q[1] == '-' && q[2] == '>')) q++; p = q + 3; continue; }
        if (p + 1 < end && (p[1] == '?' || p[1] == '!')) { while (p < end && *p != '>') p++; p++; continue; }
        bool close = p + 1 < end && p[1] == '/';
        const wchar_t* q = p + (close ? 2 : 1);
        const wchar_t* nm = q; while (q < end && *q != '>' && *q != '/' && !ly_sp(*q) && *q != '\n') q++;
        const wchar_t* nme = q;
        for (const wchar_t* c = nm; c < nme; c++) if (*c == ':') nm = c + 1;
        const wchar_t* at = q; wchar_t quote = 0;
        while (q < end && (quote || *q != '>')) { if (quote) { if (*q == quote) quote = 0; } else if (*q == '"' || *q == '\'') quote = *q; q++; }
        const wchar_t* ate = q; bool self = ate > at && ate[-1] == '/';
        p = q < end ? q + 1 : end;
        int nl = (int)(nme - nm);
        bool is_p = nl == 1 && nm[0] == 'p', is_span = nl == 4 && !wcsncmp(nm, L"span", 4), is_br = nl == 2 && !wcsncmp(nm, L"br", 2);
        if (is_p && !close) {
            buf.clear(); ls.clear(); nst = 0; in_p = !self;
            pb = ly_attr_time(at, ate, L"begin"); pe = ly_attr_time(at, ate, L"end");
            double du = ly_attr_time(at, ate, L"dur"); if (pe < 0 && pb >= 0 && du > 0) pe = pb + du;
        } else if (is_p && close && in_p) {
            in_p = false;
            // order words by position, words nested in a timed parent win over the parent
            for (int i = 1; i < ls.n; i++) { LySeg x = ls[i]; int j = i - 1; while (j >= 0 && ls[j].c0 > x.c0) { ls[j + 1] = ls[j]; j--; } ls[j + 1] = x; }
            double t0 = pb, t1 = pe;
            if (ls.n) {
                float mn = ls[0].t0, mx = ls[0].t1; for (int i = 0; i < ls.n; i++) { mn = Min(mn, ls[i].t0); mx = Max(mx, ls[i].t1); }
                if (pb > 1 && mn < pb - 0.5 && (pe < 0 || mx <= pe - pb + 1)) { for (int i = 0; i < ls.n; i++) { ls[i].t0 += (float)pb; if (ls[i].t1 >= 0) ls[i].t1 += (float)pb; } mn += (float)pb; mx += (float)pb; } // times relative to the <p>
                if (t0 < 0) t0 = mn;
                if (t1 < 0) t1 = mx;
            }
            ly_add(L, t0, t1, buf.d ? buf.d : L"", buf.n, ls.d, t0 >= 0 ? ls.n : 0, 0);
        } else if (in_p && is_span && !close && !self) {
            if (nst < 16) { Sp s; s.b = ly_attr_time(at, ate, L"begin"); s.e = ly_attr_time(at, ate, L"end"); double du = ly_attr_time(at, ate, L"dur"); if (s.e < 0 && s.b >= 0 && du > 0) s.e = s.b + du; s.c0 = buf.n; s.timed = s.b >= 0; s.child = false; st[nst++] = s; }
        } else if (in_p && is_span && close) {
            if (nst > 0) {
                Sp s = st[--nst];
                bool made = false;
                if (s.timed && !s.child && buf.n > s.c0) { LySeg sg = { (float)s.b, (float)s.e, s.c0, buf.n }; ls.push(sg); made = true; }
                if (nst > 0 && (made || s.child)) st[nst - 1].child = true;
            }
        } else if (in_p && is_br) { if (buf.n && buf[buf.n - 1] != ' ') buf.push(' '); }
    }
    buf.free_(); ls.free_();
    ly_finalize(L, true);
}
// any of the three formats; false when nothing readable is inside
static bool ly_parse(Lyrics* L, const u8* data, size_t n) {
    ly_clear(L);
    if (!data || !n) return false;
    int wn; wchar_t* w = ly_decode(data, n, &wn);
    const wchar_t* s = w; while (*s && (ly_sp(*s) || *s == '\n')) s++;
    if (*s == '<' && (wcsstr(s, L"<tt") || wcsstr(s, L"<p") || wcsstr(s, L":tt"))) ly_parse_ttml(L, w, wn);
    else ly_parse_lrc(L, w, wn);
    free(w);
    return L->lines.n > 0 && L->kind != LY_NONE;
}

// ---------------- sources ----------------
static void ly_dir_user(wchar_t* out) { swprintf(out, MAX_PATH, L"%s\\lyrics", g_dir_app); }
static void ly_dir_cache(wchar_t* out) {
    wcopy(out, MAX_PATH, g_dir_cache);
    wchar_t* sl = wcsrchr(out, L'\\'); if (sl) *sl = 0; // ...\Plavno\img -> ...\Plavno
    size_t k = wcslen(out); swprintf(out + k, MAX_PATH - (int)k, L"\\lyrics");
}
static void ly_fname(wchar_t* o, int cap, const wchar_t* s) {
    int k = 0;
    for (; s && *s && k < cap - 1; s++) { wchar_t c = *s; if (c < 32 || c == '\\' || c == '/' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') c = '_'; o[k++] = c; }
    while (k > 0 && (o[k - 1] == '.' || o[k - 1] == ' ')) k--;
    o[k] = 0;
}
struct LyJob : Job {
    char id[48]; wchar_t* title; wchar_t* artists; wchar_t* album; wchar_t* version; int dur_ms; bool sc;
    u32 serial; Lyrics* out; bool from_net;
};
static void ly_first_artist(const wchar_t* a, wchar_t* out, int cap) {
    int k = 0; for (; a && a[k] && k < cap - 1; k++) { if (a[k] == ',' || (a[k] == ' ' && (a[k + 1] == '&' || (a[k + 1] == 'f' && a[k + 2] == 'e' && a[k + 3] == 'a' && a[k + 4] == 't')))) break; out[k] = a[k]; }
    out[k] = 0; while (k > 0 && ly_sp(out[k - 1])) out[--k] = 0;
}
static bool ly_try_local(LyJob* j, Lyrics* L) {
    wchar_t dir[MAX_PATH]; ly_dir_user(dir);
    wchar_t nm[4][200]; int nn = 0;
    { wchar_t idw[64]; int k = 0; for (; j->id[k] && k < 63; k++) idw[k] = (wchar_t)(u8)j->id[k]; idw[k] = 0; ly_fname(nm[nn++], 200, idw); }
    if (j->title && j->title[0]) {
        wchar_t tmp[400], fa[160];
        if (j->artists && j->artists[0]) {
            swprintf(tmp, 400, L"%s - %s", j->artists, j->title); ly_fname(nm[nn++], 200, tmp);
            ly_first_artist(j->artists, fa, 160);
            if (wcscmp(fa, j->artists)) { swprintf(tmp, 400, L"%s - %s", fa, j->title); ly_fname(nm[nn++], 200, tmp); }
            if (j->version && j->version[0]) { swprintf(tmp, 400, L"%s - %s (%s)", fa, j->title, j->version); ly_fname(nm[nn++], 200, tmp); }
        }
    }
    static const wchar_t* ext[] = { L"ttml", L"lrc", L"txt" };
    for (int i = 0; i < nn; i++) for (int e = 0; e < 3; e++) {
        if (!nm[i][0]) continue;
        wchar_t path[MAX_PATH]; swprintf(path, MAX_PATH, L"%s\\%s.%s", dir, nm[i], ext[e]);
        u8* d = 0; size_t n = 0;
        if (!file_read_all(path, &d, &n)) continue;
        bool ok = ly_parse(L, d, n); free(d);
        if (ok) { L->src = LS_LOCAL; LOG("lyrics %s: own file (%s)", j->id, e == 0 ? "ttml" : e == 1 ? "lrc" : "txt"); return true; }
    }
    return false;
}
static void ly_cache_path(const char* id, wchar_t* out) { wchar_t d[MAX_PATH]; ly_dir_cache(d); swprintf(out, MAX_PATH, L"%s\\%016llx.lyr", d, (unsigned long long)fnv64s(id)); }
static void ly_cache_put(const char* id, int src, bool instr, const char* credits, const char* body, int n) {
    wchar_t d[MAX_PATH], path[MAX_PATH]; ly_dir_cache(d); CreateDirectoryW(d, 0); ly_cache_path(id, path);
    Str s = {}; s.addf("PLAVNO-LYRICS 1\nid=%s\nsrc=%d\ninstr=%d\ntime=%lld\ncredits=", id, src, instr ? 1 : 0, (long long)unix_now());
    for (const char* c = credits; c && *c; c++) s.addc(*c == '\n' || *c == '\r' ? ' ' : *c);
    s.add("\n\n");
    if (body && n > 0) s.add(body, n);
    file_write_all(path, s.c(), s.n); s.free_();
}
// 1 lyrics, 0 "none" (still fresh), -1 nothing usable; *stale: older than the TTL
static int ly_cache_get(const char* id, Lyrics* L, bool* stale) {
    wchar_t path[MAX_PATH]; ly_cache_path(id, path);
    u8* d = 0; size_t n = 0; *stale = false;
    if (!file_read_all(path, &d, &n)) return -1;
    char* s = (char*)d; int res = -1;
    if (!strncmp(s, "PLAVNO-LYRICS 1\n", 16)) {
        char* body = strstr(s, "\n\n");
        if (body) {
            *body = 0; body += 2;
            int src = 0, instr = 0; long long tm = 0; char idv[64] = ""; const char* cr = "";
            for (char* ln = s; ln && *ln;) {
                char* nx = strchr(ln, '\n'); if (nx) *nx++ = 0;
                if (!strncmp(ln, "src=", 4)) src = atoi(ln + 4); else if (!strncmp(ln, "instr=", 6)) instr = atoi(ln + 6);
                else if (!strncmp(ln, "time=", 5)) tm = atoll(ln + 5); else if (!strncmp(ln, "id=", 3)) scopy(idv, sizeof idv, ln + 3);
                else if (!strncmp(ln, "credits=", 8)) cr = ln + 8;
                ln = nx;
            }
            i64 age = unix_now() - tm;
            if (!strcmp(idv, id)) {
                if (src == LS_NONE) res = age < LYR_NEG_TTL ? 0 : -1;
                else {
                    size_t bl = n - (size_t)(body - s);
                    if (instr) { ly_clear(L); L->instrumental = true; L->kind = LY_NONE; res = 1; }
                    else if (ly_parse(L, (u8*)body, bl)) res = 1;
                    if (res == 1) { L->src = src; if (cr[0]) { free(L->credits); L->credits = wdup_utf8(cr); } *stale = age > LYR_POS_TTL; }
                }
            }
        }
    }
    free(d); return res;
}
// Yandex Music: /tracks/{id}/lyrics -> a signed link to the text. 1 ok, 0 none, -1 network trouble
static int ly_yandex(const char* id, const char* fmt, Str* body, Str* credits) {
    char ts[24]; snprintf(ts, sizeof ts, "%lld", (long long)unix_now());
    Str msg = {}; msg.add(id); msg.add(ts);
    char sig[64]; hmac_sha256_b64(LYR_SIGN_KEY, msg.c(), sig); msg.free_();
    Str p = {}; p.add("/tracks/"); url_enc(&p, id); p.addf("/lyrics?format=%s&timeStamp=%s&sign=", fmt, ts); url_enc(&p, sig);
    ApiRes r; bool ok = ym_req(&r, "GET", p.c()); p.free_();
    int res = r.net_err ? -1 : 0;
    if (ok) {
        const char* u = jstr(jget(r.result, "downloadUrl"));
        credits->clear();
        JFOR(x, jget(r.result, "writers")) { const char* nm = jstr(x); if (!nm[0]) continue; if (credits->n) credits->add(", "); credits->add(nm); }
        if (u[0]) {
            HttpRes h; memset(&h, 0, sizeof h);
            if (http_do("GET", u, 0, 0, 0, &h) && h.status == 200 && h.len > 0) { body->clear(); body->add(h.body, (int)h.len); res = 1; }
            else res = h.status == 404 || h.status == 403 ? 0 : -1;
            http_free(&h);
        }
    }
    api_free(&r); return res;
}
static const char* ly_lrclib_base() {
    static char b[256];
    if (!b[0]) { const char* e = getenv("PLAVNO_LRCLIB"); scopy(b, sizeof b, e && e[0] ? e : "https://lrclib.net"); }
    return b;
}
static bool ly_lrclib_take(J* o, Str* synced, Str* plain, bool* instr) {
    const char* sy = jstr(jget(o, "syncedLyrics")); const char* pl = jstr(jget(o, "plainLyrics"));
    if (jbool(jget(o, "instrumental"))) { *instr = true; return true; }
    if (sy[0]) { synced->clear(); synced->add(sy); }
    if (pl[0]) { plain->clear(); plain->add(pl); }
    return sy[0] || pl[0];
}
// LRCLIB (lrclib.net): exact signature first, then a search with a duration check. 1 found, 0 none, -1 network trouble
static int ly_lrclib(LyJob* j, Str* synced, Str* plain, bool* instr) {
    wchar_t fa[160]; ly_first_artist(j->artists, fa, 160);
    char* ti = utf8_dup_w(j->title ? j->title : L""); char* ar = utf8_dup_w(fa); char* al = utf8_dup_w(j->album ? j->album : L"");
    int dur = (j->dur_ms + 500) / 1000, res = 0;
    const char* hdr = "Lrclib-Client: " LYR_CLIENT "\r\nAccept: application/json\r\n";
    Str u = {}; u.add(ly_lrclib_base()); u.add("/api/get?artist_name="); url_enc(&u, ar); u.add("&track_name="); url_enc(&u, ti);
    u.add("&album_name="); url_enc(&u, al); if (dur > 0) u.addf("&duration=%d", dur);
    HttpRes h; memset(&h, 0, sizeof h);
    bool ok = http_do("GET", u.c(), hdr, 0, 0, &h); u.free_();
    if (!ok) res = -1;
    else if (h.status == 200) { JDoc d = {}; if (jparse(&d, h.body, h.len) && ly_lrclib_take(d.root, synced, plain, instr)) res = 1; d.free_(); }
    else if (h.status >= 500) res = -1;
    http_free(&h);
    if (res == 0 || (res == 1 && !synced->n && !*instr)) { // search: a different album name or a slightly different title
        Str s = {}; s.add(ly_lrclib_base()); s.add("/api/search?track_name="); url_enc(&s, ti); s.add("&artist_name="); url_enc(&s, ar);
        memset(&h, 0, sizeof h);
        if (http_do("GET", s.c(), hdr, 0, 0, &h) && h.status == 200) {
            JDoc d = {};
            if (jparse(&d, h.body, h.len)) {
                J* best = 0; int bscore = -1;
                JFOR(x, d.root) {
                    double xd = jnum(jget(x, "duration"), 0);
                    if (dur > 0 && xd > 0 && fabs(xd - dur) > 4) continue;
                    bool sy = jstr(jget(x, "syncedLyrics"))[0] != 0, pl = jstr(jget(x, "plainLyrics"))[0] != 0;
                    int sc = (sy ? 4 : pl ? 2 : 0) + (dur > 0 && xd > 0 && fabs(xd - dur) <= 1.5 ? 1 : 0);
                    if ((sy || pl) && sc > bscore) { bscore = sc; best = x; }
                }
                if (best && (!synced->n || jstr(jget(best, "syncedLyrics"))[0])) { if (ly_lrclib_take(best, synced, plain, instr)) res = 1; }
            }
            d.free_();
        } else if (res == 0 && h.status == 0) res = -1;
        http_free(&h); s.free_();
    }
    free(ti); free(ar); free(al);
    return res;
}
static bool ly_has_time(const char* s) { // a synced text has at least a few [mm:ss.xx] stamps
    int k = 0; for (const char* p = s; *p && k < 3; p++) if (*p == '[' && p[1] >= '0' && p[1] <= '9' && (p[2] == ':' || (p[2] >= '0' && p[2] <= '9' && p[3] == ':'))) k++;
    return k >= 2;
}
static void ly_job_run(Job* jb) {
    LyJob* j = (LyJob*)jb;
    Lyrics* L = (Lyrics*)xcalloc(sizeof(Lyrics)); scopy(L->id, sizeof L->id, j->id);
    j->out = L;
    if (ly_try_local(j, L)) return;
    bool stale = false;
    int c = ly_cache_get(j->id, L, &stale);
    if (c == 0) { ly_clear(L); L->kind = LY_NONE; return; }
    if (c == 1 && !stale) return;
    Lyrics* old = 0;
    if (c == 1) { old = L; L = (Lyrics*)xcalloc(sizeof(Lyrics)); scopy(L->id, sizeof L->id, j->id); }
    Str body = {}, credits = {}, ysync = {}, ytext = {}, lsync = {}, lplain = {};
    bool net_trouble = false, instr = false; int src = LS_NONE; const char* pick = 0; int pickn = 0;
    bool ym = !j->sc && j->id[0] >= '0' && j->id[0] <= '9';
    if (ym) { int r = ly_yandex(j->id, "LRC", &ysync, &credits); if (r < 0) net_trouble = true; if (r > 0 && !ly_has_time(ysync.c())) { ytext.add(ysync.c()); ysync.clear(); } }
    if (ysync.n) { pick = ysync.d; pickn = ysync.n; src = LS_YANDEX; }
    if (!pick && j->title && j->title[0]) {
        int r = ly_lrclib(j, &lsync, &lplain, &instr); if (r < 0) net_trouble = true;
        if (lsync.n) { pick = lsync.d; pickn = lsync.n; src = LS_LRCLIB; }
    }
    if (!pick && !instr && ym && !ytext.n) { Str cr2 = {}; int r = ly_yandex(j->id, "TEXT", &ytext, &cr2); if (r < 0) net_trouble = true; if (cr2.n && !credits.n) credits.add(cr2.c()); cr2.free_(); }
    if (!pick && !instr && ytext.n) { pick = ytext.d; pickn = ytext.n; src = LS_YANDEX; }
    if (!pick && !instr && lplain.n) { pick = lplain.d; pickn = lplain.n; src = LS_LRCLIB; }
    bool ok = false;
    if (instr) { ly_clear(L); L->instrumental = true; L->kind = LY_NONE; L->src = LS_LRCLIB; ok = true; ly_cache_put(j->id, LS_LRCLIB, true, "", "", 0); }
    else if (pick && ly_parse(L, (const u8*)pick, (size_t)pickn)) {
        L->src = src; ok = true;
        if (credits.n && src == LS_YANDEX) L->credits = wdup_utf8(credits.c());
        ly_cache_put(j->id, src, false, src == LS_YANDEX ? credits.c() : "", pick, pickn);
    }
    if (!ok && old) { ly_free(L); L = old; old = 0; }                       // keep the stale copy
    else if (!ok && !net_trouble) ly_cache_put(j->id, LS_NONE, false, "", "", 0); // a real "nothing found"
    if (!ok && !old && L->src == LS_NONE) { L->kind = LY_NONE; L->neterr = net_trouble; }
    ly_free(old);
    j->out = L; j->from_net = true;
    LOG("lyrics %s: src=%d kind=%d lines=%d%s", j->id, L->src, L->kind, L->lines.n, net_trouble ? " (network trouble)" : "");
    body.free_(); credits.free_(); ysync.free_(); ytext.free_(); lsync.free_(); lplain.free_();
}

// ---------------- foreign lyrics detection & batched translation ----------------
static bool ly_is_foreign(const Lyrics* L) {
    if (!L || L->kind == LY_NONE) return false;
    int cyr = 0, foreign = 0;
    for (int i = 0; i < L->lines.n; i++) {
        const LyLine& l = L->lines[i];
        if (l.gap || !l.s || !l.len) continue;
        for (int k = 0; k < l.len; k++) {
            wchar_t c = l.s[k];
            if (c >= 0x0400 && c <= 0x04FF) cyr++;
            else if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= 0x00C0 && c <= 0x024F) ||
                     (c >= 0x3040 && c <= 0x30FF) || (c >= 0x4E00 && c <= 0x9FFF) || (c >= 0xAC00 && c <= 0xD7AF)) foreign++;
        }
    }
    return foreign >= 12 && foreign > cyr * 2;
}
static void ly_tr_cache_path(const char* id, wchar_t* out) {
    wchar_t d[MAX_PATH]; ly_dir_cache(d);
    swprintf(out, MAX_PATH, L"%s\\%016llx.tr", d, (unsigned long long)fnv64s(id));
}
static bool ly_tr_cache_load(const char* id, int nlines, Vec<wchar_t*>* out) {
    wchar_t path[MAX_PATH]; ly_tr_cache_path(id, path);
    u8* data = 0; size_t sz = 0;
    if (!file_read_all(path, &data, &sz) || !data) return false;
    if (sz < 2) { free(data); return false; }
    int cnt = 0; const char* p = (const char*)data; const char* end = p + sz;
    while (p < end) {
        const char* nl = p; while (nl < end && *nl != '\n') nl++;
        int ln = (int)(nl - p); if (ln > 0 && p[ln - 1] == '\r') ln--;
        char* tmp = (char*)xmalloc((size_t)ln + 1); if (ln) memcpy(tmp, p, (size_t)ln); tmp[ln] = 0;
        out->push(wdup_utf8(tmp)); free(tmp); cnt++;
        p = nl < end ? nl + 1 : end;
    }
    free(data);
    if (cnt != nlines) { for (int i = 0; i < out->n; i++) free((*out)[i]); out->clear(); return false; }
    return true;
}
static void ly_tr_cache_save(const char* id, const Vec<wchar_t*>& trs) {
    wchar_t d[MAX_PATH], path[MAX_PATH]; ly_dir_cache(d); CreateDirectoryW(d, 0); ly_tr_cache_path(id, path);
    Str s = {};
    for (int i = 0; i < trs.n; i++) {
        if (trs[i] && trs[i][0]) {
            char* u = utf8_dup_w(trs[i]);
            for (char* c = u; *c; c++) if (*c == '\n' || *c == '\r') *c = ' ';
            s.add(u); free(u);
        }
        s.add("\n");
    }
    file_write_all(path, s.d, s.n); s.free_();
}
static bool ly_tr_batch_http(const char* q_utf8, Str* out_text) {
    Str u = {};
    u.add("https://translate.googleapis.com/translate_a/single?client=gtx&sl=auto&tl=ru&dt=t&q=");
    url_enc(&u, q_utf8);
    HttpRes h; memset(&h, 0, sizeof h);
    bool ok = http_do("GET", u.c(), "Accept: application/json\r\n", 0, 0, &h);
    u.free_();
    bool good = false;
    if (ok && h.status == 200 && h.body && h.len > 0) {
        JDoc d = {};
        if (jparse(&d, h.body, h.len) && d.root && d.root->type == J_ARR && d.root->n > 0) {
            J* segs = d.root->child;
            if (segs && segs->type == J_ARR) {
                out_text->clear();
                JFOR(sg, segs) {
                    if (sg && sg->type == J_ARR && sg->n > 0 && sg->child) {
                        const char* part = jstr(sg->child);
                        if (part && part[0]) out_text->add(part);
                    }
                }
                good = out_text->n > 0;
            }
        }
        d.free_();
    }
    http_free(&h);
    return good;
}
struct LyTransJob : Job {
    char id[48];
    Vec<wchar_t*> src;
    Vec<int> idx;
    Vec<wchar_t*> out;
    bool ok, neterr;
};
static void ly_trans_run(Job* jb) {
    LyTransJob* j = (LyTransJob*)jb;
    if (!j->src.n) { j->ok = true; return; }
    if (ly_tr_cache_load(j->id, j->src.n, &j->out)) { j->ok = true; return; }
    j->out.reserve(j->src.n);
    bool any_ok = false, any_err = false;
    int i = 0;
    while (i < j->src.n) {
        Str batch = {}; int bcount = 0;
        while (i < j->src.n) {
            char* u = utf8_dup_w(j->src[i]);
            int add = (int)strlen(u) + 1;
            if (bcount > 0 && batch.n + add > 1250) { free(u); break; }
            if (bcount > 0) batch.add("\n");
            batch.add(u); free(u); bcount++; i++;
        }
        Str tr = {};
        if (ly_tr_batch_http(batch.c(), &tr)) {
            any_ok = true;
            int got = 0; const char* p = tr.c(); const char* end = p + tr.n;
            while (got < bcount && p <= end) {
                const char* nl = p; while (nl < end && *nl != '\n') nl++;
                int ln = (int)(nl - p); if (ln > 0 && p[ln - 1] == '\r') ln--;
                char* tmp = (char*)xmalloc((size_t)ln + 1); if (ln) memcpy(tmp, p, (size_t)ln); tmp[ln] = 0;
                j->out.push(wdup_utf8(tmp)); free(tmp); got++;
                if (nl >= end) break;
                p = nl + 1;
            }
            while (got < bcount) { j->out.push(xwcsdup(L"")); got++; }
        } else {
            any_err = true;
            for (int k = 0; k < bcount; k++) j->out.push(xwcsdup(L""));
        }
        tr.free_(); batch.free_();
    }
    j->ok = any_ok;
    j->neterr = any_err && !any_ok;
    if (any_ok && !any_err && j->out.n == j->src.n) ly_tr_cache_save(j->id, j->out);
    LOG("lyrics translate %s: lines=%d ok=%d err=%d", j->id, j->src.n, any_ok, any_err);
}
