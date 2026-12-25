// Discord Rich Presence over the local IPC pipe of the running Discord client. Off by default.
// All pipe I/O lives on one worker thread, so a busy or hung Discord never stalls the player.
#pragma once
enum { DC_OFF, DC_WAITING, DC_OK, DC_REJECTED };
static struct { SRWLOCK lock; HANDLE ev, th; char id[24]; char* activity; u32 gen; volatile LONG state; } g_dc = { SRWLOCK_INIT };
static bool dc_send(HANDLE p, u32 op, const char* json) {
    u32 n = (u32)strlen(json); u8* b = (u8*)xmalloc(n + 8);
    memcpy(b, &op, 4); memcpy(b + 4, &n, 4); memcpy(b + 8, json, n);
    DWORD w = 0; bool ok = WriteFile(p, b, n + 8, &w, 0) && w == n + 8; free(b); return ok;
}
static bool dc_read_exact(HANDLE p, void* out, u32 n) {
    u8* o = (u8*)out; u32 got = 0;
    for (int spin = 0; got < n; spin++) {
        DWORD avail = 0; if (!PeekNamedPipe(p, 0, 0, 0, &avail, 0)) return false;
        if (!avail) { if (spin > 150) return false; Sleep(20); continue; }
        DWORD r = 0; if (!ReadFile(p, o + got, Min<u32>(avail, n - got), &r, 0) || !r) return false;
        got += r;
    }
    return true;
}
// returns the opcode of the reply (1 = frame, 2 = close), 0 on a broken pipe
static u32 dc_reply(HANDLE p) {
    u32 h[2]; if (!dc_read_exact(p, h, 8) || h[1] > 65536) return 0;
    u8* b = (u8*)xmalloc(h[1] + 1); bool ok = dc_read_exact(p, b, h[1]); free(b); return ok ? h[0] : 0;
}
static DWORD WINAPI dc_thread(void*) {
    HANDLE pipe = INVALID_HANDLE_VALUE; char cur[24] = ""; u32 sent = 0, nonce = 0;
    for (;;) {
        WaitForSingleObject(g_dc.ev, 10000);
        char id[24]; char* act = 0; u32 gen;
        AcquireSRWLockShared(&g_dc.lock); scopy(id, sizeof id, g_dc.id); if (g_dc.activity) act = xstrdup(g_dc.activity); gen = g_dc.gen; ReleaseSRWLockShared(&g_dc.lock);
        if (pipe != INVALID_HANDLE_VALUE && strcmp(id, cur)) { CloseHandle(pipe); pipe = INVALID_HANDLE_VALUE; } // closing also removes the status
        if (!id[0]) { InterlockedExchange(&g_dc.state, DC_OFF); free(act); continue; }
        if (pipe == INVALID_HANDLE_VALUE) {
            for (int i = 0; i < 10 && pipe == INVALID_HANDLE_VALUE; i++) {
                wchar_t name[64]; swprintf(name, 64, L"\\\\.\\pipe\\discord-ipc-%d", i);
                pipe = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, 0, OPEN_EXISTING, 0, 0);
            }
            if (pipe == INVALID_HANDLE_VALUE) { InterlockedExchange(&g_dc.state, DC_WAITING); free(act); continue; }
            char hs[96]; snprintf(hs, sizeof hs, "{\"v\":1,\"client_id\":\"%s\"}", id);
            u32 op = dc_send(pipe, 0, hs) ? dc_reply(pipe) : 0;
            if (op != 1) { CloseHandle(pipe); pipe = INVALID_HANDLE_VALUE; InterlockedExchange(&g_dc.state, op == 2 ? DC_REJECTED : DC_WAITING); free(act); continue; }
            scopy(cur, sizeof cur, id); sent = gen - 1; InterlockedExchange(&g_dc.state, DC_OK);
        }
        if (gen != sent) {
            Str s = {}; s.addf("{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":%u", (unsigned)GetCurrentProcessId());
            if (act) { s.add(",\"activity\":"); s.add(act); }
            s.addf("},\"nonce\":\"%u\"}", ++nonce);
            if (dc_send(pipe, 1, s.c()) && dc_reply(pipe) == 1) sent = gen;
            else { CloseHandle(pipe); pipe = INVALID_HANDLE_VALUE; InterlockedExchange(&g_dc.state, DC_WAITING); }
            s.free_();
            Sleep(4000); // Discord accepts about 5 updates per 20 s; newer states just replace the pending one
        }
        free(act);
    }
}
// id "" = disconnect; activity 0 = connected but nothing shown (paused / stopped)
static void discord_set(const char* id, const char* activity) {
    if (!g_dc.th) {
        if (!id[0]) return;
        g_dc.ev = CreateEventW(0, FALSE, FALSE, 0); if (!g_dc.ev) return;
        g_dc.th = CreateThread(0, 0, dc_thread, 0, 0, 0); if (!g_dc.th) return;
    }
    AcquireSRWLockExclusive(&g_dc.lock);
    bool same = !strcmp(g_dc.id, id) && ((!activity && !g_dc.activity) || (activity && g_dc.activity && !strcmp(activity, g_dc.activity)));
    if (!same) { scopy(g_dc.id, sizeof g_dc.id, id); free(g_dc.activity); g_dc.activity = activity ? xstrdup(activity) : 0; g_dc.gen++; }
    ReleaseSRWLockExclusive(&g_dc.lock);
    if (!same) SetEvent(g_dc.ev);
}
