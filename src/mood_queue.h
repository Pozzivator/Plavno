// Plavno — Semantic Mood Queue Builder
// Understands the vibe/essence of a free-form phrase ("ночная дорога", "дождь за окном", "фокус и код", etc.)
// using Yandex Rotor personalized mood/activity/genre seeds + curated vibe queries (never naive literal-title matching).
#pragma once

static bool g_mood_busy = false;
static u32 g_mood_gen = 0;

struct MoodProfile {
    const wchar_t* keys[12];
    const char* ym_mood;       // settingMoodEnergy: active | fun | calm | sad | 0
    const char* ym_div;        // settingDiversity: favorite | discover | popular | 0
    const char* ym_extra_seed; // optional extra rotor seed (e.g. "genre:electronic")
    const char* ym_vibe_q[3];  // atmospheric artist/genre queries (NOT the literal prompt)
    const char* sc_vibe_q[3];
    const wchar_t* label;      // human-readable vibe label for toast
};

static const MoodProfile k_mood_profiles[] = {
    { { L"ночн", L"дорог", L"трасс", L"ночь", L"машин", L"за рул", L"авто", L"drive", L"night" },
      "settingMoodEnergy:calm", "settingDiversity:discover", "genre:electronic",
      { "Kavinsky", "The Midnight synthwave", "retrowave instrumental" },
      { "synthwave night drive", "dark retrowave", "late night electronic" },
      L"Ночная поездка · синтвейв и электроника" },
    { { L"дожд", L"окн", L"груст", L"меланхол", L"тоск", L"один", L"rain", L"sad", L"melanch" },
      "settingMoodEnergy:sad", "settingDiversity:favorite", "genre:indie",
      { "Cigarettes After Sex", "Joji chill", "melancholic indie" },
      { "rainy lofi chill", "sad indie ambient", "melancholic piano beats" },
      L"Дождливое настроение · мягкий инди и lo-fi" },
    { { L"фокус", L"код", L"учёб", L"учеб", L"работ", L"програм", L"концент", L"focus", L"study", L"coding" },
      "settingMoodEnergy:calm", "settingDiversity:discover", "genre:ambient",
      { "Tycho", "lofi hip hop instrumental", "ambient focus piano" },
      { "deep focus ambient", "coding lofi beats", "instrumental study music" },
      L"Фокус · спокойный инструментал и эмбиент" },
    { { L"тренир", L"зал", L"бег", L"спорт", L"кач", L"бодр", L"энерг", L"gym", L"workout", L"run" },
      "settingMoodEnergy:active", "settingDiversity:popular", "genre:electronic",
      { "drift phonk", "Kordhell", "high energy electronic workout" },
      { "workout phonk bass", "gym house electronic", "high energy trap" },
      L"Драйв и тренировка · энергичный бит" },
    { { L"утр", L"коф", L"завтр", L"солн", L"светл", L"весел", L"весёл", L"morning", L"coffee", L"sunny" },
      "settingMoodEnergy:fun", "settingDiversity:favorite", "genre:indie",
      { "Khruangbin", "indie pop morning", "bossa nova acoustic" },
      { "morning coffee indie", "warm acoustic chill", "sunny soul groove" },
      L"Утренний вайб · тёплый инди и грув" },
    { { L"уют", L"вечер", L"дом", L"чил", L"расслаб", L"плед", L"тепл", L"chill", L"cozy", L"evening" },
      "settingMoodEnergy:calm", "settingDiversity:favorite", "genre:jazz",
      { "Nujabes", "Chet Baker chill jazz", "downtempo lounge" },
      { "cozy evening beats", "chill jazz hop", "warm downtempo" },
      L"Уютный вечер · джаз-хоп и лаунж" },
    { { L"вечерин", L"тусов", L"клуб", L"танц", L"пятниц", L"пати", L"party", L"dance", L"club" },
      "settingMoodEnergy:fun", "settingDiversity:popular", "genre:dance",
      { "Kaytranada", "Disclosure house", "nu disco dance" },
      { "club house groove", "nu disco party", "electronic dance set" },
      L"Вечеринка · хаус и танцевальный грув" },
    { { L"косм", L"сон", L"тиш", L"медит", L"сп", L"звёзд", L"звезд", L"sleep", L"space", L"medit" },
      "settingMoodEnergy:calm", "settingDiversity:discover", "genre:ambient",
      { "Brian Eno ambient", "Hammock", "space ambient instrumental" },
      { "space ambient sleep", "deep meditation drone", "ethereal calm" },
      L"Космос и тишина · глубокий эмбиент" },
    { { L"рок", L"гитар", L"тяж", L"метал", L"гранж", L"панк", L"rock", L"metal", L"guitar" },
      "settingMoodEnergy:active", "settingDiversity:discover", "genre:rock",
      { "Arctic Monkeys", "Tame Impala", "alternative rock" },
      { "indie rock guitar", "alternative grunge", "modern rock vibe" },
      L"Гитарный драйв · альтернатива и рок" },
    { { L"романт", L"любов", L"свидан", L"нежн", L"вдво", L"love", L"romantic", L"date" },
      "settingMoodEnergy:calm", "settingDiversity:favorite", "genre:rnb",
      { "Frank Ocean", "Daniel Caesar", "smooth rnb soul" },
      { "smooth rnb soul", "late night romance", "soft neo soul" },
      L"Романтика · мягкий R&B и соул" },
    { { L"ностал", L"ретро", L"90", L"80", L"стары", L"воспомин", L"retro", L"nostalg" },
      "settingMoodEnergy:calm", "settingDiversity:favorite", "genre:pop",
      { "Depeche Mode", "Tears for Fears", "80s new wave classic" },
      { "80s synthpop nostalgia", "retro wave classic", "vintage indie" },
      L"Ностальгия · ретро и нью-вейв" },
    { { L"фонк", L"дрифт", L"бит", L"бас", L"рэп", L"хип", L"phonk", L"drift", L"trap", L"rap" },
      "settingMoodEnergy:active", "settingDiversity:discover", "genre:rap",
      { "DVRST", "Playaphonk", "memphis phonk" },
      { "drift phonk bass", "underground hip hop", "dark trap instrumental" },
      L"Бас и ритм · фонк и хип-хоп" },
};

