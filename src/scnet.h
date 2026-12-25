// Plavno — SoundCloud network path (no VPN): all SoundCloud traffic goes through a tiny local CONNECT proxy
// (127.0.0.1, SoundCloud hosts only). Direct mode resolves hosts over DNS-over-HTTPS and desynchronises the
// TLS ClientHello (TCP split / TLS record split / disorder) so SNI-based DPI shaping does not match; the proxy can
// also chain to the user's own HTTP or SOCKS5 proxy. TLS stays end-to-end (WinHTTP verifies certificates).
#pragma once
#define BP_UA L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36"
enum { BP_NONE, BP_TLSREC_SPLIT, BP_TLSREC, BP_SPLIT, BP_DISORDER_TLSREC, BP_DISORDER, BP_COUNT };
static const wchar_t* g_bp_names[BP_COUNT] = { L"прямое подключение", L"фрагментация TLS + TCP", L"фрагментация TLS", L"разделение TCP", L"disorder + TLS", L"disorder" };
enum { BPS_IDLE, BPS_PROBING, BPS_OK, BPS_FAIL };
struct BpListener { SOCKET s; int port; int strategy; bool upstream, dynamic; volatile LONG override_strategy; volatile LONG stop; HANDLE th; };
// one listener + WinHTTP session per SoundCloud host: pooled tunnels are never reused for another host
// (some WinHTTP implementations key the pool by proxy address, which yields 421 Misdirected Request)
struct BpHost { char host[96]; BpListener* L; HINTERNET hs; };
static BpHost g_bp_hosts[96]; static int g_bp_nhosts; static SRWLOCK g_bp_hosts_lock = SRWLOCK_INIT;
static BpListener* g_bp_main;
static volatile LONG g_bp_strategy = BP_TLSREC_SPLIT;   // used by the main listener for new connections
static volatile LONG g_bp_mode;                        // 0 = auto (probe + desync), 1 = off (plain direct)
static char g_bp_upstream[256];                        // user's proxy: [socks5://|http://][user:pass@]host:port
static SRWLOCK g_bp_lock = SRWLOCK_INIT;
static volatile LONG g_bp_state = BPS_IDLE, g_bp_step, g_bp_steps, g_bp_dirty;
static wchar_t g_bp_status[200];                       // human-readable result of the last check (UI; g_bp_lock)
static double g_bp_probe_at; static HANDLE g_bp_ready;  // manual-reset event: set while no probe is running
static INIT_ONCE g_bp_once = INIT_ONCE_STATIC_INIT;


static void bp_http_failed(const wchar_t*,DWORD,int);
static SRWLOCK g_bp_diag_lock=SRWLOCK_INIT;
static char g_bp_diag[40][224];static unsigned g_bp_diag_count;static double g_bp_last_adapt;
static void bp_diag(const char* host,int strategy,int status,DWORD error,const char* phase){
    AcquireSRWLockExclusive(&g_bp_diag_lock);char* line=g_bp_diag[g_bp_diag_count++%40];
    snprintf(line,224,"t=%.1f phase=%s host=%.95s route=%d HTTP=%d WinHTTP=%lu",now_sec(),phase,host,strategy,status,(unsigned long)error);ReleaseSRWLockExclusive(&g_bp_diag_lock);
}
static bool bp_probe_due(int state,double now,double last){return state==BPS_IDLE||(state==BPS_FAIL&&now-last>=10.);}

