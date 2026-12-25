// Plavno — audio engine: streaming download, MP3/FLAC decode, resampling, crossfade mixer, WASAPI output
#pragma once
#ifdef __linux__
struct IMMDeviceEnumerator; struct IAudioClient; struct IAudioRenderClient;
#else
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audiopolicy.h>
#include <avrt.h>
#endif
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_FLOAT_OUTPUT
#define MINIMP3_NO_STDIO
#include "../third_party/minimp3.h"
#include "../third_party/minimp3_ex.h"
#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO
#define DR_FLAC_NO_OGG
#define DR_FLAC_NO_CRC
#include "../third_party/dr_flac.h"

#include "eq.h"
#include "loud.h"
static SRWLOCK g_eq_lock = SRWLOCK_INIT;
static EqParams g_eq_params = { false, true, 0, {} };
static EqDSP g_eq_dsp;
static void eng_eq_set(const EqParams& p) {
    AcquireSRWLockExclusive(&g_eq_lock); g_eq_params = p; ReleaseSRWLockExclusive(&g_eq_lock);
}
struct AudioSettings { bool xf_on; float xf_len; bool smart; bool album_gapless; bool normalize; int quality; bool dj_mode; };
static AudioSettings g_aset = { true, 6.0f, true, true, true, 1, true };

// ================= Stream: progressive download into a stable buffer =================
struct Stream {
    volatile LONG refs;
    char key[64]; Track* track; int quality;
    StreamInfo si;
    u8* data; size_t reserve, committed;
    volatile LONG64 avail, total;
    volatile LONG done, failed, cancel;
    SRWLOCK lock; CONDITION_VARIABLE cv;
    AesCtr aes; i64 resume_skip; wchar_t local_path[MAX_PATH];
};
static void stream_release(Stream* s) {
    if (!s) return;
    if (InterlockedDecrement(&s->refs) == 0) {
        if (s->data) VirtualFree(s->data, 0, MEM_RELEASE);
        aes_ctr_free(&s->aes);
        free(s);
    }
}
static bool stream_sink(void* ctx, const u8* data, size_t n, i64 total, int status) {
    Stream* s = (Stream*)ctx;
    if (s->cancel) return false;
    if (status != 200 && status != 206) return false;
    if (s->resume_skip > 0) { size_t k = (size_t)Min<i64>(s->resume_skip, (i64)n); s->resume_skip -= k; data += k; n -= k; if (!n) return true; }
    if (s->total < 0 && total > 0) InterlockedExchange64(&s->total, status == 206 ? s->avail + total : total);
    size_t need = (size_t)s->avail + n;
    if (need > s->reserve) return false;
    if (need > s->committed) {
        size_t nc = Min(s->reserve, (need + (1u << 20)) & ~(size_t)((1u << 20) - 1));
        if (!VirtualAlloc(s->data + s->committed, nc - s->committed, MEM_COMMIT, PAGE_READWRITE)) return false;
        s->committed = nc;
    }
    memcpy(s->data + s->avail, data, n);
    if (s->si.enc) aes_ctr_xor(&s->aes, (u64)s->avail, s->data + s->avail, n);
    AcquireSRWLockExclusive(&s->lock); s->avail += n; ReleaseSRWLockExclusive(&s->lock);
    WakeAllConditionVariable(&s->cv);
    return true;
}
static void stream_finish(Stream* s, bool failed) {
    AcquireSRWLockExclusive(&s->lock); if (failed) s->failed = 1; s->done = 1; ReleaseSRWLockExclusive(&s->lock);
    WakeAllConditionVariable(&s->cv);
}
// SoundCloud: HLS segments (fMP4 AAC or MP3) are appended one after another into the same buffer
struct SegCtx { Stream* s; i64 from; bool first; };
static bool stream_seg_sink(void* ctx, const u8* data, size_t n, i64, int status) {
    SegCtx* c = (SegCtx*)ctx;
    if (c->first) { c->first = false; if (status == 200 && c->from > 0) c->s->resume_skip = c->from; }   // server ignored Range
    return stream_sink(c->s, data, n, -1, status);
}
static bool stream_sc(Stream* s) {
    ScPlay p; bool ok = false;
    for (int i = 0; i < 2 && !s->cancel && !ok; i++) ok = sc_resolve(s->track, s->quality, &p);
    if (!ok) { LOG("soundcloud resolve failed for %s", s->track->id); return false; }
    s->si.dur_ms = p.dur_ms > 0 ? p.dur_ms : s->track->dur_ms; s->si.preview = p.preview; s->si.bitrate = p.kbps;
    s->si.codec = p.codec;   // published last: the decoder looks at it once data arrives
    bool hls = !(p.codec == CODEC_MP3 && p.urls.n == 1 && !strstr(p.urls[0], ".m3u8"));
    if (!hls) s->si.dur_ms = 0;   // progressive MP3: exact length comes from the file
    ok = true;
    for (int i = 0; i < p.urls.n && ok && !s->cancel; i++) {
        i64 seg0 = s->avail; ok = false; bool renewed = false;
        for (int attempt = 0; attempt < 6 && !s->cancel; attempt++) {
            SegCtx c = { s, s->avail - seg0, true }; s->resume_skip = 0; HttpRes r;
            bool fin = http_do("GET", p.urls[i], 0, 0, 0, &r, hls ? stream_seg_sink : stream_sink, hls ? (void*)&c : (void*)s, &s->cancel, c.from, 20000);
            if (fin && (r.status == 200 || r.status == 206)) { ok = true; break; }
            if (s->cancel) break;
            LOG("soundcloud segment %d/%d attempt %d: status %d err %lu", i, p.urls.n, attempt, r.status, r.err);
            if ((r.status == 401 || r.status == 403 || r.status == 404 || r.status == 410) && !renewed) {   // signed URLs expired: resolve again
                renewed = true; ScPlay q;
                if (sc_resolve(s->track, s->quality, &q) && q.urls.n == p.urls.n) { scplay_free(&p); p = q; continue; }
                scplay_free(&q); break;
            }
            if (r.status >= 400 && r.status < 500 && r.status != 408 && r.status != 429) break;
            if (!r.status) scnet_failed();
            Sleep(attempt < 2 ? 150 : 500 * attempt);
        }
    }
    scplay_free(&p);
    if (ok && !s->cancel) InterlockedExchange64(&s->total, s->avail);
    return ok && !s->cancel && s->avail > 0;
}
static DWORD WINAPI stream_thread(void* p) {
    Stream* s = (Stream*)p;
    if (!s->local_path[0] && is_sc(s->track)) {
        bool ok = stream_sc(s); stream_finish(s, !ok);
        LOG("soundcloud stream %s done ok=%d bytes=%lld codec=%d", s->track->id, ok, (long long)s->avail, s->si.codec);
        stream_release(s); return 0;
    }
    if(s->local_path[0]) {
        HANDLE f=CreateFileW(s->local_path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,0,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,0);
        bool good=f!=INVALID_HANDLE_VALUE;
        if(good) {
            LARGE_INTEGER size={}; GetFileSizeEx(f,&size); s->total=size.QuadPart;
            u8 chunk[65536]; DWORD n=0;
            while(!s->cancel && ReadFile(f,chunk,sizeof chunk,&n,0) && n) if(!stream_sink(s,chunk,n,size.QuadPart,200)) break;
            good=!s->cancel && s->avail==size.QuadPart && size.QuadPart>0; CloseHandle(f);
        }
        stream_finish(s,!good); LOG("local stream %s ok=%d bytes=%lld",s->track->id,good,(long long)s->avail); stream_release(s); return 0;
    }
    bool ok = false;
    if (!s->si.url[0]) {
        for (int i = 0; i < 2 && !s->cancel && !ok; i++) ok = ym_resolve(s->track, s->quality, &s->si);
        if (ok && s->si.enc) aes_ctr_init(&s->aes, s->si.key);
        if (!ok) LOG("resolve failed for %s", s->track->id);
    } else ok = true;
    if (ok) {
        ok = false;
        for (int attempt = 0; attempt < 5 && !s->cancel; attempt++) {
            HttpRes r;
            i64 from = s->avail;
            s->resume_skip = 0;
            bool fin = http_do("GET", s->si.url, 0, 0, 0, &r, stream_sink, s, &s->cancel, from);
            if (fin && (r.status == 200 || r.status == 206)) { ok = true; break; }
            if (r.status == 200 && from > 0) { /* server ignored Range: retry skipping */ }
            if (r.status >= 400 && r.status < 500 && r.status != 408 && r.status != 429) break;
            LOG("download attempt %d failed: status %d err %lu at %lld", attempt, r.status, r.err, (long long)s->avail);
            Sleep(400 * (attempt + 1));
        }
    }
    stream_finish(s, !ok);
    LOG("stream %s done ok=%d bytes=%lld codec=%d", s->track->id, ok, (long long)s->avail, s->si.codec);
    stream_release(s);
    return 0;
}
static Stream* stream_start(Track* t, int quality) {
    Stream* s = (Stream*)xcalloc(sizeof(Stream));
    s->refs = 2; s->track = t; s->quality = quality; s->total = -1;
    snprintf(s->key, sizeof s->key, "%s#%d", t->id, quality);
    s->reserve = (size_t)768 << 20;
    s->data = (u8*)VirtualAlloc(0, s->reserve, MEM_RESERVE, PAGE_NOACCESS);
    InitializeSRWLock(&s->lock); InitializeConditionVariable(&s->cv);
    if (!s->data) { s->refs = 1; stream_finish(s, true); return s; }
    download_local(t->id,s->local_path,&s->si.codec);
    HANDLE th = CreateThread(0, 512 * 1024, stream_thread, s, STACK_SIZE_PARAM_IS_A_RESERVATION, 0);
    if (th) CloseHandle(th); else { s->refs = 1; stream_finish(s, true); }
    return s;
}
static i64 stream_wait(Stream* s, i64 end, volatile LONG* abort) {
    if (s->avail >= end || s->done) return s->avail;
    AcquireSRWLockExclusive(&s->lock);
    while (s->avail < end && !s->done && !(abort && *abort)) SleepConditionVariableSRW(&s->cv, &s->lock, 50, 0);
    i64 a = s->avail;
    ReleaseSRWLockExclusive(&s->lock);
    return a;
}
// small cache of recent streams (UI thread only)
#define SCACHE 3
static Stream* g_scache[SCACHE];
static Stream* stream_get(Track* t, int quality) {
    char key[64]; snprintf(key, sizeof key, "%s#%d", t->id, quality);
    for (int i = 0; i < SCACHE; i++) if (g_scache[i] && !strcmp(g_scache[i]->key, key) && !g_scache[i]->failed) {
        Stream* s = g_scache[i]; InterlockedIncrement(&s->refs);
        // move to front
        for (int k = i; k > 0; k--) g_scache[k] = g_scache[k - 1];
        g_scache[0] = s; return s;
    }
    Stream* s = stream_start(t, quality);
    Stream* ev = g_scache[SCACHE - 1];
    if (ev) { if (!ev->done && ev->refs <= 2) ev->cancel = 1; stream_release(ev); } // nobody but the downloader uses it: stop downloading
    for (int k = SCACHE - 1; k > 0; k--) g_scache[k] = g_scache[k - 1];
    InterlockedIncrement(&s->refs); g_scache[0] = s;
    return s;
}
static void stream_cache_clear() { for (int i = 0; i < SCACHE; i++) if (g_scache[i]) { g_scache[i]->cancel = 1; stream_release(g_scache[i]); g_scache[i] = 0; } }

