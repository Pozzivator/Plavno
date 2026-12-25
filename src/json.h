// Plavno — small JSON DOM parser (arena based)
#pragma once
enum { J_NULL, J_BOOL, J_NUM, J_STR, J_ARR, J_OBJ };
struct J { u8 type; bool b; int n; double num; const char* s; const char* key; J* child; J* last; J* next; };
struct JArena { struct Blk { Blk* next; size_t used, cap; char data[1]; }; Blk* head; };
static void* ja_alloc(JArena* a, size_t n) {
    n = (n + 7) & ~(size_t)7;
    if (!a->head || a->head->used + n > a->head->cap) {
        size_t cap = Max<size_t>(n, 64 * 1024);
        JArena::Blk* b = (JArena::Blk*)xmalloc(sizeof(JArena::Blk) + cap);
        b->next = a->head; b->used = 0; b->cap = cap; a->head = b;
    }
    void* p = a->head->data + a->head->used; a->head->used += n; return p;
}
static void ja_free(JArena* a) { while (a->head) { JArena::Blk* n = a->head->next; free(a->head); a->head = n; } }
struct JDoc { JArena ar; J* root; void free_() { ja_free(&ar); root = 0; } };

struct JP { const char* p; const char* e; JArena* a; int depth; bool err; };
static void jp_ws(JP* s) { while (s->p < s->e && (*s->p == ' ' || *s->p == '\n' || *s->p == '\r' || *s->p == '\t')) s->p++; }
static int jp_hex4(const char* p) { int v = 0; for (int i = 0; i < 4; i++) { char c = p[i]; v <<= 4; if (c >= '0' && c <= '9') v |= c - '0'; else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10; else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10; else return -1; } return v; }
static const char* jp_str(JP* s, int* outlen) {
    // assumes *p == '"'
    s->p++;
    const char* st = s->p; bool esc = false;
    while (s->p < s->e && *s->p != '"') { if (*s->p == '\\') { esc = true; s->p++; } s->p++; }
    if (s->p >= s->e) { s->err = true; return ""; }
    size_t rawn = (size_t)(s->p - st);
    char* o = (char*)ja_alloc(s->a, rawn + 1);
    if (!esc) { memcpy(o, st, rawn); o[rawn] = 0; s->p++; *outlen = (int)rawn; return o; }
    char* w = o; const char* q = st;
    while (q < s->p) {
        if (*q != '\\') { *w++ = *q++; continue; }
        q++; char c = *q++;
        switch (c) {
            case 'n': *w++ = '\n'; break; case 't': *w++ = '\t'; break; case 'r': *w++ = '\r'; break;
            case 'b': *w++ = '\b'; break; case 'f': *w++ = '\f'; break;
            case 'u': {
                if (q + 4 > s->p) { s->err = true; break; }
                int cp = jp_hex4(q); q += 4; if (cp < 0) { s->err = true; break; }
                if (cp >= 0xD800 && cp <= 0xDBFF && q + 6 <= s->p && q[0] == '\\' && q[1] == 'u') {
                    int lo = jp_hex4(q + 2);
                    if (lo >= 0xDC00 && lo <= 0xDFFF) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); q += 6; }
                }
                if (cp < 0x80) *w++ = (char)cp;
                else if (cp < 0x800) { *w++ = (char)(0xC0 | (cp >> 6)); *w++ = (char)(0x80 | (cp & 63)); }
                else if (cp < 0x10000) { *w++ = (char)(0xE0 | (cp >> 12)); *w++ = (char)(0x80 | ((cp >> 6) & 63)); *w++ = (char)(0x80 | (cp & 63)); }
                else { *w++ = (char)(0xF0 | (cp >> 18)); *w++ = (char)(0x80 | ((cp >> 12) & 63)); *w++ = (char)(0x80 | ((cp >> 6) & 63)); *w++ = (char)(0x80 | (cp & 63)); }
                break;
            }
            default: *w++ = c; break;
        }
    }
    *w = 0; s->p++; *outlen = (int)(w - o); return o;
}
static J* jp_val(JP* s) {
    jp_ws(s);
    if (s->p >= s->e || s->err) { s->err = true; return 0; }
    J* v = (J*)ja_alloc(s->a, sizeof(J)); memset(v, 0, sizeof(J));
    char c = *s->p;
    if (c == '{' || c == '[') {
        if (++s->depth > 96) { s->err = true; return v; }
        bool obj = c == '{'; v->type = obj ? J_OBJ : J_ARR; s->p++;
        jp_ws(s);
        if (s->p < s->e && *s->p == (obj ? '}' : ']')) { s->p++; s->depth--; return v; }
        for (;;) {
            const char* key = 0;
            if (obj) {
                jp_ws(s);
                if (s->p >= s->e || *s->p != '"') { s->err = true; return v; }
                int kl; key = jp_str(s, &kl); jp_ws(s);
                if (s->p >= s->e || *s->p != ':') { s->err = true; return v; }
                s->p++;
            }
            J* ch = jp_val(s); if (s->err || !ch) { s->err = true; return v; }
            ch->key = key;
            if (v->last) v->last->next = ch; else v->child = ch;
            v->last = ch; v->n++;
            jp_ws(s);
            if (s->p < s->e && *s->p == ',') { s->p++; continue; }
            if (s->p < s->e && *s->p == (obj ? '}' : ']')) { s->p++; break; }
            s->err = true; return v;
        }
        s->depth--; return v;
    }
    if (c == '"') { v->type = J_STR; int l; v->s = jp_str(s, &l); v->n = l; return v; }
    if (c == 't' && s->e - s->p >= 4 && !memcmp(s->p, "true", 4)) { v->type = J_BOOL; v->b = true; s->p += 4; return v; }
    if (c == 'f' && s->e - s->p >= 5 && !memcmp(s->p, "false", 5)) { v->type = J_BOOL; s->p += 5; return v; }
    if (c == 'n' && s->e - s->p >= 4 && !memcmp(s->p, "null", 4)) { v->type = J_NULL; s->p += 4; return v; }
    if (c == '-' || (c >= '0' && c <= '9')) {
        char buf[64]; int k = 0; const char* st = s->p;
        while (s->p < s->e && k < 63 && (strchr("+-.eE", *s->p) || (*s->p >= '0' && *s->p <= '9'))) buf[k++] = *s->p++;
        buf[k] = 0; v->type = J_NUM; v->num = strtod(buf, 0);
        char* raw = (char*)ja_alloc(s->a, k + 1); memcpy(raw, st, k); raw[k] = 0; v->s = raw; v->n = k;
        return v;
    }
    s->err = true; return v;
}
static bool jparse(JDoc* d, const char* text, size_t len) {
    memset(d, 0, sizeof(*d));
    if (!text) return false;
    JP s = { text, text + len, &d->ar, 0, false };
    if (len >= 3 && (u8)text[0] == 0xEF && (u8)text[1] == 0xBB && (u8)text[2] == 0xBF) s.p += 3;
    d->root = jp_val(&s);
    if (s.err) { d->root = 0; return false; }
    return true;
}
static J* jget(J* o, const char* k) { if (!o || o->type != J_OBJ) return 0; for (J* c = o->child; c; c = c->next) if (c->key && !strcmp(c->key, k)) return c; return 0; }
static J* jpath(J* o, const char* path) {
    char seg[64]; const char* p = path;
    while (o && *p) { int k = 0; while (*p && *p != '.' && k < 63) seg[k++] = *p++; seg[k] = 0; if (*p == '.') p++; o = jget(o, seg); }
    return o;
}
static J* jat(J* a, int i) { if (!a || a->type != J_ARR) return 0; for (J* c = a->child; c; c = c->next) if (i-- == 0) return c; return 0; }
static const char* jstr(J* v, const char* def = "") { return (v && v->type == J_STR) ? v->s : def; }
static double jnum(J* v, double def = 0) { if (!v) return def; if (v->type == J_NUM) return v->num; if (v->type == J_STR && v->s[0]) { char* e; double d = strtod(v->s, &e); if (e != v->s) return d; } return def; }
static bool jbool(J* v, bool def = false) { if (!v) return def; if (v->type == J_BOOL) return v->b; if (v->type == J_NUM) return v->num != 0; return def; }
static bool jid(J* v, char* out, int cap) {
    out[0] = 0; if (!v) return false;
    if (v->type == J_STR) { scopy(out, cap, v->s); return out[0] != 0; }
    if (v->type == J_NUM) { if (v->s && v->n) { scopy(out, cap, v->s); char* dot = strchr(out, '.'); if (dot) *dot = 0; } else snprintf(out, cap, "%.0f", v->num); return true; }
    return false;
}
#define JFOR(c, arr) for (J* c = ((arr) && (arr)->type == J_ARR) ? (arr)->child : 0; c; c = c->next)
