// Plavno — HLS fMP4 (CMAF) AAC: progressive demuxer + FAAD2 decoder.
// Portable (no Windows types): the same code is used by the app and by tests/aac_test.cpp.
#pragma once
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include "../third_party/faad/neaacdec.h"

struct AacSrc {                                  // progressive byte source
    void* ctx;
    const uint8_t* (*base)(void* ctx);           // stable buffer start
    int64_t (*wait)(void* ctx, int64_t end);     // blocks until >= end bytes are available or the data ended / aborted
};
struct AacSample { int64_t off; uint32_t size; int64_t t; };
struct AacFrag { int64_t moof, t0, t1; };          // fragment (moof offset) covering stream time [t0, t1)
struct AacDemux {
    AacSrc src;
    int64_t pos;                                 // next top-level box to parse
    uint32_t timescale; uint8_t asc[64]; int asc_len; int ch_hint, sr_hint;
    bool have_moov, encrypted, bad;
    uint32_t trex_dur, trex_size;
    AacSample* samp; int nsamp, capsamp, isamp; int64_t frag_end_t;
    AacFrag* frags; int nfrags, capfrags; int cur;
    NeAACDecHandle h;
    int rate, ch;                                // decoded output format (known after aac_open)
    int64_t t_first;                             // stream time of the first output sample from the start (decoder delay)
    float* pcm; int pcm_cap;                     // last decoded frame, interleaved
    AacSample prime; bool have_prime;            // frame to feed (output dropped) before the next sample after a seek
};