// ================= Decoder =================
struct Decoder {
    Stream* s; int codec; volatile LONG* abort;
    int rate, ch; i64 total_frames; double duration;
    // mp3
    mp3dec_t mp3; i64 pos, data_start, first_audio; int spf, kbps;
    Vec<i64> idx; i64 cur_frame;
    int delay, skip; bool vbr;
    float pcm[MINIMP3_MAX_SAMPLES_PER_FRAME]; int pcm_n, pcm_pos;
    // flac
    drflac* fl; i64 fpos; float* fbuf; int fbuf_cap;
    // aac (fragmented MP4 from SoundCloud HLS)
    AacDemux aac; i64 askip; int an, apos;
    bool eof;
};
static const uint8_t* dec_aac_base(void* c) { return ((Decoder*)c)->s->data; }
static int64_t dec_aac_wait(void* c, int64_t end) { Decoder* d = (Decoder*)c; if (d->abort && *d->abort) return 0; return stream_wait(d->s, end, d->abort); }
static int mp3_hdr_len(const u8* h, int* spf, int* hz) {
    if (h[0] != 0xFF || (h[1] & 0xE0) != 0xE0) return 0;
    int ver = (h[1] >> 3) & 3, layer = (h[1] >> 1) & 3, bri = h[2] >> 4, sri = (h[2] >> 2) & 3, pad = (h[2] >> 1) & 1;
    if (ver == 1 || layer != 1 || bri == 0 || bri == 15 || sri == 3) return 0;
    static const int br1[] = { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320 };
    static const int br2[] = { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160 };
    static const int sr[3][3] = { { 11025, 12000, 8000 }, { 0, 0, 0 }, { 22050, 24000, 16000 } };
    static const int sr1[] = { 44100, 48000, 32000 };
    int rate = ver == 3 ? sr1[sri] : sr[ver][sri];
    int kbps = ver == 3 ? br1[bri] : br2[bri];
    if (spf) *spf = ver == 3 ? 1152 : 576;
    if (hz) *hz = rate;
    return ver == 3 ? 144000 * kbps / rate + pad : 72000 * kbps / rate + pad;
}
static bool mp3_index_to(Decoder* d, i64 frame) {
    // scan headers forward until idx has `frame`+1 entries
    Stream* s = d->s;
    while (d->idx.n <= frame) {
        i64 off = d->idx.n ? d->idx[d->idx.n - 1] : -1;
        i64 next;
        if (off < 0) next = d->first_audio;
        else { i64 a = stream_wait(s, off + 4, d->abort); if (a < off + 4) return false; int len = mp3_hdr_len(s->data + off, 0, 0); if (!len) return false; next = off + len; }
        // validate/resync
        for (int tries = 0; tries < 4096; tries++) {
            i64 a = stream_wait(s, next + 4, d->abort);
            if (d->abort && *d->abort) return false;
            if (a < next + 4) return false;
            if (mp3_hdr_len(s->data + next, 0, 0)) break;
            next++;
        }
        d->idx.push(next);
    }
    return true;
}
static int mp3_next_frame(Decoder* d) {
    Stream* s = d->s;
    for (;;) {
        if (d->abort && *d->abort) return -1;
        i64 avail = stream_wait(s, d->pos + 16384, d->abort);
        if (d->abort && *d->abort) return -1;
        i64 n = avail - d->pos;
        if (n <= 0) { if (s->done) return 0; continue; }
        int bytes = (int)Min<i64>(n, 16384);
        mp3dec_frame_info_t info; memset(&info, 0, sizeof info);
        int samples = mp3dec_decode_frame(&d->mp3, s->data + d->pos, bytes, d->pcm, &info);
        if (info.frame_bytes == 0) { if (s->done || bytes >= 16384) return 0; continue; }
        i64 fstart = d->pos + info.frame_offset;
        int flen = info.frame_bytes - info.frame_offset;
        d->pos += info.frame_bytes;
        if (!d->rate) {
            d->rate = info.hz; d->ch = info.channels; d->kbps = info.bitrate_kbps;
            mp3_hdr_len(s->data + fstart, &d->spf, 0);
            if (!d->spf) d->spf = 1152;
            u32 frames = 0; int delay = 0, padding = 0;
            int vt = mp3dec_check_vbrtag(s->data + fstart, flen, &frames, &delay, &padding);
            if (vt > 0) {
                d->vbr = true; d->delay = d->skip = Max(0, delay);
                if (frames) d->total_frames = (i64)frames * d->spf - Max(0, delay) - Max(0, padding);
                d->first_audio = d->pos; d->cur_frame = 0;
                continue; // info frame carries no audio
            }
            d->first_audio = fstart;
        }
        if (d->cur_frame == d->idx.n) d->idx.push(fstart);
        d->cur_frame++;
        if (samples <= 0) continue;
        d->pcm_n = samples * info.channels; d->pcm_pos = 0;
        if (info.channels != d->ch) { // channel layout changed mid-stream: normalize to d->ch
            if (info.channels == 1 && d->ch == 2) { for (int i = samples - 1; i >= 0; i--) { d->pcm[i * 2] = d->pcm[i * 2 + 1] = d->pcm[i]; } d->pcm_n = samples * 2; }
            else if (info.channels == 2 && d->ch == 1) { for (int i = 0; i < samples; i++) d->pcm[i] = 0.5f * (d->pcm[i * 2] + d->pcm[i * 2 + 1]); d->pcm_n = samples; }
        }
        return samples;
    }
}
static size_t fl_read(void* ud, void* out, size_t n) {
    Decoder* d = (Decoder*)ud; Stream* s = d->s;
    i64 avail = stream_wait(s, d->fpos + (i64)n, d->abort);
    i64 can = Min<i64>((i64)n, avail - d->fpos);
    if (can <= 0) return 0;
    memcpy(out, s->data + d->fpos, (size_t)can); d->fpos += can; return (size_t)can;
}
static drflac_bool32 fl_seek(void* ud, int offset, drflac_seek_origin origin) {
    Decoder* d = (Decoder*)ud; i64 np;
    if (origin == DRFLAC_SEEK_SET) np = offset;
    else if (origin == DRFLAC_SEEK_CUR) np = d->fpos + offset;
    else { i64 t = d->s->total; if (t <= 0) { stream_wait(d->s, (i64)1 << 40, d->abort); t = d->s->avail; } np = t + offset; }
    if (np < 0) return DRFLAC_FALSE;
    i64 t = d->s->total; if (t > 0 && np > t) return DRFLAC_FALSE;
    d->fpos = np; return DRFLAC_TRUE;
}
static drflac_bool32 fl_tell(void* ud, drflac_int64* c) { *c = ((Decoder*)ud)->fpos; return DRFLAC_TRUE; }
static void dec_close(Decoder* d) { if (d->fl) drflac_close(d->fl); d->fl = 0; free(d->fbuf); d->fbuf = 0; d->idx.free_(); aac_close(&d->aac); }
static bool dec_open(Decoder* d, Stream* s, volatile LONG* abort) {
    memset(d, 0, sizeof *d); d->s = s; d->abort = abort; d->total_frames = -1;
    i64 a = stream_wait(s, 16, abort);
    if (a < 4) return false;
    d->codec = s->si.codec;
    if (!memcmp(s->data, "fLaC", 4)) d->codec = CODEC_FLAC;
    else if (a >= 8 && (!memcmp(s->data + 4, "ftyp", 4) || !memcmp(s->data + 4, "styp", 4) || !memcmp(s->data + 4, "moov", 4))) d->codec = CODEC_AAC;
    else if (d->codec == CODEC_AAC) d->codec = CODEC_MP3;
    if (d->codec == CODEC_AAC) {
        AacSrc src = { d, dec_aac_base, dec_aac_wait };
        if (!aac_open(&d->aac, src)) { LOG("aac open failed (enc=%d moov=%d)", d->aac.encrypted, d->aac.have_moov); return false; }
        int n = aac_decode(&d->aac); if (n <= 0 || !d->aac.rate) return false;
        d->rate = d->aac.rate; d->ch = d->aac.ch; d->an = n; d->apos = 0;
    } else if (d->codec == CODEC_FLAC) {
        d->fl = drflac_open(fl_read, fl_seek, fl_tell, d, 0);
        if (!d->fl) return false;
        d->rate = (int)d->fl->sampleRate; d->ch = d->fl->channels;
        if (d->fl->totalPCMFrameCount) d->total_frames = (i64)d->fl->totalPCMFrameCount;
    } else {
        d->codec = CODEC_MP3;
        mp3dec_init(&d->mp3);
        i64 p = 0;
        if (!memcmp(s->data, "ID3", 3)) {
            stream_wait(s, 10, abort);
            const u8* h = s->data;
            p = 10 + (((i64)(h[6] & 127) << 21) | ((h[7] & 127) << 14) | ((h[8] & 127) << 7) | (h[9] & 127)) + ((h[5] & 0x10) ? 10 : 0);
        }
        d->pos = d->data_start = p;
        int n = mp3_next_frame(d);
        if (n <= 0 || !d->rate) return false;
    }
    if (d->total_frames > 0) d->duration = (double)d->total_frames / d->rate;
    else if (s->si.dur_ms > 0 && is_sc(s->track)) d->duration = s->si.dur_ms / 1000.0;   // HLS: playlist length
    else if (d->codec == CODEC_MP3 && d->kbps > 0 && s->total > 0) d->duration = (double)(s->total - d->first_audio) * 8.0 / (d->kbps * 1000.0);
    return d->rate > 0 && d->ch > 0;
}
// stereo interleaved output; returns frames, 0 = end, -1 = abort/error
static int dec_read(Decoder* d, float* out, int maxf) {
    if (d->eof) return 0;
    if (d->codec == CODEC_AAC) {
        int w = 0, ch = d->ch;
        while (w < maxf) {
            if (d->apos >= d->an) {
                int r = aac_decode(&d->aac);
                if (d->abort && *d->abort) return -1;
                if (r <= 0) { d->eof = true; break; }
                d->an = r; d->apos = 0;
            }
            if (d->askip > 0) { int k = (int)Min<i64>(d->askip, (i64)(d->an - d->apos)); d->apos += k; d->askip -= k; continue; }
            const float* f = d->aac.pcm;
            while (d->apos < d->an && w < maxf) { float l = f[d->apos * ch], r = ch > 1 ? f[d->apos * ch + 1] : l; out[w * 2] = l; out[w * 2 + 1] = r; w++; d->apos++; }
        }
        return w;
    }
    if (d->codec == CODEC_FLAC) {
        int need = maxf * d->ch;
        if (d->fbuf_cap < need) { d->fbuf_cap = need; d->fbuf = (float*)xrealloc(d->fbuf, sizeof(float) * need); }
        drflac_uint64 got = drflac_read_pcm_frames_f32(d->fl, (drflac_uint64)maxf, d->fbuf);
        if (d->abort && *d->abort) return -1;
        if (!got) { d->eof = true; return 0; }
        for (int i = 0; i < (int)got; i++) {
            const float* f = d->fbuf + i * d->ch;
            out[i * 2] = f[0]; out[i * 2 + 1] = d->ch > 1 ? f[1] : f[0];
        }
        return (int)got;
    }
    int w = 0;
    while (w < maxf) {
        if (d->pcm_pos >= d->pcm_n) {
            int r = mp3_next_frame(d);
            if (r < 0) return -1;
            if (r == 0) { d->eof = true; break; }
        }
        int ch = d->ch;
        while (d->pcm_pos < d->pcm_n && w < maxf) {
            if (d->skip > 0) { d->skip--; d->pcm_pos += ch; continue; }
            float l = d->pcm[d->pcm_pos], r = ch > 1 ? d->pcm[d->pcm_pos + 1] : l;
            out[w * 2] = l; out[w * 2 + 1] = r; w++; d->pcm_pos += ch;
        }
    }
    return w;
}
static bool dec_seek(Decoder* d, double sec) {
    d->eof = false;
    if (sec < 0) sec = 0;
    if (d->codec == CODEC_AAC) {
        i64 sk = aac_seek(&d->aac, (i64)(sec * d->rate));
        if (sk < 0) return false;
        d->askip = sk; d->an = d->apos = 0; return true;
    }
    if (d->codec == CODEC_FLAC) {
        i64 fr = (i64)(sec * d->rate);
        if (d->total_frames > 0 && fr >= d->total_frames) fr = d->total_frames - 1;
        return drflac_seek_to_pcm_frame(d->fl, (drflac_uint64)fr) != 0;
    }
    i64 target = (i64)(sec * d->rate) + d->delay;
    i64 fi = target / d->spf;
    if (!mp3_index_to(d, fi)) {
        if (d->abort && *d->abort) return false;
        fi = d->idx.n - 1; if (fi < 0) return false; target = fi * d->spf;
    }
    i64 start = Max<i64>(0, fi - 1);
    d->pos = d->idx[start]; d->cur_frame = start;
    mp3dec_init(&d->mp3); d->pcm_n = d->pcm_pos = 0;
    if (start < fi) { int r = mp3_next_frame(d); if (r < 0) return false; d->pcm_n = d->pcm_pos = 0; }
    d->skip = (int)(target - fi * d->spf);
    return true;
}

