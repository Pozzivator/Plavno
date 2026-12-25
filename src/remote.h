// Плавно — remote control from a phone on the same home network: a tiny web page served by the app.
// Off by default. Every request needs the secret key from the link; only private (LAN) addresses are served.
// The server threads never touch the player: commands are posted to the window, state is a snapshot.
#pragma once
#include <iphlpapi.h>
#include "qr.h"

#define WM_APP_REMOTE (WM_APP + 63) // wParam: RC_*, lParam: value
enum { RC_TOGGLE = 1, RC_NEXT, RC_PREV, RC_VOLUME, RC_SEEK, RC_LIKE };

static struct RemoteSrv {
    volatile LONG running, clients; SOCKET ls; HANDLE thread; int port; bool failed;
    SRWLOCK lock; char key[40]; char state[4096]; char ip[48];
} g_remote;

static const char REMOTE_PAGE[] = R"HTML(<!doctype html><html lang="ru"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover"><meta name="referrer" content="no-referrer">
<meta name="theme-color" content="#15141b"><title>Плавно — пульт</title><style>
*{box-sizing:border-box;margin:0;padding:0;-webkit-tap-highlight-color:transparent}
body{background:#15141b;color:#f2f0f7;font:16px system-ui,sans-serif;min-height:100dvh;display:flex;justify-content:center}
main{width:100%;max-width:420px;padding:24px 24px calc(24px + env(safe-area-inset-bottom));display:flex;flex-direction:column;gap:18px;justify-content:center}
#cv{width:100%;aspect-ratio:1;border-radius:28px;background:#24222e center/cover no-repeat;box-shadow:0 18px 50px #0008}
h1{font-size:22px;line-height:1.3;overflow-wrap:anywhere}p{color:#a9a4bb}
input[type=range]{width:100%;accent-color:#b4a3f0;height:32px}
.t{display:flex;justify-content:space-between;color:#8d889e;font-size:13px;margin-top:-6px}
.b{display:flex;justify-content:space-between;align-items:center}
button{border:0;background:#24222e;color:#f2f0f7;width:68px;height:68px;border-radius:50%;display:grid;place-items:center;cursor:pointer}
button:active{transform:scale(.93)}#pl{width:86px;height:86px;background:#b4a3f0;color:#1b1826}
svg{width:30px;height:30px;fill:currentColor}#lk.on{color:#ff8fae}#off{color:#ffb4b4;text-align:center}
</style></head><body><main>
<div id="cv"></div><div><h1 id="ti">Подключаюсь…</h1><p id="ar"></p></div>
<div><input id="sk" type="range" min="0" max="1000" value="0" aria-label="Перемотка"><div class="t"><span id="p0">0:00</span><span id="p1">0:00</span></div></div>
<div class="b">
<button id="lk" aria-label="Мне нравится"><svg viewBox="0 0 24 24"><path d="M12 21C5 15 3 12 3 8.500C3 6 5 4 7.500 4c2 0 3.500 1 4.500 2.500C13 5 14.500 4 16.500 4C19 4 21 6 21 8.500c0 3.500-2 6.500-9 12.500z"/></svg></button>
<button id="pv" aria-label="Назад"><svg viewBox="0 0 24 24"><path d="M6 5h2v14H6zM19 5v14L9 12z"/></svg></button>
<button id="pl" aria-label="Пауза или воспроизведение"><svg viewBox="0 0 24 24"><path id="ic" d="M7 4l13 8-13 8z"/></svg></button>
<button id="nx" aria-label="Дальше"><svg viewBox="0 0 24 24"><path d="M16 5h2v14h-2zM5 5l10 7-10 7z"/></svg></button>
</div>
<div><p>Громкость</p><input id="vo" type="range" min="0" max="100" aria-label="Громкость"></div>
<p id="off" hidden>Нет связи с компьютером. Плавно запущено?</p>
</main><script>
const K=new URLSearchParams(location.search).get('k'),$=id=>document.getElementById(id);
let S={},at=0,busy={};
const fmt=s=>{s=Math.max(0,Math.floor(s||0));return Math.floor(s/60)+':'+String(s%60).padStart(2,'0')};
const pos=()=>S.playing?Math.min(S.dur||0,S.pos+(Date.now()-at)/1000):S.pos||0;
function draw(){const p=pos();$('p0').textContent=fmt(busy.sk?$('sk').value/1000*S.dur:p);$('p1').textContent=fmt(S.dur);
 if(!busy.sk)$('sk').value=S.dur?p/S.dur*1000:0}
async function poll(){try{const r=await fetch('/state?k='+K,{cache:'no-store'});if(!r.ok)throw 0;S=await r.json();at=Date.now();$('off').hidden=true;
 $('ti').textContent=S.title||'Ничего не играет';$('ar').textContent=S.artists||'';$('cv').style.backgroundImage=S.cover?'url("'+encodeURI(S.cover)+'")':'none';
 $('ic').setAttribute('d',S.playing?'M7 4h4v16H7zM13 4h4v16h-4z':'M7 4l13 8-13 8z');$('lk').className=S.liked?'on':'';
 if(!busy.vo)$('vo').value=S.volume;draw()}catch(e){$('off').hidden=false}}
async function cmd(c,v){try{await fetch('/cmd?k='+K+'&c='+c+'&v='+(v||0),{method:'POST'})}catch(e){}setTimeout(poll,250)}
$('pl').onclick=()=>cmd(1);$('nx').onclick=()=>cmd(2);$('pv').onclick=()=>cmd(3);$('lk').onclick=()=>cmd(6);
let vt=0;$('vo').oninput=e=>{busy.vo=1;clearTimeout(vt);vt=setTimeout(()=>cmd(4,e.target.value),80)};$('vo').onchange=()=>setTimeout(()=>busy.vo=0,600);
$('sk').oninput=()=>{busy.sk=1;draw()};$('sk').onchange=e=>{cmd(5,Math.round(e.target.value/1000*S.dur));setTimeout(()=>busy.sk=0,600)};
poll();setInterval(()=>{if(!document.hidden)poll()},1500);setInterval(draw,500);
document.addEventListener('visibilitychange',()=>{if(!document.hidden)poll()});
</script></body></html>)HTML";

static bool remote_private(u32 a) { // host byte order
    return (a >> 24) == 10 || (a >> 24) == 127 || (a >> 20) == 0xAC1 || (a >> 16) == 0xC0A8 || (a >> 16) == 0xA9FE;
}
static void remote_send(SOCKET s, const char* data, int n) { while (n > 0) { int k = send(s, data, n, 0); if (k <= 0) return; data += k; n -= k; } }
static void remote_reply(SOCKET s, const char* status, const char* type, const char* body) {
    char h[256]; int bl = (int)strlen(body);
    int hl = snprintf(h, sizeof h, "HTTP/1.1 %s\r\nContent-Type: %s; charset=utf-8\r\nContent-Length: %d\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nConnection: close\r\n\r\n", status, type, bl);
    remote_send(s, h, hl); remote_send(s, body, bl);
}
static bool remote_param(const char* query, const char* name, char* out, int cap) {
    size_t nl = strlen(name); out[0] = 0;
    for (const char* p = query; p && *p;) {
        const char* amp = strchr(p, '&'); size_t len = amp ? (size_t)(amp - p) : strlen(p);
        if (len > nl && !memcmp(p, name, nl) && p[nl] == '=') { int k = (int)Min(len - nl - 1, (size_t)cap - 1); memcpy(out, p + nl + 1, k); out[k] = 0; return true; }
        p = amp ? amp + 1 : 0;
    }
    return false;
}
static void remote_handle(SOCKET c) {
    char req[4096]; int n = 0;
    double until = now_sec() + 5;
    while (n < (int)sizeof req - 1 && now_sec() < until) {
        int k = recv(c, req + n, (int)sizeof req - 1 - n, 0); if (k <= 0) break;
        n += k; req[n] = 0; if (strstr(req, "\r\n\r\n")) break;
    }
    req[n] = 0;
    char method[8], url[1024];
    if (sscanf(req, "%7s %1023s", method, url) != 2) return;
    char* q = strchr(url, '?'); if (q) *q++ = 0;
    char key[64]; remote_param(q, "k", key, sizeof key);
    AcquireSRWLockShared(&g_remote.lock);
    size_t kl = strlen(g_remote.key); unsigned diff = strlen(key) != kl || kl < 16;
    for (size_t i = 0; i < kl && i < strlen(key); i++) diff |= (unsigned)(key[i] ^ g_remote.key[i]);
    ReleaseSRWLockShared(&g_remote.lock);
    if (diff) { remote_reply(c, "403 Forbidden", "text/plain", "Откройте ссылку из настроек Плавно"); return; }
    if (!strcmp(method, "GET") && !strcmp(url, "/")) remote_reply(c, "200 OK", "text/html", REMOTE_PAGE);
    else if (!strcmp(method, "GET") && !strcmp(url, "/state")) {
        char st[sizeof g_remote.state];
        AcquireSRWLockShared(&g_remote.lock); memcpy(st, g_remote.state, sizeof st); ReleaseSRWLockShared(&g_remote.lock);
        remote_reply(c, "200 OK", "application/json", st[0] ? st : "{}");
    } else if (!strcmp(method, "POST") && !strcmp(url, "/cmd")) {
        char cs[8], vs[16]; remote_param(q, "c", cs, sizeof cs); remote_param(q, "v", vs, sizeof vs);
        int code = atoi(cs), val = atoi(vs);
        if (code >= RC_TOGGLE && code <= RC_LIKE) { PostMessageW(g_hwnd, WM_APP_REMOTE, (WPARAM)code, (LPARAM)Max(0, val)); remote_reply(c, "200 OK", "application/json", "{}"); }
        else remote_reply(c, "400 Bad Request", "text/plain", "?");
    } else remote_reply(c, "404 Not Found", "text/plain", "?");
}
static DWORD WINAPI remote_client(void* p) {
    SOCKET c = (SOCKET)p;
    DWORD to = 3000; setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, (const char*)&to, sizeof to); setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, (const char*)&to, sizeof to);
    remote_handle(c);
    shutdown(c, SD_SEND); closesocket(c);
    InterlockedDecrement(&g_remote.clients);
    return 0;
}
static DWORD WINAPI remote_accept(void* p) {
    SOCKET ls = (SOCKET)p;
    for (;;) {
        sockaddr_in a; int al = sizeof a;
        SOCKET c = accept(ls, (sockaddr*)&a, &al);
        if (c == INVALID_SOCKET) { if (!g_remote.running) break; Sleep(100); continue; }
        if (!remote_private(ntohl(a.sin_addr.s_addr)) || g_remote.clients >= 12) { closesocket(c); continue; }
        InterlockedIncrement(&g_remote.clients);
        HANDLE t = CreateThread(0, 256 * 1024, remote_client, (void*)c, STACK_SIZE_PARAM_IS_A_RESERVATION, 0);
        if (t) CloseHandle(t); else { closesocket(c); InterlockedDecrement(&g_remote.clients); }
    }
    return 0;
}
// the address the phone should open: a real Wi-Fi / Ethernet adapter with a gateway wins over virtual ones and VPNs
static void remote_find_ip(char* out, int cap) {
    out[0] = 0;
    ULONG sz = 32 * 1024; IP_ADAPTER_ADDRESSES* aa = (IP_ADAPTER_ADDRESSES*)xmalloc(sz);
    ULONG flags = 0x80 /*GAA_FLAG_INCLUDE_GATEWAYS*/ | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    ULONG r = GetAdaptersAddresses(AF_INET, flags, 0, aa, &sz);
    if (r == ERROR_BUFFER_OVERFLOW) { free(aa); aa = (IP_ADAPTER_ADDRESSES*)xmalloc(sz); r = GetAdaptersAddresses(AF_INET, flags, 0, aa, &sz); }
    int best = 0;
    if (r == NO_ERROR) for (IP_ADAPTER_ADDRESSES* a = aa; a; a = a->Next) {
        if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        for (IP_ADAPTER_UNICAST_ADDRESS* u = a->FirstUnicastAddress; u; u = u->Next) {
            u32 ip = ntohl(((sockaddr_in*)u->Address.lpSockaddr)->sin_addr.s_addr);
            if (!remote_private(ip) || (ip >> 24) == 127 || (ip >> 16) == 0xA9FE) continue;
            int score = 1 + (a->IfType == 6 || a->IfType == 71 ? 2 : 0) + (a->FirstGatewayAddress ? 4 : 0) + ((ip >> 16) == 0xC0A8 ? 1 : 0);
            if (score > best) { best = score; snprintf(out, cap, "%u.%u.%u.%u", ip >> 24, (ip >> 16) & 255, (ip >> 8) & 255, ip & 255); }
        }
    }
    free(aa);
}
static void remote_stop() {
    if (!g_remote.running) return;
    InterlockedExchange(&g_remote.running, 0);
    closesocket(g_remote.ls);
    if (g_remote.thread) { WaitForSingleObject(g_remote.thread, 2000); CloseHandle(g_remote.thread); g_remote.thread = 0; }
    g_remote.port = 0;
}
static bool remote_start() {
    static bool wsa; if (!wsa) { WSADATA wd; if (WSAStartup(MAKEWORD(2, 2), &wd)) return false; wsa = true; }
    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP); if (ls == INVALID_SOCKET) return false;
    BOOL on = TRUE; setsockopt(ls, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&on, sizeof on);
    int port = 0;
    for (int p = 47800; p < 47810; p++) {
        sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_port = htons((u_short)p); a.sin_addr.s_addr = htonl(INADDR_ANY);
        if (!bind(ls, (sockaddr*)&a, sizeof a)) { port = p; break; }
    }
    if (!port || listen(ls, 8)) { closesocket(ls); return false; }
    g_remote.ls = ls; g_remote.port = port; InterlockedExchange(&g_remote.running, 1);
    g_remote.thread = CreateThread(0, 256 * 1024, remote_accept, (void*)ls, STACK_SIZE_PARAM_IS_A_RESERVATION, 0);
    remote_find_ip(g_remote.ip, sizeof g_remote.ip);
    return true;
}
static void remote_new_key() {
    u8 b[12]; BCryptGenRandom(0, b, sizeof b, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    for (int i = 0; i < 12; i++) snprintf(S.remote_key + i * 2, 3, "%02x", b[i]);
    settings_changed();
}
// called every tick: start or stop to match the setting
static void remote_apply() {
    static double retry;
    if (!S.remote) { remote_stop(); g_remote.failed = false; return; }
    if (strlen(S.remote_key) < 16) remote_new_key();
    AcquireSRWLockExclusive(&g_remote.lock); scopy(g_remote.key, sizeof g_remote.key, S.remote_key); ReleaseSRWLockExclusive(&g_remote.lock);
    if (!g_remote.running && now_sec() >= retry) { g_remote.failed = !remote_start(); retry = now_sec() + 10; }
}
static bool remote_url(char* out, int cap) {
    static double at; if (now_sec() - at > 5) { at = now_sec(); remote_find_ip(g_remote.ip, sizeof g_remote.ip); } // Wi-Fi may change
    if (!g_remote.running || !g_remote.ip[0]) return false;
    snprintf(out, cap, "http://%s:%d/?k=%s", g_remote.ip, g_remote.port, S.remote_key);
    return true;
}