static inline uint32_t aac_be32(const uint8_t* p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
static inline uint64_t aac_be64(const uint8_t* p) { return ((uint64_t)aac_be32(p) << 32) | aac_be32(p + 4); }
static inline bool aac_need(AacDemux* d, int64_t end) { return d->src.wait(d->src.ctx, end) >= end; }

// box header at absolute offset `off`; returns false when the data ended
static bool aac_box(AacDemux* d, int64_t off, int64_t* size, uint32_t* type, int* hdr) {
    if (!aac_need(d, off + 8)) return false;
    const uint8_t* p = d->src.base(d->src.ctx) + off;
    uint64_t sz = aac_be32(p); *type = aac_be32(p + 4); *hdr = 8;
    if (sz == 1) { if (!aac_need(d, off + 16)) return false; p = d->src.base(d->src.ctx) + off; sz = aac_be64(p + 8); *hdr = 16; }
    if (sz != 0 && sz < (uint64_t)*hdr) return false;
    *size = (int64_t)sz; return true;
}
#define AAC_FCC(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

// MPEG-4 descriptor length (1..4 bytes, 7 bits each)
static int aac_desc_len(const uint8_t* p, const uint8_t* e, uint32_t* len) {
    uint32_t v = 0; int n = 0;
    while (p + n < e && n < 4) { uint8_t b = p[n++]; v = (v << 7) | (b & 0x7F); if (!(b & 0x80)) { *len = v; return n; } }
    return 0;
}
static void aac_parse_esds(AacDemux* d, const uint8_t* p, const uint8_t* e) {
    p += 4; // version + flags
    while (p + 2 <= e) {
        uint8_t tag = *p++; uint32_t len; int n = aac_desc_len(p, e, &len); if (!n) return; p += n;
        const uint8_t* body = p; if (body + len > e) len = (uint32_t)(e - body);
        if (tag == 0x03) { p = body + 3; if (p > e) return; uint8_t fl = body[2]; if (fl & 0x80) p += 2; if (fl & 0x40) { if (p >= e) return; p += 1 + *p; } if (fl & 0x20) p += 2; continue; }
        if (tag == 0x04) { p = body + 13; continue; }
        if (tag == 0x05) { int k = (int)(len < sizeof d->asc ? len : sizeof d->asc); memcpy(d->asc, body, k); d->asc_len = k; return; }
        p = body + len;
    }
}
// walk a container's children inside [p, e)
static void aac_parse_moov(AacDemux* d, const uint8_t* p, const uint8_t* e, int depth) {
    while (p + 8 <= e && depth < 10) {
        uint64_t sz = aac_be32(p); uint32_t ty = aac_be32(p + 4); int hl = 8;
        if (sz == 1) { if (p + 16 > e) return; sz = aac_be64(p + 8); hl = 16; }
        if (sz == 0) sz = (uint64_t)(e - p);
        if (sz < (uint64_t)hl || sz > (uint64_t)(e - p)) return;
        const uint8_t* b = p + hl; const uint8_t* be = p + sz;
        switch (ty) {
            case AAC_FCC('t','r','a','k'): case AAC_FCC('m','d','i','a'): case AAC_FCC('m','i','n','f'): case AAC_FCC('s','t','b','l'): case AAC_FCC('m','v','e','x'):
                aac_parse_moov(d, b, be, depth + 1); break;
            case AAC_FCC('m','d','h','d'):
                if (be - b >= 24) d->timescale = b[0] == 1 ? (be - b >= 32 ? aac_be32(b + 20) : 0) : aac_be32(b + 12);
                break;
            case AAC_FCC('s','t','s','d'): aac_parse_moov(d, b + 8, be, depth + 1); break;
            case AAC_FCC('e','n','c','a'): d->encrypted = true; // fallthrough: still read the config
            case AAC_FCC('m','p','4','a'):
                if (be - b >= 28) { d->ch_hint = (b[16] << 8) | b[17]; d->sr_hint = (int)(aac_be32(b + 24) >> 16); aac_parse_moov(d, b + 28, be, depth + 1); }
                break;
            case AAC_FCC('e','s','d','s'): aac_parse_esds(d, b, be); break;
            case AAC_FCC('t','r','e','x'): if (be - b >= 24) { d->trex_dur = aac_be32(b + 12); d->trex_size = aac_be32(b + 16); } break;
            case AAC_FCC('s','i','n','f'): d->encrypted = true; break;
        }
        p = be;
    }
}
static void aac_push_sample(AacDemux* d, int64_t off, uint32_t size, int64_t t) {
    if (d->nsamp == d->capsamp) { d->capsamp = d->capsamp ? d->capsamp * 2 : 512; d->samp = (AacSample*)realloc(d->samp, sizeof(AacSample) * d->capsamp); }
    d->samp[d->nsamp].off = off; d->samp[d->nsamp].size = size; d->samp[d->nsamp].t = t; d->nsamp++;
}
// parse one moof at `moof` (fully available) into the sample table
static bool aac_parse_moof(AacDemux* d, int64_t moof, int64_t size, int hl, int64_t t_default) {
    const uint8_t* base = d->src.base(d->src.ctx);
    const uint8_t* p = base + moof + hl; const uint8_t* e = base + moof + size;
    d->nsamp = 0; d->isamp = 0;
    int64_t t0 = -1, t = t_default;
    while (p + 8 <= e) {
        uint32_t sz = aac_be32(p), ty = aac_be32(p + 4);
        if (sz < 8 || sz > (uint32_t)(e - p)) break;
        if (ty == AAC_FCC('t','r','a','f')) {
            const uint8_t* q = p + 8; const uint8_t* qe = p + sz;
            uint32_t tf = 0, def_dur = d->trex_dur, def_size = d->trex_size; int64_t base_off = moof; bool have_tfhd = false;
            int64_t data_end = moof; // where the previous trun's data ended
            while (q + 8 <= qe) {
                uint32_t bs = aac_be32(q), bt = aac_be32(q + 4);
                if (bs < 8 || bs > (uint32_t)(qe - q)) break;
                const uint8_t* b = q + 8; const uint8_t* bend = q + bs;
                if (bt == AAC_FCC('t','f','h','d') && bend - b >= 8) {
                    tf = aac_be32(b) & 0xFFFFFF; const uint8_t* r = b + 8; have_tfhd = true;
                    if (tf & 0x1) { if (r + 8 > bend) return false; base_off = (int64_t)aac_be64(r); r += 8; }
                    if (tf & 0x2) r += 4;
                    if (tf & 0x8) { if (r + 4 > bend) return false; def_dur = aac_be32(r); r += 4; }
                    if (tf & 0x10) { if (r + 4 > bend) return false; def_size = aac_be32(r); r += 4; }
                    data_end = base_off;
                } else if (bt == AAC_FCC('t','f','d','t') && bend - b >= 8) {
                    t0 = b[0] == 1 ? (bend - b >= 12 ? (int64_t)aac_be64(b + 4) : 0) : (int64_t)aac_be32(b + 4);
                    t = t0;
                } else if (bt == AAC_FCC('t','r','u','n') && bend - b >= 8 && have_tfhd) {
                    uint32_t fl = aac_be32(b) & 0xFFFFFF, cnt = aac_be32(b + 4); const uint8_t* r = b + 8;
                    int64_t off = data_end;
                    if (fl & 0x1) { if (r + 4 > bend) return false; off = base_off + (int32_t)aac_be32(r); r += 4; }
                    if (fl & 0x4) r += 4;
                    int per = ((fl & 0x100) ? 4 : 0) + ((fl & 0x200) ? 4 : 0) + ((fl & 0x400) ? 4 : 0) + ((fl & 0x800) ? 4 : 0);
                    if (cnt > 100000 || (int64_t)cnt * per > bend - r) return false;
                    for (uint32_t i = 0; i < cnt; i++) {
                        uint32_t du = def_dur, sz2 = def_size;
                        if (fl & 0x100) { du = aac_be32(r); r += 4; }
                        if (fl & 0x200) { sz2 = aac_be32(r); r += 4; }
                        if (fl & 0x400) r += 4;
                        if (fl & 0x800) r += 4;
                        if (sz2 && sz2 < (1u << 20)) aac_push_sample(d, off, sz2, t);
                        off += sz2; t += du ? du : 1024;
                    }
                    data_end = off;
                }
                q = bend;
            }
        }
        p += sz;
    }
    d->frag_end_t = t;
    return true;
}
static int aac_frag_find(AacDemux* d, int64_t moof) {  // index, or -(insertion point)-1
    int lo = 0, hi = d->nfrags - 1;
    while (lo <= hi) { int mid = (lo + hi) / 2; if (d->frags[mid].moof == moof) return mid; if (d->frags[mid].moof < moof) lo = mid + 1; else hi = mid - 1; }
    return -(lo + 1);
}
// advance to the next moof (parsing moov on the way); false at end of data
static bool aac_next_frag(AacDemux* d) {
    for (int guard = 0; guard < 100000; guard++) {
        int64_t size; uint32_t ty; int hl;
        if (!aac_box(d, d->pos, &size, &ty, &hl)) return false;
        if (size == 0) return false; // "to end of file" boxes are not used in segmented streams
        if (ty == AAC_FCC('m','o','o','v') || ty == AAC_FCC('m','o','o','f')) {
            if (size > (64 << 20) || !aac_need(d, d->pos + size)) return false;
            const uint8_t* b = d->src.base(d->src.ctx);
            int64_t at = d->pos; d->pos += size;
            if (ty == AAC_FCC('m','o','o','v')) { aac_parse_moov(d, b + at + hl, b + at + size, 0); d->have_moov = true; continue; }
            int fi = aac_frag_find(d, at), ins = fi < 0 ? -(fi + 1) : fi;
            int64_t tdef = fi >= 0 ? d->frags[fi].t0 : ins > 0 ? d->frags[ins - 1].t1 : 0; // used only without tfdt
            if (!aac_parse_moof(d, at, size, hl, tdef)) { d->bad = true; return false; }
            if (!d->nsamp) continue;
            if (fi < 0) {
                if (d->nfrags == d->capfrags) { d->capfrags = d->capfrags ? d->capfrags * 2 : 64; d->frags = (AacFrag*)realloc(d->frags, sizeof(AacFrag) * d->capfrags); }
                memmove(d->frags + ins + 1, d->frags + ins, sizeof(AacFrag) * (d->nfrags - ins)); d->nfrags++; fi = ins;
            }
            d->frags[fi].moof = at; d->frags[fi].t0 = d->samp[0].t; d->frags[fi].t1 = d->frag_end_t; d->cur = fi;
            return true;
        }
        d->pos += size;
    }
    return false;
}
static void aac_close(AacDemux* d) {
    if (d->h) NeAACDecClose(d->h);
    free(d->samp); free(d->frags); free(d->pcm);
    memset(d, 0, sizeof *d);
}
// decode the next AAC frame: >0 frames (per channel) in d->pcm, 0 = end of data, -1 = error
static int aac_decode(AacDemux* d) {
    if (d->have_prime) {                          // seek priming: restores the overlap state, FAAD2 drops its output
        d->have_prime = false; NeAACDecFrameInfo fi; memset(&fi, 0, sizeof fi);
        if (aac_need(d, d->prime.off + d->prime.size)) NeAACDecDecode(d->h, &fi, (unsigned char*)d->src.base(d->src.ctx) + d->prime.off, d->prime.size);
    }
    for (int tries = 0; tries < 64; tries++) {
        if (d->isamp >= d->nsamp && !aac_next_frag(d)) return d->bad ? -1 : 0;
        AacSample s = d->samp[d->isamp++];
        if (!aac_need(d, s.off + s.size)) return 0;
        NeAACDecFrameInfo fi; memset(&fi, 0, sizeof fi);
        void* out = NeAACDecDecode(d->h, &fi, (unsigned char*)d->src.base(d->src.ctx) + s.off, s.size);
        if (fi.error || !out) continue;           // damaged frame: skip it
        if (!fi.samples || !fi.channels) continue; // decoder delay (first frame after open/seek)
        int ch = fi.channels, n = (int)(fi.samples / ch);
        if (!d->rate) { d->rate = (int)fi.samplerate; d->ch = ch; }
        if (n * ch > d->pcm_cap) { d->pcm_cap = n * ch; d->pcm = (float*)realloc(d->pcm, sizeof(float) * d->pcm_cap); }
        const float* f = (const float*)out;
        if (ch == d->ch) memcpy(d->pcm, f, sizeof(float) * n * ch);
        else for (int i = 0; i < n; i++) for (int c = 0; c < d->ch; c++) d->pcm[i * d->ch + c] = f[i * ch + (c < ch ? c : ch - 1)];
        return n;
    }
    return -1;
}
// open: read moov + first fragment, init FAAD2 and decode the first frame (format is then known)
static bool aac_open(AacDemux* d, AacSrc src) {
    memset(d, 0, sizeof *d); d->src = src; d->cur = -1;
    if (!aac_next_frag(d) || !d->have_moov || d->encrypted || d->asc_len < 2) return false;
    d->h = NeAACDecOpen(); if (!d->h) return false;
    NeAACDecConfigurationPtr cfg = NeAACDecGetCurrentConfiguration(d->h);
    cfg->outputFormat = FAAD_FMT_FLOAT; cfg->downMatrix = 1; cfg->defObjectType = LC; cfg->dontUpSampleImplicitSBR = 0;
    NeAACDecSetConfiguration(d->h, cfg);
    unsigned long sr = 0; unsigned char ch = 0;
    if (NeAACDecInit2(d->h, d->asc, (unsigned long)d->asc_len, &sr, &ch) < 0) return false;
    if (!d->timescale) d->timescale = (uint32_t)sr;
    d->t_first = d->nsamp > 1 ? d->samp[1].t : 1024;
    return true;
}
// stream time (timescale units) <-> output frames
static inline int64_t aac_t_to_frames(AacDemux* d, int64_t t) { return d->timescale && d->rate ? t * d->rate / d->timescale : t; }
static inline int64_t aac_frames_to_t(AacDemux* d, int64_t f) { return d->timescale && d->rate ? f * d->timescale / d->rate : f; }
// position so that playback starts at output frame `target` (0 = first audible frame);
// returns how many output frames of the next decoded frame must be skipped, or -1 on failure.
static int64_t aac_seek(AacDemux* d, int64_t target) {
    if (target < 0) target = 0;
    if (!d->nfrags || !d->h) return -1;
    int64_t tt = aac_frames_to_t(d, target) + d->t_first;   // stream time
    // extend the fragment index while tt lies beyond what has been parsed so far
    if (tt >= d->frags[d->nfrags - 1].t1) {
        int last = d->nfrags - 1;
        if (d->cur != last) { d->pos = d->frags[last].moof; if (!aac_next_frag(d)) return -1; }
        while (d->frags[d->nfrags - 1].t1 <= tt) { if (!aac_next_frag(d)) break; }
    }
    int lo = 0, hi = d->nfrags - 1, fi = 0;
    while (lo <= hi) { int mid = (lo + hi) / 2; if (d->frags[mid].t0 <= tt) { fi = mid; lo = mid + 1; } else hi = mid - 1; }
    if (d->cur != fi) { d->pos = d->frags[fi].moof; if (!aac_next_frag(d) || d->cur != fi) return -1; }
    int k = 0; for (int i = 0; i < d->nsamp; i++) { if (d->samp[i].t <= tt) k = i; else break; }
    d->have_prime = false;
    if (k > 0) { d->prime = d->samp[k - 1]; d->have_prime = true; }
    else if (fi > 0) {                             // prime with the last frame of the previous fragment
        d->pos = d->frags[fi - 1].moof;
        if (aac_next_frag(d) && d->nsamp) { d->prime = d->samp[d->nsamp - 1]; d->have_prime = true; }
        d->pos = d->frags[fi].moof; if (!aac_next_frag(d) || d->cur != fi) return -1;
    }
    d->isamp = k;
    NeAACDecPostSeekReset(d->h, d->have_prime ? 0 : 1);   // frame counter 0: the priming frame's output is dropped
    int64_t skip = aac_t_to_frames(d, tt - d->samp[k].t);
    return skip < 0 ? 0 : skip;
}