// ================= Resampler (windowed sinc, polyphase) =================
#define RS_TAPS 32
#define RS_HALF 16
#define RS_PHASES 256
struct Resampler {
    bool bypass; double ratio, phase;
    float* tab; // (PHASES+1) x TAPS
    float* buf; int n, cap;
};
static double bessel_i0(double x) { double s = 1, t = 1; for (int k = 1; k < 30; k++) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; } return s; }
static void rs_init(Resampler* r, int in_rate, int out_rate) {
    free(r->tab); free(r->buf); memset(r, 0, sizeof *r);
    r->bypass = in_rate == out_rate;
    r->ratio = (double)in_rate / out_rate;
    r->cap = 8192 + RS_TAPS; r->buf = (float*)xcalloc(sizeof(float) * 2 * r->cap);
    if (r->bypass) return;
    double fc = Min(1.0, (double)out_rate / in_rate) * 0.94;
    r->tab = (float*)xmalloc(sizeof(float) * (RS_PHASES + 1) * RS_TAPS);
    double beta = 8.6, i0b = bessel_i0(beta);
    for (int p = 0; p <= RS_PHASES; p++) {
        double frac = (double)p / RS_PHASES, sum = 0;
        float* row = r->tab + p * RS_TAPS;
        for (int k = 0; k < RS_TAPS; k++) {
            double x = (k - (RS_HALF - 1)) - frac; // tap position relative to output point
            double s = fabs(x) < 1e-9 ? 1.0 : sin(PI_F * fc * x) / (PI_F * fc * x);
            double wx = x / RS_HALF; double w = fabs(wx) >= 1 ? 0 : bessel_i0(beta * sqrt(1 - wx * wx)) / i0b;
            row[k] = (float)(s * w); sum += row[k];
        }
        for (int k = 0; k < RS_TAPS; k++) row[k] = (float)(row[k] / sum);
    }
    r->n = RS_HALF - 1; // prime with zeros (history)
    r->phase = 0;
}
static void rs_reset(Resampler* r) { r->n = r->bypass ? 0 : RS_HALF - 1; memset(r->buf, 0, sizeof(float) * 2 * r->cap); r->phase = 0; }
static void rs_free(Resampler* r) { free(r->tab); free(r->buf); memset(r, 0, sizeof *r); }
// push input frames; produce up to maxout frames; returns frames produced. Consumes all input (caller keeps chunks small).
static int rs_process(Resampler* r, const float* in, int nin, float* out, int maxout) {
    if (r->bypass) { int k = Min(nin, maxout); memcpy(out, in, sizeof(float) * 2 * k); return k; }
    if (r->n + nin > r->cap) nin = r->cap - r->n;
    memcpy(r->buf + r->n * 2, in, sizeof(float) * 2 * nin); r->n += nin;
    int o = 0;
    while (o < maxout) {
        int ip = (int)r->phase;
        if (ip + RS_HALF + 1 > r->n) break; // need taps up to ip+HALF
        double frac = r->phase - ip;
        double fp = frac * RS_PHASES; int pi = (int)fp; float t = (float)(fp - pi);
        const float* r0 = r->tab + pi * RS_TAPS; const float* r1 = r0 + RS_TAPS;
        const float* x = r->buf + (ip - (RS_HALF - 1)) * 2;
        float sl = 0, sr = 0;
        if (ip - (RS_HALF - 1) < 0) { r->phase += r->ratio; continue; }
        for (int k = 0; k < RS_TAPS; k++) { float c = r0[k] + (r1[k] - r0[k]) * t; sl += x[k * 2] * c; sr += x[k * 2 + 1] * c; }
        out[o * 2] = sl; out[o * 2 + 1] = sr; o++;
        r->phase += r->ratio;
    }
    // drop consumed input, keep history
    int drop = (int)r->phase - (RS_HALF - 1);
    if (drop > 0) { memmove(r->buf, r->buf + drop * 2, sizeof(float) * 2 * (r->n - drop)); r->n -= drop; r->phase -= drop; }
    return o;
}