static void mood_lower(const wchar_t* src, wchar_t* dst, int cap) {
    int i = 0;
    for (; src && src[i] && i < cap - 1; i++) dst[i] = (wchar_t)towlower(src[i]);
    dst[i] = 0;
}

static bool mood_title_is_literal(Track* t, const wchar_t* low_phrase) {
    if (!t || !t->title || !low_phrase || !low_phrase[0]) return false;
    wchar_t tl[256]; mood_lower(t->title, tl, 256);
    if (wcsstr(tl, low_phrase)) return true;
    // Also reject tracks containing 2+ significant words of the phrase verbatim
    int hits = 0;
    const wchar_t* p = low_phrase;
    while (*p) {
        while (*p == L' ' || *p == L'\t' || *p == L',' || *p == L'-') p++;
        const wchar_t* st = p;
        while (*p && *p != L' ' && *p != L'\t' && *p != L',' && *p != L'-') p++;
        int len = (int)(p - st);
        if (len >= 5) {
            wchar_t word[64]; int k = Min(len, 63); memcpy(word, st, k * sizeof(wchar_t)); word[k] = 0;
            if (wcsstr(tl, word)) hits++;
        }
    }
    return hits >= 2;
}

static bool mood_has_norm(const Vec<Track*>& list, Track* t) {
    if (!t || !t->id[0]) return true;
    for (int i = 0; i < list.n; i++) {
        Track* o = list[i];
        if (o == t || !strcmp(o->id, t->id)) return true;
        if (o->title && t->title && !_wcsicmp(o->title, t->title)) {
            const wchar_t* a1 = o->artists ? o->artists : L"";
            const wchar_t* a2 = t->artists ? t->artists : L"";
            if (a1[0] && a2[0] && !_wcsicmp(a1, a2)) return true;
        }
    }
    return false;
}

struct MoodQueueJob : Job {
    wchar_t phrase[160];
    wchar_t label[160];
    int source; // 0 Yandex, 1 Mix, 2 SoundCloud
    u32 gen;
    Vec<Track*> out;
    char session[160];
    char batch[160];
    bool legacy;
    bool ok;
};