// ---------------- DNS (DoH JSON → system resolver fallback) ----------------
struct DnsEnt { char host[128]; u32 ip[8]; int n; double exp; };
static DnsEnt g_dns[48]; static int g_ndns; static SRWLOCK g_dns_lock = SRWLOCK_INIT; static double g_doh_down_until;
static bool dns_bogon(u32 be) {
    u32 a = ntohl(be); u8 b0 = (u8)(a >> 24), b1 = (u8)(a >> 16);
    return b0 == 0 || b0 == 10 || b0 == 127 || (b0 == 100 && (b1 & 0xC0) == 64) || (b0 == 169 && b1 == 254) || (b0 == 172 && (b1 & 0xF0) == 16) || (b0 == 192 && b1 == 168) || b0 >= 224;
}
static int dns_doh(const char* host, u32* out, int cap, int* ttl) {
    static const char* srv[] = { "https://dns.google/resolve?type=A&name=", "https://cloudflare-dns.com/dns-query?type=A&name=" };
    for (int k = 0; k < 2; k++) {
        Str u = {}; u.add(srv[k]); url_enc(&u, host);
        HttpRes r; bool ok = http_do("GET", u.c(), "Accept: application/dns-json\r\n", 0, 0, &r, 0, 0, 0, 0, 2500); u.free_();
        int n = 0;
        if (ok && r.status == 200) {
            JDoc d = {}; 
            if (jparse(&d, r.body, r.len) && jnum(jget(d.root, "Status"), -1) == 0) JFOR(a, jget(d.root, "Answer")) {
                if ((int)jnum(jget(a, "type"), 0) != 1 || n >= cap) continue;
                IN_ADDR ia; if (inet_pton(AF_INET, jstr(jget(a, "data")), &ia) == 1 && !dns_bogon(ia.s_addr)) { out[n++] = ia.s_addr; *ttl = (int)jnum(jget(a, "TTL"), 300); }
            }
            d.free_();
        }
        http_free(&r);
        if (n) return n;
    }
    return 0;
}
static int dns_resolve(const char* host, u32* out, int cap) {
    IN_ADDR lit; if (inet_pton(AF_INET, host, &lit) == 1) { out[0] = lit.s_addr; return 1; }
    double now = now_sec();
    AcquireSRWLockShared(&g_dns_lock);
    for (int i = 0; i < g_ndns; i++) if (!_stricmp(g_dns[i].host, host) && g_dns[i].exp > now) { int n = Min(cap, g_dns[i].n); memcpy(out, g_dns[i].ip, 4 * n); ReleaseSRWLockShared(&g_dns_lock); return n; }
    ReleaseSRWLockShared(&g_dns_lock);
    int n = 0, ttl = 600;
    if (now >= g_doh_down_until) { n = dns_doh(host, out, cap, &ttl); if (!n) g_doh_down_until = now + 120; }
    if (!n) {
        ADDRINFOA hints = {}, *res = 0; hints.ai_family = AF_INET; hints.ai_socktype = SOCK_STREAM;
        if (!getaddrinfo(host, 0, &hints, &res)) {
            for (ADDRINFOA* a = res; a && n < cap; a = a->ai_next) { u32 ip = ((sockaddr_in*)a->ai_addr)->sin_addr.s_addr; if (!dns_bogon(ip)) out[n++] = ip; }
            freeaddrinfo(res);
        }
        ttl = 300;
    }
    if (n) {
        AcquireSRWLockExclusive(&g_dns_lock);
        int slot = -1; for (int i = 0; i < g_ndns; i++) if (!_stricmp(g_dns[i].host, host)) slot = i;
        if (slot < 0) { if (g_ndns < COUNT(g_dns)) slot = g_ndns++; else { slot = 0; for (int i = 1; i < g_ndns; i++) if (g_dns[i].exp < g_dns[slot].exp) slot = i; } }
        DnsEnt* e = &g_dns[slot]; scopy(e->host, sizeof e->host, host); e->n = Min(n, 8); memcpy(e->ip, out, 4 * e->n); e->exp = now + Clamp(ttl, 120, 3600);
        ReleaseSRWLockExclusive(&g_dns_lock);
    }
    return n;
}

// ---------------- sockets ----------------
static bool bp_send_all(SOCKET s, const void* p, int n) {
    const char* c = (const char*)p;
    while (n > 0) { int k = send(s, c, n, 0); if (k <= 0) return false; c += k; n -= k; }
    return true;
}
static void bp_timeouts(SOCKET s, int ms) { DWORD t = (DWORD)ms; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&t, sizeof t); setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char*)&t, sizeof t); }
static SOCKET bp_tcp_connect(u32 ip, int port, int timeout_ms) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP); if (s == INVALID_SOCKET) return s;
    u_long nb = 1; ioctlsocket(s, FIONBIO, &nb);
    sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_port = htons((u_short)port); a.sin_addr.s_addr = ip;
    bool ok = connect(s, (sockaddr*)&a, sizeof a) == 0;
    if (!ok && WSAGetLastError() == WSAEWOULDBLOCK) {
        fd_set ws, es; FD_ZERO(&ws); FD_ZERO(&es); FD_SET(s, &ws); FD_SET(s, &es);
        timeval tv = { timeout_ms / 1000, (timeout_ms % 1000) * 1000 };
        if (select(0, 0, &ws, &es, &tv) == 1 && FD_ISSET(s, &ws)) { int err = 0; int l = sizeof err; getsockopt(s, SOL_SOCKET, SO_ERROR, (char*)&err, &l); ok = err == 0; }
    }
    if (!ok) { closesocket(s); return INVALID_SOCKET; }
    nb = 0; ioctlsocket(s, FIONBIO, &nb);
    int one = 1; setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&one, sizeof one);
    return s;
}
// reads until "\r\n\r\n"; returns header length (incl. terminator) or 0; *got = bytes in buf
static int bp_read_head(SOCKET s, char* buf, int cap, int* got) {
    int n = 0;
    while (n < cap - 1) {
        int k = recv(s, buf + n, cap - 1 - n, 0); if (k <= 0) return 0;
        n += k; buf[n] = 0;
        char* e = strstr(buf, "\r\n\r\n"); if (e) { *got = n; return (int)(e - buf) + 4; }
    }
    return 0;
}
static bool bp_host_allowed(const char* h) {
    wchar_t w[256]; int i = 0; for (; h[i] && i < 255; i++) w[i] = (wchar_t)(u8)h[i]; w[i] = 0;
    return net_is_sc_host(w);
}