// ================= Analysis (smart crossfade) =================
static void env_blocks(Decoder* d, double seconds, Vec<float>* db, int block) {
    float buf[4096 * 2]; double acc = 0; int cnt = 0; i64 total = 0, maxf = (i64)(seconds * d->rate);
    for (;;) {
        int n = dec_read(d, buf, 4096);
        if (n <= 0) break;
        for (int i = 0; i < n; i++) {
            float m = 0.5f * (buf[i * 2] + buf[i * 2 + 1]); acc += m * m; cnt++;
            if (cnt == block) { db->push((float)(10.0 * log10(acc / cnt + 1e-12))); acc = 0; cnt = 0; }
        }
        total += n; if (total >= maxf) break;
    }
    if (cnt > block / 4) db->push((float)(10.0 * log10(acc / cnt + 1e-12)));
}
static double analyze_head(Stream* s, volatile LONG* abort) {
    Decoder d; double lead = 0;
    if (!dec_open(&d, s, abort)) { dec_close(&d); return 0; }
    int block = d.rate / 50; Vec<float> db = {};
    env_blocks(&d, 8.0, &db, block);
    int i = 0; while (i < db.n && db[i] < -48.f) i++;
    if (i < db.n) lead = Max(0.0, i * 0.02 - 0.06);
    if (lead > 6.0) lead = 0;
    db.free_(); dec_close(&d);
    return lead;
}
struct TailInfo { double end, fade_start; bool ok; };
static TailInfo analyze_tail(Stream* s, double duration, volatile LONG* abort) {
    TailInfo ti = { duration, duration, false };
    if (duration < 20) return ti;
    Decoder d;
    if (!dec_open(&d, s, abort)) { dec_close(&d); return ti; }
    double from = Max(0.0, duration - 28.0);
    if (!dec_seek(&d, from)) { dec_close(&d); return ti; }
    int block = d.rate / 50; Vec<float> db = {};
    env_blocks(&d, 40.0, &db, block);
    if (db.n > 50) {
        int last = db.n - 1; while (last > 0 && db[last] < -48.f) last--;
        double end = from + (last + 1) * 0.02;
        // loudness of the body (first 12 s of the window)
        Vec<float> tmp = {}; for (int i = 0; i < Min(db.n, 600); i++) tmp.push(db[i]);
        for (int i = 1; i < tmp.n; i++) { float v = tmp[i]; int k = i - 1; while (k >= 0 && tmp[k] > v) { tmp[k + 1] = tmp[k]; k--; } tmp[k + 1] = v; }
        float body = tmp.n ? tmp[tmp.n * 6 / 10] : -20.f; tmp.free_();
        // smoothed envelope backwards from end: find where level is within 7 dB of body
        int k = last; float sm = db[last];
        for (; k > 0; k--) { sm = sm * 0.85f + db[k] * 0.15f; if (sm > body - 7.f) break; }
        double fs = from + k * 0.02;
        ti.end = Min(end, duration); ti.fade_start = Clamp(fs, from, ti.end); ti.ok = true;
    }
    db.free_(); dec_close(&d);
    return ti;
}

static bool analyze_bpm(Stream* s, double from_sec, double max_sec, volatile LONG* abort, float* out_bpm, double* out_phase) {
    *out_bpm = 0.f; *out_phase = 0.0;
    Decoder d;
    if (!dec_open(&d, s, abort)) { dec_close(&d); return false; }
    if (from_sec > 0.05 && !dec_seek(&d, from_sec)) { dec_close(&d); return false; }
    const int fps = 50; // 20 ms onset frames
    const int hop = Max(1, d.rate / fps);
    float buf[4096 * 2];
    float lp = 0.f, lp_a = 1.f - expf(-2.f * PI_F * 160.f / Max(8000, d.rate));
    double e_lo = 0.0, e_all = 0.0, prev_e = 0.0; int cnt = 0;
    i64 total = 0, maxf = (i64)(max_sec * d.rate);
    Vec<float> env = {};
    while (!(abort && *abort)) {
        int n = dec_read(&d, buf, 4096);
        if (n <= 0) break;
        for (int i = 0; i < n; i++) {
            float m = 0.5f * (buf[i * 2] + buf[i * 2 + 1]);
            lp += (m - lp) * lp_a;
            e_lo += (double)lp * lp;
            e_all += (double)m * m;
            if (++cnt >= hop) {
                double e = sqrt(e_lo / cnt * 0.72 + e_all / cnt * 0.28);
                float flux = (float)Max(0.0, e - prev_e);
                prev_e = e;
                env.push(flux);
                e_lo = e_all = 0.0; cnt = 0;
            }
        }
        total += n;
        if (total >= maxf) break;
    }
    dec_close(&d);
    if (env.n < fps * 6) { env.free_(); return false; }
    // normalize onset envelope (remove mean)
    double sum = 0.0, sum2 = 0.0;
    for (int i = 0; i < env.n; i++) { sum += env[i]; sum2 += (double)env[i] * env[i]; }
    double mean = sum / env.n;
    double var = sum2 / env.n - mean * mean;
    if (var < 1e-8) { env.free_(); return false; }
    // autocorrelation across 68..180 BPM
    int lag_min = (int)floor(fps * 60.0 / 180.0);
    int lag_max = (int)ceil(fps * 60.0 / 68.0);
    if (lag_max >= env.n / 2) { env.free_(); return false; }
    double best = -1.0, acc_s = 0.0; int best_lag = 0, n_lags = 0;
    for (int lag = lag_min; lag <= lag_max; lag++) {
        double c = 0.0; int cntl = env.n - lag;
        for (int i = 0; i < cntl; i++) c += (env[i] - mean) * (env[i + lag] - mean);
        double score = c / (cntl * var);
        // subtle musical prior centered at 120 BPM
        double bpm_c = fps * 60.0 / lag;
        double oct = log2(bpm_c / 120.0);
        double w = exp(-0.5 * oct * oct / (0.48 * 0.48));
        double ws = score * w;
        if (score > 0) { acc_s += score; n_lags++; }
        if (ws > best) { best = ws; best_lag = lag; }
    }
    double avg_pos = n_lags ? (acc_s / n_lags) : 1.0;
    if (best_lag <= 0 || best < avg_pos * 1.35 || best < 0.06) { env.free_(); return false; }
    // refine BPM with fractional lag search around best_lag
    double bpm = fps * 60.0 / best_lag;
    double best_c = -1.0, ref_lag = best_lag;
    for (double fl = best_lag - 1.0; fl <= best_lag + 1.0; fl += 0.1) {
        int li = (int)fl; double fr = fl - li;
        double c = 0.0; int cntl = env.n - li - 1; if (cntl <= 0) continue;
        for (int i = 0; i < cntl; i++) {
            float v = env[i + li] + (env[i + li + 1] - env[i + li]) * (float)fr;
            c += (env[i] - mean) * (v - mean);
        }
        c /= cntl;
        if (c > best_c) { best_c = c; ref_lag = fl; }
    }
    bpm = Clamp(fps * 60.0 / ref_lag, 65.0, 185.0);
    // fold into natural DJ tempo range (90..155 BPM)
    while (bpm < 90.0) bpm *= 2.0;
    while (bpm > 155.0) bpm *= 0.5;
    double period = 60.0 / bpm;
    // estimate beat grid phase offset relative to from_sec
    int pframes = Max(1, (int)round(period * fps));
    double best_ph = 0.0; int bph = 0;
    for (int ph = 0; ph < pframes; ph++) {
        double s_ph = 0.0;
        for (int i = ph; i < env.n; i += pframes) s_ph += env[i];
        if (s_ph > best_ph) { best_ph = s_ph; bph = ph; }
    }
    env.free_();
    *out_bpm = (float)bpm;
    *out_phase = fmod(from_sec + (double)bph / fps, period);
    return true;
}

// ================= Decks & mixer =================
enum { DK_LOADING = 1, DK_READY, DK_ERROR };
enum { MS_NORMAL = 0, MS_SEEK_OUT, MS_SEEK_WAIT, MS_SEEK_IN };
#define RING_SEC 2
struct Env { bool on; i64 t0, len; float g0, g1; bool out; };
struct Deck {
    Track* track; Stream* stream; Decoder dec; Resampler rs;
    volatile LONG state, quit; HANDLE thread, wake;
    float* ring; int ring_cap; volatile LONG64 wpos, rpos;
    volatile LONG eof;
    double start_at, pos_base; volatile LONG64 played;
    double duration; float norm; volatile float norm_target; HANDLE meter; // meter: measures tracks without loudness data
    bool gapless_in; // gapless continuation of previous album track
    volatile LONG head_done, tail_done; double lead, aud_end, fade_start;
    // DJ beatmatching & bass swap
    float dj_bpm; double beat_phase; volatile LONG bpm_head_ok, bpm_tail_ok;
    float tail_bpm; double tail_phase;
    double rs_base_ratio; volatile float tempo_ratio, tempo_target;
    bool dj_bass_swap; float hpf_lp_l, hpf_lp_r;
    // mixer owned
    Env env; int ms; float ms_gain; i64 ms_t; double seek_target; volatile LONG seek_req, seek_done;
    bool underrun; bool started; int delay_n;
    Deck* dead_next;
};
struct Engine {
    SRWLOCK lock;
    Deck* cur; Deck* next; Deck* pend; Deck* outs[6]; int nouts; Deck* dead;
    bool paused; float pause_gain; float vol, vol_target;
    int rate;
    volatile LONG quit; HANDLE thread, wake;
    IMMDeviceEnumerator* en; IAudioClient* ac; IAudioRenderClient* rc; HANDLE ev; UINT32 buf_frames;
    int dev_fmt; int dev_ch; bool dev_ok; volatile LONG dev_changed; bool started; double idle_since;
    volatile float level, band[3]; float lp1[2], lp2[2]; int dev_lat;
    volatile LONG xf_active; volatile float xf_prog; i64 xf_len, xf_t;
    volatile LONG dj_xf_active; volatile float dj_bpm_disp;
    volatile LONG buffering;
    double last_played_sec; Track* last_track;
    FILE* cap;
    float* mixbuf; float* tmpbuf; int mixcap;
};
static Engine g_eng;
#include "viz.h"
enum { EV_STARTED_AUTO = 1, EV_STARTED_MANUAL, EV_ENDED, EV_ERROR };
static void eng_post(int ev, Track* t) { PostMessageW(g_hwnd, WM_APP_ENGINE, (WPARAM)ev, (LPARAM)t); }

static double deck_pos(Deck* d) { if (d->ms == MS_SEEK_WAIT || d->ms == MS_SEEK_OUT) return d->seek_target; return d->pos_base + (double)d->played / g_eng.rate; }
static double deck_dur(Deck* d) { double du = d->duration; if (du <= 0 && d->track) du = d->track->dur_ms / 1000.0; return du; }