static void mood_sc_search(const char* q, Vec<Track*>* out) {
    Str p = {};
    p.add("/search/tracks?q=");
    url_enc(&p, q);
    p.add("&limit=20&linked_partitioning=1");
    ScRes r;
    if (sc_get(&r, p.c())) sc_parse_tracks(jget(r.doc.root, "collection"), out);
    sc_free(&r);
    p.free_();
}

static void mood_ym_search(const char* q, Vec<Track*>* out) {
    SearchRes sr; memset(&sr, 0, sizeof sr);
    char err[128] = {};
    if (ym_search(q, &sr, err, sizeof err)) {
        for (int i = 0; i < sr.tracks.n; i++) out->push(sr.tracks[i]);
    }
    sr.tracks.free_(); sr.albums.free_(); sr.artists.free_();
}

static void mood_queue_run(Job* jb) {
    MoodQueueJob* j = (MoodQueueJob*)jb;
    wchar_t low[160]; mood_lower(j->phrase, low, 160);
    // Semantic intent detection across vibe profiles
    const MoodProfile* hit = 0;
    int best_score = 0;
    for (int r = 0; r < COUNT(k_mood_profiles); r++) {
        int sc = 0;
        for (int k = 0; k < 12 && k_mood_profiles[r].keys[k]; k++) {
            if (wcsstr(low, k_mood_profiles[r].keys[k])) sc++;
        }
        if (sc > best_score) { best_score = sc; hit = &k_mood_profiles[r]; }
    }
    // Generic modifier fallback when no preset matches directly
    const char* ym_mood = hit ? hit->ym_mood : "settingMoodEnergy:calm";
    const char* ym_div  = hit ? hit->ym_div  : "settingDiversity:discover";
    const char* ym_extra = hit ? hit->ym_extra_seed : 0;
    if (!hit) {
        if (wcsstr(low, L"весел") || wcsstr(low, L"весёл") || wcsstr(low, L"радост") || wcsstr(low, L"счаст")) ym_mood = "settingMoodEnergy:fun";
        else if (wcsstr(low, L"быстр") || wcsstr(low, L"громк") || wcsstr(low, L"драйв") || wcsstr(low, L"жёст") || wcsstr(low, L"жест")) ym_mood = "settingMoodEnergy:active";
        else if (wcsstr(low, L"груст") || wcsstr(low, L"печал") || wcsstr(low, L"боль") || wcsstr(low, L"тяжёл")) ym_mood = "settingMoodEnergy:sad";
        wcopy(j->label, 160, j->phrase);
    } else {
        wcopy(j->label, 160, hit->label);
    }

    Vec<Track*> ym = {}, sc = {};
    // 1. Primary: real Yandex Rotor recommendation wave tuned to the mood/activity/genre!
    if (j->source != 2) {
        const char* seeds[4]; int ns = 0;
        seeds[ns++] = "user:onyourwave";
        if (ym_mood) seeds[ns++] = ym_mood;
        if (ym_div) seeds[ns++] = ym_div;
        if (ym_extra) seeds[ns++] = ym_extra;
        WaveBatch wb = {}; char err[128] = {};
        if (ym_wave_new(seeds, ns, &wb, err, sizeof err) && wb.tracks.n) {
            scopy(j->session, sizeof j->session, wb.session);
            scopy(j->batch, sizeof j->batch, wb.batch);
            j->legacy = wb.legacy;
            for (int i = 0; i < wb.tracks.n; i++) ym.push(wb.tracks[i]);
        }
        wb.tracks.free_();
        // Supplement with curated vibe/artist searches (never raw literal title search!)
        if (hit && ym.n < 18) {
            for (int i = 0; i < 3 && hit->ym_vibe_q[i]; i++) {
                mood_ym_search(hit->ym_vibe_q[i], &ym);
                if (ym.n >= 28) break;
            }
        }
    }
    // 2. SoundCloud: curated vibe queries matching the essence
    if (j->source != 0) {
        if (hit) {
            for (int i = 0; i < 3 && hit->sc_vibe_q[i]; i++) {
                mood_sc_search(hit->sc_vibe_q[i], &sc);
                if (sc.n >= 24) break;
            }
        } else {
            char* q_raw = utf8_dup_w(j->phrase);
            Str sq = {}; sq.add(q_raw); sq.add(" vibe chill");
            mood_sc_search(sq.c(), &sc);
            sq.free_(); free(q_raw);
        }
        for (int i = sc.n - 1; i >= 0; i--) if (!sc[i]->available) sc.remove(i);
    }

    // Filter out literal title-matches first (prefer authentic vibe matches!)
    Vec<Track*> ym_clean = {}, sc_clean = {};
    for (int i = 0; i < ym.n; i++) if (!mood_title_is_literal(ym[i], low)) ym_clean.push(ym[i]);
    for (int i = 0; i < sc.n; i++) if (!mood_title_is_literal(sc[i], low)) sc_clean.push(sc[i]);
    const Vec<Track*>& ym_use = ym_clean.n >= 5 ? ym_clean : ym;
    const Vec<Track*>& sc_use = sc_clean.n >= 5 ? sc_clean : sc;

    // Interleave & deduplicate
    int a = 0, b = 0;
    bool take_sc = j->source == 2;
    while ((a < ym_use.n || b < sc_use.n) && j->out.n < 36) {
        Track* cand = 0;
        if ((take_sc && b < sc_use.n) || a >= ym_use.n) cand = sc_use[b++];
        else cand = ym_use[a++];
        if (j->source == 1) take_sc = !take_sc;
        if (cand && !mood_has_norm(j->out, cand)) j->out.push(cand);
    }
    // Gentle shuffle so every request feels fresh while preserving quality
    if (j->out.n > 3) {
        u32 seed = 0; BCryptGenRandom(0, (u8*)&seed, sizeof seed, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
        for (int i = j->out.n - 1; i > 0; i--) {
            seed = seed * 1664525u + 1013904223u;
            int k = (int)(seed % (u32)(i + 1));
            Track* tmp = j->out[i]; j->out[i] = j->out[k]; j->out[k] = tmp;
        }
    }
    ym.free_(); sc.free_(); ym_clean.free_(); sc_clean.free_();
    j->ok = j->out.n > 0;
}

static void mood_queue_done(Job* jb) {
    MoodQueueJob* j = (MoodQueueJob*)jb;
    if (j->gen == g_mood_gen) {
        g_mood_busy = false;
        if (j->ok && j->out.n) {
            wchar_t title[160];
            swprintf(title, 160, L"Настроение: «%.80s»", j->phrase);
            bool sh = S.shuffle; S.shuffle = false;
            q_set(&j->out, 0, title, false);
            S.shuffle = sh;
            if (j->session[0]) {
                Q.wave = true;
                Q.personal_wave = false;
                scopy(Q.session, sizeof Q.session, j->session);
                scopy(Q.batch, sizeof Q.batch, j->batch);
                Q.legacy = j->legacy;
            } else {
                Q.wave = false;
            }
            wchar_t msg[200];
            swprintf(msg, 200, L"%s · %d %s", j->label, j->out.n, plural_ru(j->out.n, L"трек", L"трека", L"треков"));
            toast(msg, I_WAVE);
        } else {
            toast(L"Не удалось подобрать очередь — попробуйте другое настроение", I_SEARCH, true);
        }
        request_redraw();
    }
    j->out.free_();
}

static void mood_queue_start(const wchar_t* phrase) {
    if (room_follow) { toast(L"Откройте Эфир внизу справа и нажмите «Отключиться»", I_USER); return; }
    if (!phrase) return;
    while (*phrase == L' ' || *phrase == L'\t') phrase++;
    if (!phrase[0]) { toast(L"Введите настроение или сцену, например «ночная дорога»", I_WAVE); return; }
    g_mood_gen++;
    g_mood_busy = true;
    MoodQueueJob* j = job_new<MoodQueueJob>(mood_queue_run, mood_queue_done);
    j->gen = g_mood_gen;
    j->source = S.wave_source;
    wcopy(j->phrase, 160, phrase);
    job_submit(j);
    toast(L"Подбираем атмосферу по смыслу…", I_WAVE);
    request_redraw();
}