// ---------------- TLS ClientHello desync ----------------
// offset of the SNI host name inside a ClientHello record (or -1)
static int tls_sni_offset(const u8* d, int n, int* hlen) {
    if (n < 9 || d[0] != 0x16 || d[1] != 3 || d[5] != 1) return -1;
    int rl = (d[3] << 8) | d[4]; const u8* e = d + Min(n, 5 + rl); const u8* p = d + 9;
    if (e - p < 35) return -1;
    p += 34; p += 1 + p[0];
    if (p + 2 > e) return -1;
    p += 2 + ((p[0] << 8) | p[1]);
    if (p + 1 > e) return -1;
    p += 1 + p[0];
    if (p + 2 > e) return -1;
    const u8* xe = p + 2 + ((p[0] << 8) | p[1]); p += 2; if (xe > e) xe = e;
    while (p + 4 <= xe) {
        int ty = (p[0] << 8) | p[1], len = (p[2] << 8) | p[3];
        if (ty == 0) { const u8* q = p + 4; if (len < 5 || q + 5 > xe) return -1; int nl = (q[3] << 8) | q[4]; if (q + 5 + nl > xe) return -1; *hlen = nl; return (int)(q + 5 - d); }
        p += 4 + len;
    }
    return -1;
}
// split the first TLS record at absolute offset `at` into two records; returns new length (n + 5) or 0
static int tls_rec_split(const u8* d, int n, int at, u8* out) {
    if(n<5||d[0]!=0x16||d[1]!=3)return 0;
    int rl = (d[3] << 8) | d[4], k = at - 5;
    if (k <= 0 || k >= rl || 5 + rl > n) return 0;
    memcpy(out, d, 3); out[3] = (u8)(k >> 8); out[4] = (u8)k; memcpy(out + 5, d + 5, k);
    u8* q = out + 5 + k; memcpy(q, d, 3); q[3] = (u8)((rl - k) >> 8); q[4] = (u8)(rl - k); memcpy(q + 5, d + 5 + k, rl - k);
    memcpy(q + 5 + rl - k, d + 5 + rl, n - 5 - rl);
    return n + 5;
}
static bool bp_send_split(SOCKET s, const u8* d, int n, int at) {
    if (at <= 0 || at >= n) return bp_send_all(s, d, n);
    if (!bp_send_all(s, d, at)) return false;
    Sleep(2); // let the first segment leave on its own
    return bp_send_all(s, d + at, n - at);
}
static bool bp_send_disorder(SOCKET s, const u8* d, int n, int at) {
    if (at <= 0 || at >= n) return bp_send_all(s, d, n);
    int ttl = 0, l = sizeof ttl; if (getsockopt(s, IPPROTO_IP, IP_TTL, (char*)&ttl, &l) || ttl <= 1) ttl = 128;
    int low = 1; setsockopt(s, IPPROTO_IP, IP_TTL, (const char*)&low, sizeof low);
    bool ok = bp_send_all(s, d, at);  // this segment dies at the first hop and is retransmitted later, after the rest
    Sleep(3);
    setsockopt(s, IPPROTO_IP, IP_TTL, (const char*)&ttl, sizeof ttl);
    return ok && bp_send_all(s, d + at, n - at);
}
static bool bp_send_hello(SOCKET s, const u8* d, int n, int strategy) {
    int hl = 0, sni = tls_sni_offset(d, n, &hl);
    if (strategy == BP_NONE || sni < 0 || n > 16384) return bp_send_all(s, d, n);
    int at = sni + Min(2, Max(1, hl / 2));     // inside the host name
    u8 buf[16384 + 64]; int m;
    switch (strategy) {
        case BP_SPLIT: return bp_send_split(s, d, n, at);
        case BP_DISORDER: return bp_send_disorder(s, d, n, 1);
        case BP_TLSREC: m = tls_rec_split(d, n, at, buf); return m ? bp_send_all(s, buf, m) : bp_send_all(s, d, n);
        case BP_TLSREC_SPLIT: m = tls_rec_split(d, n, at, buf); return m ? bp_send_split(s, buf, m, at + 3) : bp_send_split(s, d, n, at);
        case BP_DISORDER_TLSREC: m = tls_rec_split(d, n, at, buf); return m ? bp_send_disorder(s, buf, m, 1) : bp_send_disorder(s, d, n, 1);
    }
    return bp_send_all(s, d, n);
}