static DWORD WINAPI deck_thread(void* p) {
    Deck* d = (Deck*)p;
    Stream* s = d->stream;
    stream_wait(s, 16, &d->quit);
    if (d->quit) return 0;
    if (s->failed && s->avail < 16) { d->state = DK_ERROR; SetEvent(g_eng.wake); return 0; }
    // head analysis: where does the sound actually begin?
    double lead = 0;
    Track* t = d->track;
    if (g_aset.smart && !d->gapless_in && d->start_at <= 0) {
        if (t->has_fade && t->fin0 > 0.01 && t->fin0 < 6) lead = t->fin0;
        else lead = analyze_head(s, &d->quit);
    }
    d->lead = lead; d->head_done = 1;
    if (g_aset.dj_mode && !d->gapless_in && d->start_at <= 0) {
        float hb = 0.f; double hp = 0.0;
        if (analyze_bpm(s, lead, 22.0, &d->quit, &hb, &hp)) { d->dj_bpm = hb; d->beat_phase = hp; d->bpm_head_ok = 1; }
    }
    if (!dec_open(&d->dec, s, &d->quit)) { if (!d->quit) { d->state = DK_ERROR; SetEvent(g_eng.wake); } return 0; }
    d->duration = d->dec.duration > 0 ? d->dec.duration : t->dur_ms / 1000.0;
    rs_init(&d->rs, d->dec.rate, g_eng.rate);
    d->rs_base_ratio = (double)d->dec.rate / g_eng.rate;
    d->rs.bypass = false; // allow dynamic DJ tempo ratio glides
    double st = d->start_at > 0 ? d->start_at : lead;
    if (st > 0.01) dec_seek(&d->dec, st);
    d->pos_base = st;
    float in[1024 * 2]; float outb[4096 * 2];
    bool ready_set = false;
    for (;;) {
        if (d->quit) break;
        if (d->seek_req) {
            InterlockedExchange64(&d->rpos, d->wpos);
            dec_seek(&d->dec, d->seek_target);
            rs_reset(&d->rs);
            d->pos_base = d->seek_target; d->played = 0; d->eof = 0;
            InterlockedExchange(&d->seek_req, 0);
            // prime a little before signalling
            int primed = 0;
            while (primed < g_eng.rate / 5 && !d->quit) {
                int n = dec_read(&d->dec, in, 1024); if (n <= 0) { if (n == 0) d->eof = 1; break; }
                int o = rs_process(&d->rs, in, n, outb, 4096);
                for (int i = 0; i < o; i++) { i64 w = (d->wpos + i) % d->ring_cap; d->ring[w * 2] = outb[i * 2]; d->ring[w * 2 + 1] = outb[i * 2 + 1]; }
                InterlockedExchange64(&d->wpos, d->wpos + o); primed += o;
            }
            InterlockedExchange(&d->seek_done, 1);
            SetEvent(g_eng.wake);
            continue;
        }
        i64 space = d->ring_cap - (d->wpos - d->rpos);
        if (!d->eof && space >= 4096 + 64) {
            int n = dec_read(&d->dec, in, 1024);
            if (n < 0) { if (d->quit) break; d->eof = 1; continue; }
            if (n == 0) { d->eof = 1; if (!ready_set) { d->state = DK_READY; ready_set = true; SetEvent(g_eng.wake); } continue; }
            float tr = d->tempo_ratio, tt = d->tempo_target;
            if (fabsf(tr - tt) > 0.0005f) {
                float max_step = 0.018f * ((float)n / Max(8000, d->dec.rate));
                if (tt > tr) tr = Min(tt, tr + max_step); else tr = Max(tt, tr - max_step);
                d->tempo_ratio = tr;
                d->rs.ratio = d->rs_base_ratio * (double)tr;
            }
            int o = rs_process(&d->rs, in, n, outb, 4096);
            for (int i = 0; i < o; i++) { i64 w = (d->wpos + i) % d->ring_cap; d->ring[w * 2] = outb[i * 2]; d->ring[w * 2 + 1] = outb[i * 2 + 1]; }
            InterlockedExchange64(&d->wpos, d->wpos + o);
            if (!ready_set && (d->wpos - d->rpos) >= g_eng.rate / 4) { d->state = DK_READY; ready_set = true; SetEvent(g_eng.wake); }
            continue;
        }
        if (!d->tail_done && s->done) {
            double dur = deck_dur(d);
            if (s->failed) { d->aud_end = d->fade_start = dur; }
            else if (t->has_fade && t->fout1 > t->fout0 && t->fout0 > 0 && t->fout1 <= dur + 0.5 && t->fout1 - t->fout0 < 30) { d->aud_end = Min((double)t->fout1, dur); d->fade_start = t->fout0; }
            else if (g_aset.smart) { TailInfo ti = analyze_tail(s, dur, &d->quit); d->aud_end = ti.end; d->fade_start = ti.fade_start; }
            else d->aud_end = d->fade_start = dur;
            if (d->dec.codec == CODEC_MP3 && !d->dec.vbr && d->dec.kbps > 0) {
                double exact = (double)(s->avail - d->dec.first_audio) * 8.0 / (d->dec.kbps * 1000.0);
                if (exact > 1) { d->duration = exact; if (d->aud_end > exact) d->aud_end = exact; }
            }
            if (g_aset.dj_mode && !s->failed && d->duration > 24.0) {
                float tb = 0.f; double tp = 0.0;
                double from = Max(0.0, d->aud_end - 24.0);
                if (analyze_bpm(s, from, 24.0, &d->quit, &tb, &tp)) { d->tail_bpm = tb; d->tail_phase = tp; d->bpm_tail_ok = 1; }
            }
            d->tail_done = 1;
            LOG("deck %s: dur %.2f lead %.2f end %.2f fade %.2f hbpm %.1f tbpm %.1f", t->id, d->duration, d->lead, d->aud_end, d->fade_start, d->dj_bpm, d->tail_bpm);
            continue;
        }
        WaitForSingleObject(d->wake, 250);
    }
    return 0;
}
static DWORD WINAPI loud_thread(void* p) {
    Deck* d = (Deck*)p; Stream* s = d->stream; Decoder dec;
    if (!dec_open(&dec, s, &d->quit)) { dec_close(&dec); return 0; }
    LoudMeter m; loud_init(&m, dec.rate);
    float buf[4096 * 2]; i64 next = (i64)dec.rate * 20; int n = 0; float lufs;
    while (!d->quit && (n = dec_read(&dec, buf, 4096)) > 0) {
        loud_feed(&m, buf, n);
        // provisional value from the first 20 s (then every 30 s); the mixer glides to it
        if (m.frames >= next) { next += (i64)dec.rate * 30; if (loud_result(&m, &lufs)) d->norm_target = loud_gain(lufs, 20.f * log10f(m.peak + 1e-9f)); }
    }
    if (!d->quit && n == 0 && s->done && !s->failed && !s->cancel && loud_result(&m, &lufs)) {
        float pk = 20.f * log10f(m.peak + 1e-9f);
        d->norm_target = loud_gain(lufs, pk);
        double want = d->track->dur_ms / 1000.0;
        if (want <= 0 || (double)m.frames / dec.rate > want * 0.9) loud_store(d->track->id, lufs, pk); // never cache a cut-off download
        LOG("loudness %s: %.1f LUFS, peak %.1f dB", d->track->id, lufs, pk);
    }
    loud_free(&m); dec_close(&dec);
    return 0;
}
static Deck* deck_new(Track* t, double start_at, Track* prev) {
    Deck* d = (Deck*)xcalloc(sizeof(Deck));
    d->track = t; d->start_at = start_at; d->state = DK_LOADING;
    d->ring_cap = g_eng.rate * RING_SEC; d->ring = (float*)xcalloc(sizeof(float) * 2 * d->ring_cap);
    d->wake = CreateEventW(0, FALSE, FALSE, 0);
    d->gapless_in = g_aset.album_gapless && prev && prev != t && prev->album_id[0] && !strcmp(prev->album_id, t->album_id) &&
                    prev->vol_idx == t->vol_idx && t->trk_idx == prev->trk_idx + 1 && t->trk_idx > 0;
    bool measure = false;
    d->norm = 1;
    if (g_aset.normalize) {
        float lufs, peak;
        if (t->has_r128) d->norm = loud_gain(t->r128_i, t->r128_tp);
        else if (loud_lookup(t->id, &lufs, &peak)) d->norm = loud_gain(lufs, peak);
        else { d->norm = powf(10.f, -4.f / 20.f); measure = true; } // SoundCloud: no data from the server
    }
    d->norm_target = d->norm;
    d->tempo_ratio = 1.f; d->tempo_target = 1.f;
    d->ms_gain = 1;
    d->stream = stream_get(t, g_aset.quality);
    d->thread = CreateThread(0, 512 * 1024, deck_thread, d, STACK_SIZE_PARAM_IS_A_RESERVATION, 0);
    if (d->thread) SetThreadPriority(d->thread, THREAD_PRIORITY_ABOVE_NORMAL);
    if (measure) {
        d->meter = CreateThread(0, 512 * 1024, loud_thread, d, STACK_SIZE_PARAM_IS_A_RESERVATION, 0);
        if (d->meter) SetThreadPriority(d->meter, THREAD_PRIORITY_BELOW_NORMAL);
    }
    return d;
}
static void deck_kill(Deck* d) { // engine lock held: move to dead list (freed on UI thread)
    if (!d) return;
    d->quit = 1; if (d->wake) SetEvent(d->wake);
    d->dead_next = g_eng.dead; g_eng.dead = d;
}
static void deck_free(Deck* d) {
    d->quit = 1; SetEvent(d->wake);
    if (d->thread) { WaitForSingleObject(d->thread, 5000); CloseHandle(d->thread); }
    if (d->meter) { WaitForSingleObject(d->meter, 5000); CloseHandle(d->meter); }
    dec_close(&d->dec); rs_free(&d->rs);
    if (d->stream) stream_release(d->stream);
    CloseHandle(d->wake); free(d->ring); free(d);
}
static void eng_gc() {
    AcquireSRWLockExclusive(&g_eng.lock); Deck* d = g_eng.dead; g_eng.dead = 0; ReleaseSRWLockExclusive(&g_eng.lock);
    while (d) { Deck* n = d->dead_next; deck_free(d); d = n; }
}
static void env_set(Deck* d, float g0, float g1, double sec, bool out) {
    d->env.on = true; d->env.t0 = d->played; d->env.len = Max<i64>(1, (i64)(sec * g_eng.rate)); d->env.g0 = g0; d->env.g1 = g1; d->env.out = out;
}
static inline float env_gain(Deck* d, i64 t) {
    if (!d->env.on) return 1.f;
    float x = (float)(t - d->env.t0) / (float)d->env.len;
    if (x <= 0) return d->env.g0;
    if (x >= 1) return d->env.g1;
    // equal-power curves: sin for fade-in, cos for fade-out
    float a = d->env.g0, b = d->env.g1;
    if (b > a) return a + (b - a) * sinf(x * PI_F * 0.5f);
    return b + (a - b) * cosf(x * PI_F * 0.5f);
}
static void outs_add(Deck* d) {
    if (g_eng.nouts == COUNT(g_eng.outs)) { deck_kill(g_eng.outs[0]); memmove(g_eng.outs, g_eng.outs + 1, sizeof(Deck*) * (COUNT(g_eng.outs) - 1)); g_eng.nouts--; }
    g_eng.outs[g_eng.nouts++] = d;
}
static void start_fadeout(Deck* d, double sec) {
    float g = env_gain(d, d->played);
    env_set(d, g, 0.f, sec, true);
    outs_add(d);
}
// plan the automatic transition cur -> next: returns t0, crossfade length (sec), and optional DJ beatmatch ratio
static void plan(Deck* c, Deck* n, double* t0, double* len, bool* out_dj = 0, float* out_ratio = 0, float* out_bpm = 0) {
    if (out_dj) *out_dj = false;
    if (out_ratio) *out_ratio = 1.f;
    if (out_bpm) *out_bpm = 0.f;
    double dur = deck_dur(c);
    double end = (c->tail_done && g_aset.smart) ? c->aud_end : dur;
    if (end <= 0) end = dur;
    if (n->gapless_in) { *t0 = dur; *len = 0; return; }
    if (!g_aset.xf_on) { *t0 = end; *len = 0; return; }
    double L = g_aset.xf_len;
    if (g_aset.smart && c->tail_done) { double nat = end - c->fade_start; if (nat > L) L = Min(nat, L * 1.6); }
    double nd = deck_dur(n);
    // DJ beatmatching: fold octave, match tempo within +/-12%, snap crossfade to beat boundary and 8/16 beats
    float cbpm = c->bpm_tail_ok ? c->tail_bpm : (c->bpm_head_ok ? c->dj_bpm : 0.f);
    double cphase = c->bpm_tail_ok ? c->tail_phase : c->beat_phase;
    float nbpm = n->bpm_head_ok ? n->dj_bpm : 0.f;
    if (g_aset.dj_mode && cbpm >= 65.f && nbpm >= 65.f) {
        float mb = nbpm;
        while (mb < cbpm * 0.72f) mb *= 2.f;
        while (mb > cbpm * 1.42f) mb *= 0.5f;
        float ratio = cbpm / mb;
        if (ratio >= 0.88f && ratio <= 1.12f) {
            double period = 60.0 / cbpm;
            double len16 = period * 16.0, len8 = period * 8.0;
            double dl = (len16 <= 14.0 && len16 <= dur * 0.25) ? len16 : len8;
            L = Clamp(dl, 3.0, 14.0);
            double raw_t0 = end - L;
            // snap raw_t0 to nearest beat on outgoing track
            double kbeat = round((raw_t0 - cphase) / period);
            double snapped = cphase + kbeat * period;
            if (snapped > end - 2.0) snapped -= period;
            if (snapped > 1.0 && snapped < end - 1.5) {
                L = end - snapped;
                *t0 = snapped; *len = L;
                if (out_dj) *out_dj = true;
                if (out_ratio) *out_ratio = ratio;
                if (out_bpm) *out_bpm = cbpm;
                return;
            }
        }
    }
    L = Min(L, dur / 3.0); if (nd > 0) L = Min(L, nd / 3.0);
    if (L < 0.2) L = 0;
    *t0 = end - L; *len = L;
}
static void eng_mix(float* out, int n) {
    Engine* e = &g_eng;
    memset(out, 0, sizeof(float) * 2 * n);
    AcquireSRWLockExclusive(&e->lock);
    // --- decisions ---
    if (e->pend) {
        Deck* p = e->pend;
        if (p->state == DK_ERROR) { eng_post(EV_ERROR, p->track); deck_kill(p); e->pend = 0; }
        else if (p->state == DK_READY) {
            if (e->cur) { e->last_played_sec = deck_pos(e->cur); e->last_track = e->cur->track; start_fadeout(e->cur, 0.55); env_set(p, 0.f, 1.f, 0.55, false); e->xf_active = 1; e->xf_len = (i64)(0.55 * e->rate); e->xf_t = 0; e->dj_xf_active = 0; }
            else env_set(p, 0.f, 1.f, 0.08, false);
            e->cur = p; e->pend = 0; p->started = true; e->paused = false;
            eng_post(EV_STARTED_MANUAL, p->track);
        }
    }
    if (e->cur && !e->pend && !e->paused) {
        Deck* c = e->cur;
        i64 cav = c->wpos - c->rpos;
        bool tail_here = c->eof && cav <= n && c->ms == MS_NORMAL; // current track runs out inside this buffer
        Deck* nx = e->next;
        if (nx && nx->state == DK_ERROR) { eng_post(EV_ERROR, nx->track); deck_kill(nx); e->next = nx = 0; }
        if (nx && nx->state == DK_READY && c->ms == MS_NORMAL) {
            double t0, len; bool is_dj = false; float dj_ratio = 1.f, dj_bpm = 0.f;
            plan(c, nx, &t0, &len, &is_dj, &dj_ratio, &dj_bpm);
            double pos = deck_pos(c), dur = deck_dur(c);
            bool hard_end = nx->gapless_in || len <= 0;
            bool trimmed = !nx->gapless_in && len <= 0 && t0 < dur - 0.08; // smart end: skip trailing silence
            bool go = tail_here || (hard_end ? (trimmed && pos + (double)n / e->rate >= t0) : (pos + (double)n / e->rate >= t0));
            if (go) {
                e->last_played_sec = pos; e->last_track = c->track;
                if (tail_here) {
                    c->env.on = false; outs_add(c); nx->env.on = false; nx->delay_n = (int)cav;
                    e->dj_xf_active = 0;
                } else if (!hard_end) {
                    double L = Min(len, Max(0.4, (c->tail_done ? c->aud_end : dur) - pos));
                    double remain = Max(0.0, dur - pos);
                    if (L > remain + 0.05) L = Max(0.05, remain);
                    c->dj_bass_swap = is_dj;
                    c->hpf_lp_l = c->hpf_lp_r = 0.f;
                    if (is_dj) {
                        nx->tempo_ratio = dj_ratio;
                        nx->tempo_target = 1.0f; // transparently glide back to native tempo
                        nx->rs.ratio = nx->rs_base_ratio * (double)dj_ratio;
                        e->dj_xf_active = 1;
                        e->dj_bpm_disp = dj_bpm;
                    } else {
                        e->dj_xf_active = 0;
                        e->dj_bpm_disp = 0.f;
                    }
                    start_fadeout(c, L); env_set(nx, 0.f, 1.f, L, false);
                    e->xf_active = 1; e->xf_len = (i64)(L * e->rate); e->xf_t = 0;
                } else { start_fadeout(c, 0.012); nx->env.on = false; e->dj_xf_active = 0; }
                e->cur = nx; e->next = 0; nx->started = true;
                eng_post(EV_STARTED_AUTO, nx->track);
            }
        } else if (c->eof && cav == 0 && c->ms == MS_NORMAL && !nx) {
            e->last_played_sec = deck_pos(c); e->last_track = c->track;
            deck_kill(c); e->cur = 0; eng_post(EV_ENDED, 0);
        }
    }
    // --- render ---
    float* tmp = e->tmpbuf;
    Deck* list[8]; int nl = 0;
    if (e->cur) list[nl++] = e->cur;
    for (int i = 0; i < e->nouts; i++) list[nl++] = e->outs[i];
    bool any_underrun = false;
    bool hold = e->paused && e->pause_gain <= 0.0001f;
    float hpf_a = 1.f - expf(-2.f * PI_F * 165.f / Max(8000, e->rate));
    if (!hold) for (int li = 0; li < nl; li++) {
        Deck* d = list[li];
        if (d->state != DK_READY && d->state != DK_LOADING) continue;
        if (d->ms == MS_SEEK_WAIT) {
            if (d->seek_done) { d->seek_done = 0; d->ms = MS_SEEK_IN; d->ms_t = 0; }
            else continue;
        }
        int off = Clamp(d->delay_n, 0, n); d->delay_n = 0;
        i64 avail = d->wpos - d->rpos;
        int k = (int)Min<i64>(avail, n - off);
        if (k < n - off && !d->eof && d == e->cur) any_underrun = true;
        i64 rp = d->rpos;
        for (int i = 0; i < k; i++) { i64 r = (rp + i) % d->ring_cap; tmp[i * 2] = d->ring[r * 2]; tmp[i * 2 + 1] = d->ring[r * 2 + 1]; }
        float* o2 = out + off * 2;
        float target = d->norm_target, step = 1.f; // glide to a newly measured level (8 dB/s, inaudible as a jump)
        if (target != d->norm) {
            if (d->played == 0) d->norm = target;
            else step = powf(10.f, (target > d->norm ? 8.f : -8.f) / 20.f / e->rate);
        }
        bool do_swap = d->dj_bass_swap && d->env.on && d->env.out;
        for (int i = 0; i < k; i++) {
            if (step != 1.f) { d->norm *= step; if ((step > 1.f) == (d->norm > target)) { d->norm = target; step = 1.f; } }
            float g = env_gain(d, d->played + i) * d->norm;
            if (d->ms == MS_SEEK_OUT) { float x = 1.f - (float)(d->ms_t + i) / (0.025f * e->rate); if (x <= 0) { k = i; break; } g *= x; }
            else if (d->ms == MS_SEEK_IN) { float x = (float)(d->ms_t + i) / (0.04f * e->rate); if (x < 1) g *= x; }
            float xl = tmp[i * 2], xr = tmp[i * 2 + 1];
            if (do_swap) {
                float p = sat((float)(d->played + i - d->env.t0) / Max(1.f, (float)d->env.len));
                float cut = sat(p * 1.4f); // smoothly roll off outgoing bass so kick drums don't clash
                d->hpf_lp_l += (xl - d->hpf_lp_l) * hpf_a;
                d->hpf_lp_r += (xr - d->hpf_lp_r) * hpf_a;
                xl = xl - d->hpf_lp_l * cut;
                xr = xr - d->hpf_lp_r * cut;
            }
            o2[i * 2] += xl * g; o2[i * 2 + 1] += xr * g;
        }
        InterlockedExchange64(&d->rpos, rp + k);
        d->played += k;
        if (d->ms == MS_SEEK_OUT || d->ms == MS_SEEK_IN) d->ms_t += k;
        if (d->ms == MS_SEEK_OUT && (k < n || d->ms_t >= (i64)(0.025f * e->rate))) { d->ms = MS_SEEK_WAIT; d->seek_done = 0; InterlockedExchange(&d->seek_req, 1); SetEvent(d->wake); }
        if (d->ms == MS_SEEK_IN && d->ms_t >= (i64)(0.04f * e->rate)) d->ms = MS_NORMAL;
        if (d->seek_req || d->ring_cap - (d->wpos - d->rpos) >= d->ring_cap / 4) SetEvent(d->wake); // wake decoder in batches
    }
    // finished outgoing decks
    for (int i = 0; i < e->nouts; i++) {
        Deck* d = e->outs[i];
        bool done = (d->env.on && d->env.out && d->played >= d->env.t0 + d->env.len) || (d->eof && d->wpos == d->rpos) || d->state == DK_ERROR;
        if (done) { deck_kill(d); memmove(e->outs + i, e->outs + i + 1, sizeof(Deck*) * (e->nouts - i - 1)); e->nouts--; i--; }
    }
    if (e->xf_active) { e->xf_t += n; e->xf_prog = (float)Min(1.0, (double)e->xf_t / Max<i64>(1, e->xf_len)); if (e->xf_t >= e->xf_len) { e->xf_active = 0; e->dj_xf_active = 0; } }
    e->buffering = (e->pend && e->pend->state == DK_LOADING) || any_underrun || (e->cur && e->cur->ms == MS_SEEK_WAIT);
    bool paused = e->paused;
    ReleaseSRWLockExclusive(&e->lock);
    // --- master EQ: after both decks have been mixed, before volume / protection ---
    EqParams ep;
    AcquireSRWLockShared(&g_eq_lock); ep = g_eq_params; ReleaseSRWLockShared(&g_eq_lock);
    eq_process(&g_eq_dsp, ep, out, n, e->rate);
    // --- master: pause fade, volume, limiter, meters ---
    float pt = paused ? 0.f : 1.f;
    float pstep = 1.f / (0.14f * e->rate);
    float vk = 1.f - expf(-1.f / (0.04f * e->rate));
    double acc = 0, ab[3] = { 0, 0, 0 };
    float a1 = 1.f - expf(-2 * PI_F * 180.f / e->rate), a2 = 1.f - expf(-2 * PI_F * 2600.f / e->rate);
    for (int i = 0; i < n; i++) {
        if (e->pause_gain < pt) e->pause_gain = Min(pt, e->pause_gain + pstep); else if (e->pause_gain > pt) e->pause_gain = Max(pt, e->pause_gain - pstep);
        e->vol += (e->vol_target - e->vol) * vk;
        float vg = e->vol * e->vol;
        float pg = e->pause_gain; pg = pg * pg * (3 - 2 * pg);
        float g = vg * pg;
        viz_put(i, 0.5f * (out[i * 2] + out[i * 2 + 1]) * pg); // visuals: post-EQ, pre-volume (pause fades it out)
        for (int c = 0; c < 2; c++) {
            float x = out[i * 2 + c] * g;
            float ax = fabsf(x);
            if (ax > 0.9f) { float y = 0.9f + 0.1f * tanhf((ax - 0.9f) / 0.1f); x = x < 0 ? -y : y; }
            out[i * 2 + c] = x;
        }
        float m = 0.5f * (out[i * 2] + out[i * 2 + 1]);
        acc += m * m;
        e->lp1[0] += (m - e->lp1[0]) * a1; e->lp2[0] += (m - e->lp2[0]) * a2;
        float lo = e->lp1[0], mid = e->lp2[0] - e->lp1[0], hi = m - e->lp2[0];
        ab[0] += lo * lo; ab[1] += mid * mid; ab[2] += hi * hi;
    }
    viz_analyze(n);
    float rms = n ? sqrtf((float)(acc / n)) : 0;
    float lv = e->level; lv = rms > lv ? lv + (rms - lv) * 0.6f : lv * 0.92f; e->level = lv;
    for (int b = 0; b < 3; b++) { float r = n ? sqrtf((float)(ab[b] / n)) : 0; float o = e->band[b]; e->band[b] = r > o ? o + (r - o) * 0.6f : o * 0.9f; }
    if (e->cap) fwrite(out, sizeof(float) * 2, n, e->cap);
}

