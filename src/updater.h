// Plavno — проверка обновлений через GitHub Releases (Pozzivator/Plavno)
#pragma once

#define PLAVNO_VERSION      "2.6.2"
#define PLAVNO_VERSION_W    L"2.6.2"
#define PLAVNO_RELEASES_API "https://api.github.com/repos/Pozzivator/Plavno/releases/latest"
#define PLAVNO_RELEASES_URL "https://github.com/Pozzivator/Plavno/releases/latest"

enum { UPD_IDLE, UPD_CHECKING, UPD_LATEST, UPD_AVAILABLE, UPD_NO_RELEASES, UPD_ERR };

struct UpdState {
    int  state;
    bool auto_started;
    char latest_tag[48];
    char release_url[256];
};
static UpdState g_upd = {};

static int upd_cmp_ver(const char* a, const char* b) {
    if (!a) a = "";
    if (!b) b = "";
    if (*a == 'v' || *a == 'V') a++;
    if (*b == 'v' || *b == 'V') b++;
    for (int i = 0; i < 3; i++) {
        int va = 0, vb = 0;
        while (*a >= '0' && *a <= '9') { va = va * 10 + (*a - '0'); a++; }
        while (*b >= '0' && *b <= '9') { vb = vb * 10 + (*b - '0'); b++; }
        if (va != vb) return va > vb ? 1 : -1;
        if (*a == '.') a++;
        if (*b == '.') b++;
    }
    return 0;
}

struct UpdJob : Job {
    bool manual;
    int  status;
    char tag[48];
    char url[256];
};

static void upd_run(Job* jb) {
    UpdJob* j = (UpdJob*)jb;
    HttpRes r = {};
    const char* hdr = "Accept: application/vnd.github+json\r\nUser-Agent: Plavno/" PLAVNO_VERSION "\r\n";
    if (!http_do("GET", PLAVNO_RELEASES_API, hdr, 0, 0, &r, 0, 0, 0, 0, 8000)) {
        j->status = 0;
        http_free(&r);
        return;
    }
    j->status = r.status;
    if (r.status == 200 && r.body && r.len) {
        JDoc d = {};
        if (jparse(&d, r.body, r.len) && d.root) {
            scopy(j->tag, sizeof j->tag, jstr(jget(d.root, "tag_name"), ""));
            scopy(j->url, sizeof j->url, jstr(jget(d.root, "html_url"), PLAVNO_RELEASES_URL));
        }
        d.free_();
    }
    http_free(&r);
}

static void upd_done(Job* jb) {
    UpdJob* j = (UpdJob*)jb;
    if (j->status == 200 && j->tag[0]) {
        scopy(g_upd.latest_tag, sizeof g_upd.latest_tag, j->tag);
        scopy(g_upd.release_url, sizeof g_upd.release_url, j->url[0] ? j->url : PLAVNO_RELEASES_URL);
        if (upd_cmp_ver(j->tag, PLAVNO_VERSION) > 0) {
            g_upd.state = UPD_AVAILABLE;
            wchar_t* wt = wdup_utf8(j->tag);
            wchar_t msg[160];
            swprintf(msg, 160, L"Доступно обновление Плавно %s", wt);
            free(wt);
            toast(msg, I_DOWNLOAD, false, 4.5);
        } else {
            g_upd.state = UPD_LATEST;
            if (j->manual) toast(L"У вас последняя версия Плавно", I_CHECK);
        }
    } else if (j->status == 404) {
        g_upd.state = UPD_NO_RELEASES;
        if (j->manual) toast(L"На GitHub пока нет опубликованных релизов", I_REFRESH);
    } else {
        g_upd.state = UPD_ERR;
        if (j->manual) toast(L"Не удалось проверить обновления", I_REFRESH, true);
    }
    request_redraw();
}

static void upd_check(bool manual) {
    if (g_upd.state == UPD_CHECKING) return;
    g_upd.state = UPD_CHECKING;
    UpdJob* j = job_new<UpdJob>(upd_run, upd_done);
    j->manual = manual;
    job_submit(j, &g_pool_api);
    request_redraw();
}

static void upd_open_release() {
#ifndef __linux__
    const char* u = g_upd.release_url[0] ? g_upd.release_url : PLAVNO_RELEASES_URL;
    wchar_t* wu = wdup_utf8(u);
    ShellExecuteW(0, L"open", wu, 0, 0, SW_SHOWNORMAL);
    free(wu);
#endif
}

static void upd_auto_tick() {
    if (g_upd.auto_started || now_sec() < 10.0) return;
    g_upd.auto_started = true;
    upd_check(false);
}