// ---------------- upstream (user's proxy) ----------------
struct BpUp { bool socks; char host[128], user[64], pass[64]; int port; };
static bool bp_parse_upstream(const char* spec, BpUp* u) {
    memset(u, 0, sizeof *u); while (*spec == ' ') spec++;
    if (!spec[0]) return false;
    const char* p = spec;
    if (!_strnicmp(p, "socks5h://", 10)) { u->socks = true; p += 10; } else if (!_strnicmp(p, "socks5://", 9) || !_strnicmp(p, "socks://", 8)) { u->socks = true; p = strstr(p, "//") + 2; }
    else if (!_strnicmp(p, "http://", 7)) p += 7; else if (!_strnicmp(p, "https://", 8)) return false;
    const char* at = strrchr(p, '@');
    if (at) { const char* c = (const char*)memchr(p, ':', at - p); int ul = (int)((c ? c : at) - p); scopy(u->user, Min(ul + 1, 64), p); if (c) scopy(u->pass, Min((int)(at - c), 64), c + 1); p = at + 1; }
    const char* c = strrchr(p, ':'); if (!c || c == p) return false;
    scopy(u->host, Min((int)(c - p) + 1, 128), p); u->port = atoi(c + 1);
    char* sl = strchr(u->host, '/'); if (sl) *sl = 0;
    return u->port > 0 && u->port < 65536 && u->host[0];
}
static bool bp_recv_n(SOCKET s, u8* b, int n) { while (n > 0) { int k = recv(s, (char*)b, n, 0); if (k <= 0) return false; b += k; n -= k; } return true; }
static SOCKET bp_connect_upstream(const BpUp* u, const char* host, int port) {
    u32 ips[8]; int n = 0;
    { IN_ADDR lit; if (inet_pton(AF_INET, u->host, &lit) == 1) { ips[0] = lit.s_addr; n = 1; }
      else { ADDRINFOA hints = {}, *res = 0; hints.ai_family = AF_INET; hints.ai_socktype = SOCK_STREAM;
             if (!getaddrinfo(u->host, 0, &hints, &res)) { for (ADDRINFOA* a = res; a && n < 8; a = a->ai_next) ips[n++] = ((sockaddr_in*)a->ai_addr)->sin_addr.s_addr; freeaddrinfo(res); } } }
    SOCKET s = INVALID_SOCKET;
    for (int i = 0; i < n && s == INVALID_SOCKET; i++) s = bp_tcp_connect(ips[i], u->port, 8000);
    if (s == INVALID_SOCKET) return s;
    bp_timeouts(s, 15000);
    int hl = (int)strlen(host); bool ok = false;
    if (u->socks) {
        u8 b[600]; bool auth = u->user[0] != 0;
        b[0] = 5; b[1] = auth ? 2 : 1; b[2] = 0; b[3] = 2;
        if (bp_send_all(s, b, auth ? 4 : 3) && bp_recv_n(s, b, 2) && b[0] == 5 && b[1] != 0xFF) {
            bool authed = b[1] == 0;
            if (b[1] == 2 && auth) {
                int ul = (int)strlen(u->user), pl = (int)strlen(u->pass); int k = 0;
                b[k++] = 1; b[k++] = (u8)ul; memcpy(b + k, u->user, ul); k += ul; b[k++] = (u8)pl; memcpy(b + k, u->pass, pl); k += pl;
                authed = bp_send_all(s, b, k) && bp_recv_n(s, b, 2) && b[1] == 0;
            }
            if (authed && hl < 256) {
                int k = 0; b[k++] = 5; b[k++] = 1; b[k++] = 0; b[k++] = 3; b[k++] = (u8)hl; memcpy(b + k, host, hl); k += hl; b[k++] = (u8)(port >> 8); b[k++] = (u8)port;
                if (bp_send_all(s, b, k) && bp_recv_n(s, b, 4) && b[1] == 0) {
                    int rest = b[3] == 1 ? 6 : b[3] == 4 ? 18 : -1;
                    if (b[3] == 3 && bp_recv_n(s, b, 1)) rest = b[0] + 2;
                    ok = rest > 0 && bp_recv_n(s, b, rest);
                }
            }
        }
    } else {
        Str q = {}; q.addf("CONNECT %s:%d HTTP/1.1\r\nHost: %s:%d\r\n", host, port, host, port);
        if (u->user[0]) {
            char cred[140]; snprintf(cred, sizeof cred, "%s:%s", u->user, u->pass); char b64[200]; DWORD bl = sizeof b64;
            if (CryptBinaryToStringA((const BYTE*)cred, (DWORD)strlen(cred), CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, b64, &bl)) q.addf("Proxy-Authorization: Basic %s\r\n", b64);
        }
        q.add("\r\n");
        char hb[4096]; int got = 0;
        if (bp_send_all(s, q.c(), q.n)) { int h = bp_read_head(s, hb, sizeof hb, &got); ok = h > 12 && !strncmp(hb + 9, "200", 3); }
        q.free_();
    }
    if (!ok) { closesocket(s); return INVALID_SOCKET; }
    return s;
}