#ifdef __linux__
#include "audio_linux.h"
#else
// ---- WASAPI device ----
enum { FMT_F32 = 0, FMT_S16, FMT_S24, FMT_S32, FMT_SELF };
struct NotifyClient : IMMNotificationClient {
    LONG ref = 1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** p) override {
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IMMNotificationClient)) { *p = this; AddRef(); return S_OK; }
        *p = 0; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&ref); }
    ULONG STDMETHODCALLTYPE Release() override { return InterlockedDecrement(&ref); }
    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) override {
        if (flow == eRender && role == eConsole) { InterlockedExchange(&g_eng.dev_changed, 1); SetEvent(g_eng.wake); }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }
};
static NotifyClient g_notify;
static void dev_close() {
    Engine* e = &g_eng;
    if (e->ac && e->started) e->ac->Stop();
    e->started = false;
    SAFE_RELEASE(e->rc); SAFE_RELEASE(e->ac); e->dev_ok = false;
}
static bool dev_open() {
    Engine* e = &g_eng;
    dev_close();
    if (!e->en) {
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), 0, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&e->en))) return false;
        e->en->RegisterEndpointNotificationCallback(&g_notify);
    }
    IMMDevice* dev = 0;
    if (FAILED(e->en->GetDefaultAudioEndpoint(eRender, eConsole, &dev))) return false;
    HRESULT hr = dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, 0, (void**)&e->ac);
    dev->Release();
    if (FAILED(hr)) return false;
    WAVEFORMATEX* mix = 0;
    if (FAILED(e->ac->GetMixFormat(&mix))) { SAFE_RELEASE(e->ac); return false; }
    if (!e->rate) e->rate = (int)mix->nSamplesPerSec;
    // preferred: our own float stereo format at engine rate with automatic conversion
    WAVEFORMATEXTENSIBLE wf; memset(&wf, 0, sizeof wf);
    wf.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE; wf.Format.nChannels = 2; wf.Format.nSamplesPerSec = e->rate;
    wf.Format.wBitsPerSample = 32; wf.Format.nBlockAlign = 8; wf.Format.nAvgBytesPerSec = e->rate * 8; wf.Format.cbSize = 22;
    wf.Samples.wValidBitsPerSample = 32; wf.dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    wf.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
    DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | 0x80000000 /*AUTOCONVERTPCM*/ | 0x08000000 /*SRC_DEFAULT_QUALITY*/;
    hr = e->ac->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 1000000, 0, (WAVEFORMATEX*)&wf, 0);
    if (SUCCEEDED(hr)) { e->dev_fmt = FMT_SELF; e->dev_ch = 2; }
    else {
        // fall back to the device mix format
        SAFE_RELEASE(e->ac);
        if (FAILED(e->en->GetDefaultAudioEndpoint(eRender, eConsole, &dev))) { CoTaskMemFree(mix); return false; }
        hr = dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, 0, (void**)&e->ac); dev->Release();
        if (FAILED(hr)) { CoTaskMemFree(mix); return false; }
        if ((int)mix->nSamplesPerSec != e->rate) LOG("device rate changed %d -> %lu", e->rate, mix->nSamplesPerSec);
        hr = e->ac->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 1000000, 0, mix, 0);
        if (FAILED(hr)) { CoTaskMemFree(mix); SAFE_RELEASE(e->ac); LOG("audio init failed %08lx", hr); return false; }
        e->dev_ch = mix->nChannels;
        bool isf = mix->wFormatTag == WAVE_FORMAT_IEEE_FLOAT || (mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE && ((WAVEFORMATEXTENSIBLE*)mix)->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT);
        e->dev_fmt = isf ? FMT_F32 : mix->wBitsPerSample == 16 ? FMT_S16 : mix->wBitsPerSample == 24 ? FMT_S24 : FMT_S32;
    }
    CoTaskMemFree(mix);
    e->ac->GetBufferSize(&e->buf_frames);
    { REFERENCE_TIME sl = 0; e->dev_lat = SUCCEEDED(e->ac->GetStreamLatency(&sl)) ? (int)(sl * e->rate / 10000000) : 0; }
    e->ac->SetEventHandle(e->ev);
    if (FAILED(e->ac->GetService(__uuidof(IAudioRenderClient), (void**)&e->rc))) { SAFE_RELEASE(e->ac); return false; }
    IAudioSessionControl* sc = 0;
    if (SUCCEEDED(e->ac->GetService(__uuidof(IAudioSessionControl), (void**)&sc))) { sc->SetDisplayName(L"Plavno", 0); sc->Release(); }
    e->dev_ok = true; e->started = false;
    LOG("audio device ok: rate %d fmt %d ch %d buf %u", e->rate, e->dev_fmt, e->dev_ch, e->buf_frames);
    return true;
}
static void dev_write(BYTE* dst, const float* src, int n) {
    Engine* e = &g_eng;
    if (e->dev_fmt == FMT_SELF) { memcpy(dst, src, sizeof(float) * 2 * n); return; }
    int ch = e->dev_ch;
    for (int i = 0; i < n; i++) for (int c = 0; c < ch; c++) {
        float x = c < 2 ? src[i * 2 + c] : 0.f; if (ch == 1) x = 0.5f * (src[i * 2] + src[i * 2 + 1]);
        x = Clamp(x, -1.f, 1.f);
        switch (e->dev_fmt) {
            case FMT_F32: ((float*)dst)[i * ch + c] = x; break;
            case FMT_S16: ((short*)dst)[i * ch + c] = (short)lrintf(x * 32767.f); break;
            case FMT_S24: { int v = (int)lrintf(x * 8388607.f); BYTE* b = dst + (i * ch + c) * 3; b[0] = (BYTE)v; b[1] = (BYTE)(v >> 8); b[2] = (BYTE)(v >> 16); break; }
            default: ((int*)dst)[i * ch + c] = (int)lrint((double)x * 2147483647.0); break;
        }
    }
}
static bool eng_has_work() {
    Engine* e = &g_eng;
    if (e->pend) return true;
    if (e->paused) return e->pause_gain > 0.0001f;
    return e->cur || e->nouts;
}
static DWORD WINAPI eng_thread(void*) {
    Engine* e = &g_eng;
    CoInitializeEx(0, COINIT_MULTITHREADED);
    DWORD ti = 0; HANDLE avrt = AvSetMmThreadCharacteristicsW(L"Audio", &ti);
    if (!dev_open()) LOG("no audio device");
    while (!e->quit) {
        if (e->dev_changed) { InterlockedExchange(&e->dev_changed, 0); dev_open(); }
        bool work;
        AcquireSRWLockShared(&e->lock); work = eng_has_work(); ReleaseSRWLockShared(&e->lock);
        if (!e->dev_ok) { WaitForSingleObject(e->wake, 1000); if (!e->dev_ok) dev_open(); continue; }
        if (!work) {
            if (e->started) { if (now_sec() - e->idle_since > 1.5) { e->ac->Stop(); e->ac->Reset(); e->started = false; continue; } } // idle: release the device, then sleep
            else { WaitForSingleObject(e->wake, INFINITE); e->idle_since = now_sec(); continue; }
        } else e->idle_since = now_sec();
        if (!e->started) {
            // pre-fill silence then start
            BYTE* b; if (SUCCEEDED(e->rc->GetBuffer(e->buf_frames / 2, &b))) e->rc->ReleaseBuffer(e->buf_frames / 2, AUDCLNT_BUFFERFLAGS_SILENT);
            if (FAILED(e->ac->Start())) { dev_open(); continue; }
            e->started = true;
        }
        HANDLE hs[2] = { e->ev, e->wake };
        WaitForMultipleObjects(2, hs, FALSE, 200);
        UINT32 pad = 0;
        HRESULT hr = e->ac->GetCurrentPadding(&pad);
        if (hr == AUDCLNT_E_DEVICE_INVALIDATED || hr == AUDCLNT_E_SERVICE_NOT_RUNNING) { dev_open(); continue; }
        if (FAILED(hr)) continue;
        int avail = (int)(e->buf_frames - pad);
        if (avail <= 0) continue;
        if (avail > e->mixcap) { e->mixcap = avail; e->mixbuf = (float*)xrealloc(e->mixbuf, sizeof(float) * 2 * avail); e->tmpbuf = (float*)xrealloc(e->tmpbuf, sizeof(float) * 2 * avail); }
        BYTE* buf = 0;
        if (FAILED(e->rc->GetBuffer(avail, &buf))) continue;
        g_viz.lat = (LONG)(pad + avail) + e->dev_lat; // frames ahead of the DAC once this block is queued
        eng_mix(e->mixbuf, avail);
        dev_write(buf, e->mixbuf, avail);
        e->rc->ReleaseBuffer(avail, 0);
    }
    dev_close();
    if (avrt) AvRevertMmThreadCharacteristics(avrt);
    return 0;
}
static void eng_init() {
    Engine* e = &g_eng;
    InitializeSRWLock(&e->lock);
    e->ev = CreateEventW(0, FALSE, FALSE, 0); e->wake = CreateEventW(0, FALSE, FALSE, 0);
    e->vol = e->vol_target = 0.8f; e->pause_gain = 1.f;
    // determine engine rate up front
    IMMDeviceEnumerator* en = 0; e->rate = 48000;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), 0, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&en))) {
        IMMDevice* dev = 0;
        if (SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev))) {
            IAudioClient* ac = 0;
            if (SUCCEEDED(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, 0, (void**)&ac))) { WAVEFORMATEX* m = 0; if (SUCCEEDED(ac->GetMixFormat(&m))) { e->rate = (int)m->nSamplesPerSec; CoTaskMemFree(m); } ac->Release(); }
            dev->Release();
        }
        en->Release();
    }
    if (e->rate < 8000 || e->rate > 384000) e->rate = 48000;
    viz_init(e->rate);
    const char* cap = getenv("PLAVNO_CAPTURE");
    if (cap && cap[0]) e->cap = fopen(cap, "wb");
    e->mixcap = 8192; e->mixbuf = (float*)xmalloc(sizeof(float) * 2 * e->mixcap); e->tmpbuf = (float*)xmalloc(sizeof(float) * 2 * e->mixcap);
    e->thread = CreateThread(0, 256 * 1024, eng_thread, 0, STACK_SIZE_PARAM_IS_A_RESERVATION, 0);
    if (e->thread) SetThreadPriority(e->thread, THREAD_PRIORITY_TIME_CRITICAL);
}
#endif
static void eng_shutdown() {
    g_eng.quit = 1; SetEvent(g_eng.wake);
    if (g_eng.thread) WaitForSingleObject(g_eng.thread, 2000);
    if (g_eng.cap) { fclose(g_eng.cap); g_eng.cap = 0; }
}
// ---- public API (UI thread) ----
static void eng_play(Track* t, double start_at = 0) {
    Engine* e = &g_eng;
    AcquireSRWLockExclusive(&e->lock);
    Deck* d = 0;
    if (e->next && e->next->track == t && start_at <= 0 && e->next->state != DK_ERROR) { d = e->next; e->next = 0; }
    if (e->next) { deck_kill(e->next); e->next = 0; }
    if (!d) d = deck_new(t, start_at, 0);
    if (e->pend) deck_kill(e->pend);
    e->pend = d;
    if (e->cur && d->state != DK_READY) { e->last_played_sec = deck_pos(e->cur); e->last_track = e->cur->track; start_fadeout(e->cur, 0.3); e->cur = 0; }
    e->paused = false;
    ReleaseSRWLockExclusive(&e->lock);
    SetEvent(e->wake);
}
static void eng_set_next(Track* t) {
    Engine* e = &g_eng;
    AcquireSRWLockExclusive(&e->lock);
    if (!(e->next && e->next->track == t)) {
        if (e->next) { deck_kill(e->next); e->next = 0; }
        if (t) { Track* prev = e->pend ? e->pend->track : e->cur ? e->cur->track : 0; e->next = deck_new(t, 0, prev); }
    }
    ReleaseSRWLockExclusive(&e->lock);
}
static void eng_pause(bool p) { AcquireSRWLockExclusive(&g_eng.lock); g_eng.paused = p; ReleaseSRWLockExclusive(&g_eng.lock); SetEvent(g_eng.wake); }
static void eng_seek(double sec) {
    Engine* e = &g_eng;
    AcquireSRWLockExclusive(&e->lock);
    Deck* c = e->cur;
    if (c && c->state == DK_READY) {
        double du = deck_dur(c); if (du > 0) sec = Clamp(sec, 0.0, Max(0.0, du - 0.25));
        for (int i = 0; i < e->nouts; i++) deck_kill(e->outs[i]);
        e->nouts = 0; e->xf_active = 0;
        c->env.on = false; c->seek_target = sec;
        if (c->ms == MS_NORMAL || c->ms == MS_SEEK_IN) { c->ms = MS_SEEK_OUT; c->ms_t = 0; }
        else if (c->ms == MS_SEEK_WAIT && !c->seek_req) { c->seek_done = 0; InterlockedExchange(&c->seek_req, 1); SetEvent(c->wake); }
        c->tail_done = c->tail_done; 
    }
    ReleaseSRWLockExclusive(&e->lock);
    SetEvent(e->wake);
}
static void eng_stop() {
    Engine* e = &g_eng;
    AcquireSRWLockExclusive(&e->lock);
    if (e->cur) start_fadeout(e->cur, 0.25);
    e->cur = 0; if (e->pend) deck_kill(e->pend); e->pend = 0; if (e->next) deck_kill(e->next); e->next = 0;
    ReleaseSRWLockExclusive(&e->lock);
    SetEvent(e->wake);
}
static void eng_volume(float v) { g_eng.vol_target = Clamp(v, 0.f, 1.f); }
struct EngState { Track* track; double pos, dur; bool paused, buffering, loading; float xf; bool dj_active; float dj_bpm; };
static EngState eng_state() {
    EngState s; memset(&s, 0, sizeof s);
    Engine* e = &g_eng;
    AcquireSRWLockShared(&e->lock);
    Deck* d = e->pend ? e->pend : e->cur;
    if (d) { s.track = d->track; s.pos = d == e->pend ? d->start_at : deck_pos(d); s.dur = deck_dur(d); s.loading = d->state == DK_LOADING; }
    s.paused = e->paused; s.buffering = e->buffering != 0; s.xf = e->xf_active ? e->xf_prog : -1;
    s.dj_active = e->xf_active && e->dj_xf_active;
    s.dj_bpm = e->dj_bpm_disp;
    ReleaseSRWLockShared(&e->lock);
    return s;
}
// one consistent engine snapshot per UI frame (every widget sees the same track/position)
static EngState g_fes; static bool g_fes_ok;
static EngState fes() { if (!g_fes_ok) { g_fes = eng_state(); g_fes_ok = true; } return g_fes; }
