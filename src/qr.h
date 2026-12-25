// Плавно — a small QR code encoder (byte mode, versions 1–5, error level L: enough for a short link)
#pragma once

struct Qr { int size; u8 m[37][37]; u8 fn[37][37]; }; // size 0 = does not fit
static u8 qr_mul(u8 a, u8 b) { int r = 0; for (int i = 7; i >= 0; i--) { r = (r << 1) ^ ((r >> 7) * 0x11D); r ^= ((b >> i) & 1) * a; } return (u8)r; }
static void qr_put(Qr* q, int x, int y, bool dark) { q->m[y][x] = dark; q->fn[y][x] = 1; }
static void qr_finder(Qr* q, int cx, int cy) {
    for (int dy = -4; dy <= 4; dy++) for (int dx = -4; dx <= 4; dx++) {
        int x = cx + dx, y = cy + dy, d = Max(abs(dx), abs(dy));
        if (x >= 0 && y >= 0 && x < q->size && y < q->size) qr_put(q, x, y, d != 2 && d != 4);
    }
}
static bool qr_encode(const char* text, Qr* q) {
    static const int ndata[] = { 0, 19, 34, 55, 80, 108 }, necc[] = { 0, 7, 10, 15, 20, 26 };
    memset(q, 0, sizeof *q);
    int len = (int)strlen(text), v = 1;
    while (v <= 5 && len > ndata[v] - 2) v++;
    if (v > 5) return false;
    int n = q->size = 17 + 4 * v, nd = ndata[v], ne = necc[v];
    // data codewords: mode 0100, 8-bit length, bytes, terminator, padding
    u8 cw[134] = {}; int bits = 0;
    auto push = [&](u32 val, int cnt) { for (int i = cnt - 1; i >= 0; i--, bits++) cw[bits >> 3] |= (u8)(((val >> i) & 1) << (7 - (bits & 7))); };
    push(4, 4); push((u32)len, 8); for (int i = 0; i < len; i++) push((u8)text[i], 8);
    push(0, 4); // nd - len >= 2, so this always fits
    for (int i = (bits + 7) / 8, k = 0; i < nd; i++, k++) cw[i] = (k & 1) ? 0x11 : 0xEC;
    // Reed–Solomon remainder
    u8 gen[27] = {}; gen[ne - 1] = 1; u8 root = 1;
    for (int i = 0; i < ne; i++) { for (int j = 0; j < ne; j++) { gen[j] = qr_mul(gen[j], root); if (j + 1 < ne) gen[j] ^= gen[j + 1]; } root = qr_mul(root, 2); }
    u8* ecc = cw + nd;
    for (int i = 0; i < nd; i++) { u8 f = cw[i] ^ ecc[0]; memmove(ecc, ecc + 1, ne - 1); ecc[ne - 1] = 0; for (int j = 0; j < ne; j++) ecc[j] ^= qr_mul(gen[j], f); }
    // function patterns
    for (int i = 0; i < n; i++) { qr_put(q, 6, i, !(i & 1)); qr_put(q, i, 6, !(i & 1)); }
    qr_finder(q, 3, 3); qr_finder(q, n - 4, 3); qr_finder(q, 3, n - 4);
    if (v > 1) for (int dy = -2; dy <= 2; dy++) for (int dx = -2; dx <= 2; dx++) qr_put(q, n - 7 + dx, n - 7 + dy, Max(abs(dx), abs(dy)) != 1);
    // format information (level L = 01, mask 0)
    u32 fd = 1 << 3, rem = fd; for (int i = 0; i < 10; i++) rem = (rem << 1) ^ ((rem >> 9) * 0x537);
    u32 fb = ((fd << 10) | rem) ^ 0x5412;
    auto bit = [&](int i) { return ((fb >> i) & 1) != 0; };
    for (int i = 0; i <= 5; i++) qr_put(q, 8, i, bit(i));
    qr_put(q, 8, 7, bit(6)); qr_put(q, 8, 8, bit(7)); qr_put(q, 7, 8, bit(8));
    for (int i = 9; i < 15; i++) qr_put(q, 14 - i, 8, bit(i));
    for (int i = 0; i < 8; i++) qr_put(q, n - 1 - i, 8, bit(i));
    for (int i = 8; i < 15; i++) qr_put(q, 8, n - 15 + i, bit(i));
    qr_put(q, 8, n - 8, true);
    // codewords, zigzag from the bottom right, masked with (x + y) even
    int i = 0, total = (nd + ne) * 8;
    for (int right = n - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        for (int vert = 0; vert < n; vert++) for (int j = 0; j < 2; j++) {
            int x = right - j, y = ((right + 1) & 2) == 0 ? n - 1 - vert : vert;
            if (q->fn[y][x]) continue;
            bool d = false; if (i < total) { d = (cw[i >> 3] >> (7 - (i & 7))) & 1; i++; }
            q->m[y][x] = d ^ (((x + y) & 1) == 0);
        }
    }
    return true;
}