// ---------------- proxy connections ----------------
struct BpConn { SOCKET c; int strategy; bool upstream; };
static void bp_relay(SOCKET a, SOCKET b) {        // a = WinHTTP side, b = server side
    static const int BUF = 65536; char* buf = (char*)xmalloc(BUF);
    bool b_open = true;
    for (;;) {
        fd_set rs; FD_ZERO(&rs); FD_SET(a, &rs); if (b_open) FD_SET(b, &rs);
        timeval tv = { 300, 0 };
        if (select(0, &rs, 0, 0, &tv) <= 0) break;
        if (FD_ISSET(a, &rs)) { int n = recv(a, buf, BUF, 0); if (n <= 0 || !bp_send_all(b, buf, n)) break; }
        if (b_open && FD_ISSET(b, &rs)) { int n = recv(b, buf, BUF, 0); if (n <= 0) { b_open = false; shutdown(a, SD_SEND); } else if (!bp_send_all(a, buf, n)) break; }
    }
    free(buf);
}
static SOCKET bp_open_target(const char* host, int port, bool use_up) {
    if (use_up) {
        BpUp u; AcquireSRWLockShared(&g_bp_lock); bool have = bp_parse_upstream(g_bp_upstream, &u); ReleaseSRWLockShared(&g_bp_lock);
        if (have) return bp_connect_upstream(&u, host, port);
    }
    u32 ips[8]; int n = dns_resolve(host, ips, 8); SOCKET s = INVALID_SOCKET;
    static volatile LONG cursor;unsigned start=(unsigned)InterlockedIncrement(&cursor);double until=now_sec()+6;
    for(int i=0;i<n&&s==INVALID_SOCKET&&now_sec()<until;i++){int ms=Max(100,Min(1800,(int)((until-now_sec())*1000)));s=bp_tcp_connect(ips[(start+i)%n],port,ms);}
    if (s == INVALID_SOCKET && n) LOG("bypass: connect %s:%d failed", host, port);
    return s;
}
static DWORD WINAPI bp_conn_thread(void* p) {
    BpConn* k = (BpConn*)p; SOCKET c = k->c; SOCKET u = INVALID_SOCKET;
    bp_timeouts(c, 20000);
    char head[8192]; int got = 0, hl = bp_read_head(c, head, sizeof head, &got);
    char host[256] = ""; int port = 0;
    if (hl > 0 && !strncmp(head, "CONNECT ", 8)) {
        const char* h = head + 8; const char* sp = strchr(h, ' '); const char* colon = 0;
        for (const char* q = h; sp && q < sp; q++) if (*q == ':') colon = q;
        if (sp && colon) { scopy(host, Min((int)(colon - h) + 1, 256), h); port = atoi(colon + 1); }
    }
    if (!host[0] || port != 443 || !bp_host_allowed(host)) {
        static const char deny[] = "HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"; bp_send_all(c, deny, sizeof deny - 1);
        closesocket(c); free(k); return 0;
    }
    u = bp_open_target(host, port, k->upstream);
    if (u == INVALID_SOCKET) {
        static const char bad[] = "HTTP/1.1 502 Bad Gateway\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"; bp_send_all(c, bad, sizeof bad - 1);
        closesocket(c); free(k); return 0;
    }
    static const char est[] = "HTTP/1.1 200 Connection established\r\n\r\n";
    bool ok = bp_send_all(c, est, sizeof est - 1);
    // first client flight = ClientHello: collect the whole record, then send it desynchronised
    u8 hello[16384 + 16]; int n = Max(0, got - hl); if (n > 0) memcpy(hello, head + hl, n);
    while (ok) {
        if (n >= 5 && hello[0] == 0x16) { int need = 5 + ((hello[3] << 8) | hello[4]); if (n >= need || need > (int)sizeof hello - 16) break; }
        else if (n >= 5) break;
        int r = recv(c, (char*)hello + n, (int)sizeof hello - 16 - n, 0); if (r <= 0) { ok = false; break; } n += r;
    }
    if (ok && n > 0) ok = k->upstream ? bp_send_all(u, hello, n) : bp_send_hello(u, hello, n, k->strategy);
    if (ok) { bp_timeouts(c, 0); bp_timeouts(u, 0); bp_relay(c, u); }
    closesocket(u); closesocket(c); free(k); return 0;
}
static DWORD WINAPI bp_accept_thread(void* p) {
    BpListener* L = (BpListener*)p;
    while (!L->stop) {
        SOCKET c = accept(L->s, 0, 0);
        if (c == INVALID_SOCKET) { if (L->stop) break; Sleep(20); continue; }
        BpConn* k = (BpConn*)xcalloc(sizeof(BpConn)); k->c = c;
        k->strategy = L->dynamic ? (g_bp_mode == 1 ? BP_NONE : L->override_strategy>=0?(int)L->override_strategy:(int)g_bp_strategy) : L->strategy;
        AcquireSRWLockShared(&g_bp_lock); k->upstream = L->dynamic ? g_bp_upstream[0] != 0 : L->upstream; ReleaseSRWLockShared(&g_bp_lock);
        HANDLE t = CreateThread(0, 256 * 1024, bp_conn_thread, k, STACK_SIZE_PARAM_IS_A_RESERVATION, 0);
        if (t) CloseHandle(t); else { closesocket(c); free(k); }
    }
    return 0;
}
static BpListener* bp_listen(int strategy, bool upstream, bool dynamic = false) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP); if (s == INVALID_SOCKET) return 0;
    sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); a.sin_port = 0;
    int len = sizeof a;
    if (bind(s, (sockaddr*)&a, sizeof a) || listen(s, 64) || getsockname(s, (sockaddr*)&a, &len)) { closesocket(s); return 0; }
    BpListener* L = (BpListener*)xcalloc(sizeof(BpListener)); L->s = s; L->port = ntohs(a.sin_port); L->strategy = strategy; L->upstream = upstream; L->dynamic = dynamic;L->override_strategy=-1;
    L->th = CreateThread(0, 128 * 1024, bp_accept_thread, L, STACK_SIZE_PARAM_IS_A_RESERVATION, 0);
    if (!L->th) { closesocket(s); free(L); return 0; }
    return L;
}
static void bp_listen_stop(BpListener* L) {
    if (!L) return;
    L->stop = 1; closesocket(L->s);
    if (WaitForSingleObject(L->th, 3000) == WAIT_OBJECT_0) { CloseHandle(L->th); free(L); } // else leak: thread still exiting
}
static HINTERNET bp_session(int port, bool decompress = true) {
    wchar_t px[64]; swprintf(px, 64, L"127.0.0.1:%d", port);
    HINTERNET h = WinHttpOpen(BP_UA, WINHTTP_ACCESS_TYPE_NAMED_PROXY, px, L"<local>", 0);
    if (!h) return 0;
    DWORD v = 0; WinHttpSetOption(h, 133 /*Match probe and production: HTTP/1.1*/, &v, sizeof v);
    if (decompress) { v = 0x3; WinHttpSetOption(h, 118 /*DECOMPRESSION*/, &v, sizeof v); }   // media hosts: never (nothing to gain)
    v = 0x00000800 | 0x00002000; WinHttpSetOption(h, WINHTTP_OPTION_SECURE_PROTOCOLS, &v, sizeof v);
    WinHttpSetTimeouts(h, 10000, 12000, 20000, 30000);
    return h;
}
static HINTERNET scnet_session(const wchar_t* whost) {
    char host[96]; int i = 0; for (; whost[i] && i < 95; i++) { wchar_t c = whost[i]; host[i] = (char)(c >= 'A' && c <= 'Z' ? c + 32 : c < 128 ? c : '_'); } host[i] = 0;
    HINTERNET hs = 0;
    AcquireSRWLockShared(&g_bp_hosts_lock);
    for (int k = 0; k < g_bp_nhosts; k++) if (!strcmp(g_bp_hosts[k].host, host)) { hs = g_bp_hosts[k].hs; break; }
    ReleaseSRWLockShared(&g_bp_hosts_lock);
    if (hs) return hs;
    AcquireSRWLockExclusive(&g_bp_hosts_lock);
    for (int k = 0; k < g_bp_nhosts; k++) if (!strcmp(g_bp_hosts[k].host, host)) { hs = g_bp_hosts[k].hs; break; }
    if (!hs && g_bp_nhosts < COUNT(g_bp_hosts)) {
        BpListener* L = bp_listen(BP_NONE, false, true);
        bool api = !strcmp(host, "api-v2.soundcloud.com") || !strcmp(host, "soundcloud.com") || !strcmp(host, "a-v2.sndcdn.com") || !strcmp(host, "api.soundcloud.com");
        HINTERNET h = L ? bp_session(L->port, api) : 0;
        if (h) { BpHost* b = &g_bp_hosts[g_bp_nhosts++]; scopy(b->host, sizeof b->host, host); b->L = L; b->hs = hs = h; }
        else if (L) bp_listen_stop(L);
    }
    ReleaseSRWLockExclusive(&g_bp_hosts_lock);
    return hs ? hs : g_hs_sc;
}
// after the route changed: fresh sessions (old pooled tunnels used the previous route); old handles stay valid for in-flight requests
static void scnet_renew_sessions() {
    AcquireSRWLockExclusive(&g_bp_hosts_lock);
    for (int k = 0; k < g_bp_nhosts; k++) {
        const char* n = g_bp_hosts[k].host; bool api = !strcmp(n, "api-v2.soundcloud.com") || !strcmp(n, "soundcloud.com") || !strcmp(n, "a-v2.sndcdn.com") || !strcmp(n, "api.soundcloud.com");
        HINTERNET h = bp_session(g_bp_hosts[k].L->port, api); if (h) g_bp_hosts[k].hs = h;
    }
    if (g_bp_main) { HINTERNET h = bp_session(g_bp_main->port); if (h) g_hs_sc = h; }
    ReleaseSRWLockExclusive(&g_bp_hosts_lock);
}
static BOOL CALLBACK bp_init_once(PINIT_ONCE, void*, void**) {
    WSADATA wd; if (WSAStartup(MAKEWORD(2, 2), &wd)) return TRUE;
    g_bp_ready = CreateEventW(0, TRUE, TRUE, 0);
    g_bp_main = bp_listen(BP_NONE, false, true);
    if (g_bp_main) { g_hs_sc = bp_session(g_bp_main->port); g_sc_session_fn = scnet_session;g_sc_failure_fn=bp_http_failed; }
    LOG("bypass proxy on port %d", g_bp_main ? g_bp_main->port : 0);
    return TRUE;
}
static bool scnet_ensure() { InitOnceExecuteOnce(&g_bp_once, bp_init_once, 0, 0); return g_hs_sc != 0; }

