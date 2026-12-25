// Plavno — hashing, base64, AES-CTR, DPAPI (via Windows CNG)
#pragma once
static bool cng_hash(LPCWSTR alg, const void* key, int keylen, const void* data, size_t len, u8* out, int outlen) {
    BCRYPT_ALG_HANDLE h = 0; BCRYPT_HASH_HANDLE hh = 0; bool ok = false;
    if (BCryptOpenAlgorithmProvider(&h, alg, 0, key ? BCRYPT_ALG_HANDLE_HMAC_FLAG : 0) != 0) return false;
    if (BCryptCreateHash(h, &hh, 0, 0, (PUCHAR)key, key ? keylen : 0, 0) == 0) {
        if (BCryptHashData(hh, (PUCHAR)data, (ULONG)len, 0) == 0 && BCryptFinishHash(hh, out, outlen, 0) == 0) ok = true;
        BCryptDestroyHash(hh);
    }
    BCryptCloseAlgorithmProvider(h, 0);
    return ok;
}
static void md5_hex(const char* s, char out[33]) {
    u8 d[16]; memset(d, 0, 16); cng_hash(BCRYPT_MD5_ALGORITHM, 0, 0, s, strlen(s), d, 16);
    for (int i = 0; i < 16; i++) sprintf(out + i * 2, "%02x", d[i]);
    out[32] = 0;
}
static void b64_enc(const u8* d, int n, char* out) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int o = 0;
    for (int i = 0; i < n; i += 3) {
        u32 v = (u32)d[i] << 16 | (i + 1 < n ? (u32)d[i + 1] << 8 : 0) | (i + 2 < n ? d[i + 2] : 0);
        out[o++] = t[(v >> 18) & 63]; out[o++] = t[(v >> 12) & 63];
        out[o++] = i + 1 < n ? t[(v >> 6) & 63] : '=';
        out[o++] = i + 2 < n ? t[v & 63] : '=';
    }
    out[o] = 0;
}
static void hmac_sha256_b64(const char* key, const char* msg, char* out /*>=48*/) {
    u8 d[32]; memset(d, 0, 32);
    cng_hash(BCRYPT_SHA256_ALGORITHM, key, (int)strlen(key), msg, strlen(msg), d, 32);
    b64_enc(d, 32, out);
}
static int hexval(char c) { if (c >= '0' && c <= '9') return c - '0'; if (c >= 'a' && c <= 'f') return c - 'a' + 10; if (c >= 'A' && c <= 'F') return c - 'A' + 10; return -1; }
static bool hex_decode(const char* s, u8* out, int n) { for (int i = 0; i < n; i++) { int a = hexval(s[i * 2]), b = a >= 0 ? hexval(s[i * 2 + 1]) : -1; if (a < 0 || b < 0) return false; out[i] = (u8)(a * 16 + b); } return true; }

// AES-128-CTR with zero initial counter (big-endian 128-bit block counter)
struct AesCtr { BCRYPT_ALG_HANDLE alg; BCRYPT_KEY_HANDLE key; bool ok; };
static bool aes_ctr_init(AesCtr* c, const u8 key[16]) {
    memset(c, 0, sizeof(*c));
    if (BCryptOpenAlgorithmProvider(&c->alg, BCRYPT_AES_ALGORITHM, 0, 0) != 0) return false;
    BCryptSetProperty(c->alg, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_ECB, sizeof(BCRYPT_CHAIN_MODE_ECB), 0);
    if (BCryptGenerateSymmetricKey(c->alg, &c->key, 0, 0, (PUCHAR)key, 16, 0) != 0) { BCryptCloseAlgorithmProvider(c->alg, 0); return false; }
    c->ok = true; return true;
}
static void aes_ctr_xor(AesCtr* c, u64 offset, u8* data, size_t n) {
    if (!c->ok || !n) return;
    static thread_local u8 ks[65536 + 32];
    while (n) {
        u64 blk = offset / 16; int skip = (int)(offset % 16);
        size_t chunk = Min<size_t>(n, 65536 - (size_t)skip);
        size_t nblk = (skip + chunk + 15) / 16;
        for (size_t i = 0; i < nblk; i++) {
            u8* b = ks + i * 16; memset(b, 0, 8); u64 v = blk + i;
            for (int k = 0; k < 8; k++) b[15 - k] = (u8)(v >> (8 * k));
        }
        ULONG got = 0;
        BCryptEncrypt(c->key, ks, (ULONG)(nblk * 16), 0, 0, 0, ks, (ULONG)(nblk * 16), &got, 0);
        for (size_t i = 0; i < chunk; i++) data[i] ^= ks[skip + i];
        data += chunk; n -= chunk; offset += chunk;
    }
}
static void aes_ctr_free(AesCtr* c) { if (c->key) BCryptDestroyKey(c->key); if (c->alg) BCryptCloseAlgorithmProvider(c->alg, 0); memset(c, 0, sizeof(*c)); }

static bool dpapi_save(const wchar_t* path, const char* text) {
    DATA_BLOB in = { (DWORD)strlen(text), (BYTE*)text }, out = {};
    if (!CryptProtectData(&in, L"Plavno", 0, 0, 0, CRYPTPROTECT_UI_FORBIDDEN, &out)) return false;
    bool ok = file_write_all(path, out.pbData, out.cbData);
    LocalFree(out.pbData); return ok;
}
static char* dpapi_load(const wchar_t* path) {
    u8* d; size_t n; if (!file_read_all(path, &d, &n)) return 0;
    DATA_BLOB in = { (DWORD)n, d }, out = {};
    char* r = 0;
    if (CryptUnprotectData(&in, 0, 0, 0, 0, CRYPTPROTECT_UI_FORBIDDEN, &out)) { r = xstrndup((char*)out.pbData, out.cbData); LocalFree(out.pbData); }
    free(d); return r;
}