// ---------------- probing ----------------
static void bp_set_status(const wchar_t* fmt, ...) {
    wchar_t b[200]; va_list a; va_start(a, fmt); vswprintf(b, 200, fmt, a); va_end(a);
    AcquireSRWLockExclusive(&g_bp_lock); wcopy(g_bp_status, COUNT(g_bp_status), b); ReleaseSRWLockExclusive(&g_bp_lock);
}
static void bp_get_status(wchar_t* out, int cap) { AcquireSRWLockShared(&g_bp_lock); wcopy(out, cap, g_bp_status); ReleaseSRWLockShared(&g_bp_lock); }
struct BpMeter { double t0, limit; size_t bytes, cap; };
static bool bp_meter_sink(void* ctx, const u8*, size_t n, i64, int status) {
    BpMeter* m = (BpMeter*)ctx; m->bytes += n;
    return status == 200 && m->bytes < m->cap && now_sec() - m->t0 < m->limit;
}
// one probe request through a throwaway listener: never pooled, never shared between hosts
static bool bp_probe_get(int strategy, bool upstream, const char* url, const char* hdrs, HttpRes* r, HttpSink sink, void* ctx, int timeout) {
    memset(r, 0, sizeof *r);
    BpListener* L = bp_listen(strategy, upstream); if (!L) return false;
    HINTERNET h = bp_session(L->port); bool ok = false;
    if (h) {
        DWORD off = 0; WinHttpSetOption(h, 118 /*DECOMPRESSION: measure bytes on the wire*/, &off, sizeof off);
        WinHttpSetOption(h, 133 /*no HTTP/2*/, &off, sizeof off);
        t_hs_override = h; t_no_keepalive = true;
        ok = http_do("GET", url, hdrs, 0, 0, r, sink, ctx, 0, 0, timeout);
        t_hs_override = 0; t_no_keepalive = false; WinHttpCloseHandle(h);
    }
    bp_listen_stop(L);
    return ok;
}
static bool bp_answered(const HttpRes* r) { return r->status > 0 && r->status != 421 && r->status != 502 ; }
// true when SoundCloud web, API and audio CDN all answer through `strategy` (or the user's proxy)
// Probe the service path, not an unrelated homepage/script download. CDN root 403/404 can be normal.
static bool bp_probe(int strategy,bool upstream,wchar_t* why,int whycap){
    HttpRes r={};bool api=bp_probe_get(strategy,upstream,"https://api-v2.soundcloud.com/",0,&r,0,0,3500)&&bp_answered(&r);
    bp_diag("api-v2.soundcloud.com",strategy,r.status,r.err,"probe-api");http_free(&r);
    if(!api){wcopy(why,whycap,L"API недоступен: сеть, фильтрация или ответ сервера. Сохраните отчёт.");return false;}
    bool cdn=bp_probe_get(strategy,upstream,"https://playback.media-streaming.soundcloud.cloud/",0,&r,0,0,3500)&&bp_answered(&r);
    bp_diag("playback.media-streaming.soundcloud.cloud",strategy,r.status,r.err,"probe-cdn");http_free(&r);
    if(!cdn)wcopy(why,whycap,L"Нет соединения с аудиосервером. Нужен отчёт из этой сети.");
    return api&&cdn;
}
static DWORD WINAPI bp_probe_thread(void*) {
    bool up; AcquireSRWLockShared(&g_bp_lock); up = g_bp_upstream[0] != 0; ReleaseSRWLockShared(&g_bp_lock);
    wchar_t why[120] = L""; int found = -1;
    if (up) {
        g_bp_steps = 1; g_bp_step = 1;
        if (bp_probe(BP_NONE, true, why, COUNT(why))) found = BP_NONE;
        if (found >= 0) bp_set_status(L"Работает через ваш прокси");
        else bp_set_status(L"Прокси не помог: %s", why);
    } else if (g_bp_mode == 1) {
        g_bp_steps = 1; g_bp_step = 1;
        if (bp_probe(BP_NONE, false, why, COUNT(why))) found = BP_NONE;
        if (found >= 0) bp_set_status(L"Обход выключен, SoundCloud доступен напрямую");
        else bp_set_status(L"Обход выключен: %s", why);
    } else {
        int order[BP_COUNT + 1], n = 0, cur = (int)g_bp_strategy;
        order[n++] = cur; for (int i = 0; i < BP_COUNT; i++) if (i != cur) order[n++] = i;
        g_bp_steps = n;
        for (int i = 0; i < n && found < 0; i++) {
            g_bp_step = i + 1; InterlockedExchange(&g_bp_dirty, 1);
            wchar_t w2[120]; if (bp_probe(order[i], false, w2, COUNT(w2))) found = order[i]; else if (!why[0]) wcopy(why, COUNT(why), w2);
        }
        if (found >= 0) {
            InterlockedExchange(&g_bp_strategy, found);
            if (found == BP_NONE) bp_set_status(L"SoundCloud доступен напрямую — обход не нужен");
            else bp_set_status(L"Маршрут API/CDN доступен · %s", g_bp_names[found]);
        } else bp_set_status(L"Не удалось подключиться: %s", why);
    }
    // drop pooled connections so the new route applies to everything
    scnet_renew_sessions();
    g_bp_probe_at = now_sec();
    InterlockedExchange(&g_bp_state, found >= 0 ? BPS_OK : BPS_FAIL); InterlockedExchange(&g_bp_dirty, 1);
    LOG("bypass probe: found %d", found);
    SetEvent(g_bp_ready);
    if (g_hwnd) PostMessageW(g_hwnd, WM_NULL, 0, 0);
    return 0;
}
static void scnet_probe(bool force) {
    if (!scnet_ensure()) return;
    LONG cur = g_bp_state;
    if (cur == BPS_PROBING || (!force && cur == BPS_OK)) return;
    if (InterlockedCompareExchange(&g_bp_state, BPS_PROBING, cur) != cur) return;
    g_bp_step = 0; ResetEvent(g_bp_ready); InterlockedExchange(&g_bp_dirty, 1);
    HANDLE t = CreateThread(0, 256 * 1024, bp_probe_thread, 0, STACK_SIZE_PARAM_IS_A_RESERVATION, 0);
    if (t) CloseHandle(t); else { InterlockedExchange(&g_bp_state, BPS_FAIL); SetEvent(g_bp_ready); }
}
// SoundCloud requests wait for a running check so they use the chosen route
static void scnet_wait(DWORD ms=90000){
    if(!scnet_ensure())return;
    if(bp_probe_due((int)g_bp_state,now_sec(),g_bp_probe_at))scnet_probe(true);
    if(g_bp_ready)WaitForSingleObject(g_bp_ready,ms);
}
// a network-level failure on the SoundCloud path: re-check the route (rate-limited)
static bool scnet_failed_now() { return g_bp_state == BPS_FAIL; }
static void scnet_failed(){if(g_bp_state!=BPS_PROBING&&(g_bp_state==BPS_IDLE||now_sec()-g_bp_probe_at>10))scnet_probe(true);}
// Per-host recovery changes only the local SC route. No certificate checks or OS settings are weakened.
static void bp_http_failed(const wchar_t* whost,DWORD error,int status){
    char host[96];int i=0;for(;whost[i]&&i<95;i++)host[i]=(char)(whost[i]>='A'&&whost[i]<='Z'?whost[i]+32:whost[i]);host[i]=0;
    bp_diag(host,(int)g_bp_strategy,status,error,"request-failure");
    bool upstream;AcquireSRWLockShared(&g_bp_lock);upstream=g_bp_upstream[0]!=0;ReleaseSRWLockShared(&g_bp_lock);
    if(!error||g_bp_mode==1||upstream||g_bp_state==BPS_PROBING)return;
    AcquireSRWLockExclusive(&g_bp_hosts_lock);
    if(now_sec()-g_bp_last_adapt>=.5){
        for(int k=0;k<g_bp_nhosts;k++)if(!strcmp(g_bp_hosts[k].host,host)){
            BpHost* b=&g_bp_hosts[k];int previous=b->L->override_strategy>=0?(int)b->L->override_strategy:(int)g_bp_strategy;
            int next=(previous+1)%BP_COUNT;InterlockedExchange(&b->L->override_strategy,next);
            bool api=!strcmp(host,"api-v2.soundcloud.com")||!strcmp(host,"soundcloud.com")||!strcmp(host,"a-v2.sndcdn.com")||!strcmp(host,"api.soundcloud.com");
            HINTERNET h=bp_session(b->L->port,api);if(h)b->hs=h;g_bp_last_adapt=now_sec();bp_diag(host,next,0,error,"next-host-route");break;
        }
    }
    ReleaseSRWLockExclusive(&g_bp_hosts_lock);
}
static bool scnet_report(wchar_t* out,int cap){
    wchar_t* desktop=0;if(FAILED(SHGetKnownFolderPath(FOLDERID_Desktop,0,0,&desktop)))return false;
    SYSTEMTIME st;GetLocalTime(&st);swprintf(out,cap,L"%s\\Plavno-SoundCloud-%04d%02d%02d-%02d%02d%02d.txt",desktop,st.wYear,st.wMonth,st.wDay,st.wHour,st.wMinute,st.wSecond);CoTaskMemFree(desktop);
    Str text={};text.add("Plavno SoundCloud network diagnostics v2\nContains no account tokens, passwords, proxy addresses, listening history or profile keys.\n");
    bool proxy;AcquireSRWLockShared(&g_bp_lock);proxy=g_bp_upstream[0]!=0;ReleaseSRWLockShared(&g_bp_lock);
    text.addf("Mode=%ld State=%ld GlobalRoute=%ld OwnProxyConfigured=%s\n",g_bp_mode,g_bp_state,g_bp_strategy,proxy?"yes":"no");
    AcquireSRWLockShared(&g_bp_diag_lock);unsigned first=g_bp_diag_count>40?g_bp_diag_count-40:0;for(unsigned j=first;j<g_bp_diag_count;j++)text.addf("%s\n",g_bp_diag[j%40]);ReleaseSRWLockShared(&g_bp_diag_lock);
    bool ok=file_write_all(out,text.c(),text.n);text.free_();return ok;
}
