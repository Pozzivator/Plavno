// Plavno — Liquid Glass renderer.
// Direct3D 11 pixel shaders interleaved with Direct2D: each glass element samples what is already drawn
// beneath it (copy -> quarter-res blur -> refraction/dispersion/rim-light shader), so glass works over any
// content, including other glass (lenses over glass bars). Shaders are compiled at runtime by the system
// d3dcompiler_47.dll and cached on disk; without it the UI falls back to flat translucent panels.
#pragma once
#ifdef __linux__
#include "lg_linux.h"
#else

typedef HRESULT (WINAPI* PFN_D3DCOMPILE_)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob**, ID3DBlob**);

static const char g_hlsl[] = R"HLSL(
cbuffer C : register(b0) {
    float4 uRect; float4 uVP;
    float4 uS0; float4 uS1; float4 uS2; float4 uS3;
    float4 uR; float4 uP; float4 uTint; float4 uG; float4 uL; float4 uGlow; float4 uSh; float4 uQ; float4 uX;
    float4 uC0; float4 uC1; float4 uC2; float4 uC3;
    float4 uSafe; float4 uBs;
};
Texture2D tA : register(t0);
Texture2D tB : register(t1);
SamplerState sL : register(s0);
struct VO { float4 pos : SV_Position; };
VO vs_main(uint id : SV_VertexID) {
    float2 t = float2((float)(id & 1u), (float)(id >> 1u));
    float2 p = lerp(uRect.xy, uRect.zw, t);
    VO o;
    o.pos = float4(p.x * uVP.z * 2.0 - 1.0, 1.0 - p.y * uVP.w * 2.0, 0.0, 1.0);
    return o;
}
float sdRR(float2 p, float4 s, float r) {
    float2 q = abs(p - s.xy) - s.zw + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}
float smin(float a, float b, float k) {
    float h = saturate(0.5 + 0.5 * (b - a) / k);
    return lerp(b, a, h) - k * h * (1.0 - h);
}
float sdf(float2 p) {
    float d = sdRR(p, uS0, uR.x);
    if (uP.x > 1.5) d = smin(d, sdRR(p, uS1, uR.y), uP.y);
    if (uP.x > 2.5) d = smin(d, sdRR(p, uS2, uR.z), uP.y);
    if (uP.x > 3.5) d = smin(d, sdRR(p, uS3, uR.w), uP.y);
    return d;
}
float4 ps_down(VO i) : SV_Target {
    float2 c = i.pos.xy * 4.0 * uX.zw;
    float2 o = uX.zw;
    return 0.25 * (tA.Sample(sL, clamp(c + float2(-o.x, -o.y), uSafe.xy, uSafe.zw)) + tA.Sample(sL, clamp(c + float2(o.x, -o.y), uSafe.xy, uSafe.zw))
                 + tA.Sample(sL, clamp(c + float2(-o.x, o.y), uSafe.xy, uSafe.zw)) + tA.Sample(sL, clamp(c + float2(o.x, o.y), uSafe.xy, uSafe.zw)));
}
float4 ps_blur(VO i) : SV_Target {
    float2 uv = i.pos.xy * uQ.zw;
    float2 d = uX.xy;
    float4 c = tA.Sample(sL, clamp(uv, uBs.xy, uBs.zw)) * 0.227027;
    c += (tA.Sample(sL, clamp(uv + d * 1.384615, uBs.xy, uBs.zw)) + tA.Sample(sL, clamp(uv - d * 1.384615, uBs.xy, uBs.zw))) * 0.316216;
    c += (tA.Sample(sL, clamp(uv + d * 3.230769, uBs.xy, uBs.zw)) + tA.Sample(sL, clamp(uv - d * 3.230769, uBs.xy, uBs.zw))) * 0.070270;
    return c;
}
float4 ps_glass(VO i) : SV_Target {
    float2 p = i.pos.xy;
    float d = sdf(p);
    float cov = saturate(0.5 - d / max(fwidth(d), 0.8));
    float sha = 0.0;
    if (uSh.x > 0.0) {
        float ds = max(sdf(p - float2(0.0, uSh.z)), 0.0) / max(uSh.y, 1.0);
        sha = uSh.x * exp(-2.2 * ds * ds) * (1.0 - cov);
    }
    if (cov <= 0.0) return float4(0.0, 0.0, 0.0, sha * uP.z);
    float2 e = float2(0.7, 0.0);
    float2 g = float2(sdf(p + e.xy) - sdf(p - e.xy), sdf(p + e.yx) - sdf(p - e.yx));
    float2 n = g / max(length(g), 0.0001);
    float depth = -d;
    float x = saturate(1.0 - depth / max(uG.y, 1.0));
    float prof = x * x * (0.35 + 0.65 * x);
    float2 c0 = uS0.xy;
    float2 sp = c0 + (p - c0) / uL.w - n * prof * uG.x;
    float2 dc = n * (prof * uG.w + 0.25 * uG.w * x);
    float2 uv = sp * uVP.zw, du = dc * uVP.zw;
    float3 col;
    col.r = tA.Sample(sL, clamp(uv - du, uSafe.xy, uSafe.zw)).r;
    col.g = tA.Sample(sL, clamp(uv, uSafe.xy, uSafe.zw)).g;
    col.b = tA.Sample(sL, clamp(uv + du, uSafe.xy, uSafe.zw)).b;
    if (uG.z > 0.0) {
        float2 uq = sp * uQ.xy, dq = dc * uQ.xy;
        float3 bl;
        bl.r = tB.Sample(sL, clamp(uq - dq, uBs.xy, uBs.zw)).r;
        bl.g = tB.Sample(sL, clamp(uq, uBs.xy, uBs.zw)).g;
        bl.b = tB.Sample(sL, clamp(uq + dq, uBs.xy, uBs.zw)).b;
        col = lerp(col, bl, uG.z);
    }
    float lum = dot(col, float3(0.2126, 0.7152, 0.0722));
    col = max(lerp(float3(lum, lum, lum), col, uSh.w), 0.0);
    float k = saturate(uTint.a * (1.0 + 0.9 * smoothstep(0.35, 0.9, lum)));
    col = lerp(col, uTint.rgb, k);
    float facing = dot(n, uL.xy);
    float rim = saturate(1.0 - depth / 1.6);
    float band = saturate(1.0 - depth / max(uG.y * 0.75, 1.0));
    float s1 = saturate(facing); s1 *= s1;
    float s2 = saturate(-facing); s2 *= s2;
    float hl = rim * (0.08 + 0.42 * s1 + 0.18 * s2) + band * band * (0.10 * s1 + 0.035 * s2);
    col += uL.z * hl;
    col *= 1.0 - 0.10 * band * band * band * saturate(-facing) * uL.z;
    float2 gq = (p - uGlow.xy) / max(uGlow.z, 1.0);
    col += uGlow.w * exp(-2.0 * dot(gq, gq)) * float3(0.30, 0.29, 0.33);
    float a = cov * uP.z;
    if (uX.x > 0.0) a *= smoothstep(0.0, 1.0, saturate((uS0.y + uS0.w - p.y) / uX.x));
    if (uX.y > 0.0) a *= smoothstep(0.0, 1.0, saturate((p.y - (uS0.y - uS0.w)) / uX.y));
    return float4(col * a, a) + float4(0.0, 0.0, 0.0, sha * uP.z);
}
float4 ps_shape(VO i) : SV_Target {
    float2 p = i.pos.xy;
    float4 c;
    if (uP.y < 0.5) {
        float d = sdRR(p, uS0, uR.x);
        float f = uG.x;
        float m;
        if (f > 0.5) { float q = max(d + 0.35 * f, 0.0) / f; m = exp(-2.2 * q * q); }
        else m = saturate(0.5 - d);
        float t = uP.w > 0.5 ? saturate((p.x - (uS0.x - uS0.z)) / max(2.0 * uS0.z, 1.0)) : saturate((p.y - (uS0.y - uS0.w)) / max(2.0 * uS0.w, 1.0));
        c = lerp(uC0, uC1, t);
        c.a *= m;
    } else {
        float2 q = (p - uS0.xy) / max(uS0.zw, float2(1.0, 1.0));
        float r = sqrt(dot(q, q));
        c = lerp(uC0, uC1, smoothstep(0.0, 1.0, saturate(r)));
        c.a *= saturate((1.0 - r) * min(uS0.z, uS0.w) + 0.5);
    }
    c.a *= uP.z;
    return float4(c.rgb * c.a, c.a);
}
float3 blob(float3 col, float2 p, float4 s, float4 c) {
    float2 q = (p - s.xy) / max(s.zw, float2(1.0, 1.0));
    return lerp(col, c.rgb, exp(-1.7 * dot(q, q)) * c.a);
}
float4 ps_bg(VO i) : SV_Target {
    float2 p = i.pos.xy;
    float3 col = uTint.rgb;
    col = blob(col, p, uS0, uC0);
    col = blob(col, p, uS1, uC1);
    col = blob(col, p, uS2, uC2);
    col = blob(col, p, uS3, uC3);
    float2 uv = p * uVP.zw;
    col = lerp(col, uTint.rgb, uG.x * smoothstep(0.0, 1.0, uv.y));
    float2 v = uv - 0.5;
    col *= 1.0 - uG.y * dot(v, v) * 1.6;
    float4 fe = saturate(float4(0.30 - uv.y, uv.y - 0.58, 0.20 - uv.x, uv.x - 0.80) / float4(0.30, 0.42, 0.20, 0.20));
    fe = fe * fe * (3.0 - 2.0 * fe) * float4(0.8, 1.0, 0.55, 0.55);
    col = lerp(col, uL.rgb, saturate(uG.z * (1.0 - (1.0 - fe.x) * (1.0 - fe.y) * (1.0 - fe.z) * (1.0 - fe.w))));
    float nz = frac(sin(dot(p, float2(12.9898, 78.233))) * 43758.5453);
    col += (nz - 0.5) * (2.5 / 255.0);
    return float4(col * uP.z, uP.z);
}
// A coherent field of luminous sound ribbons. Drawn first, then optically bent by the hero lens.
// Music (viz.h): uG.y amplitude (bass), uG.z thickness, uG.w glow, uG.x brightness; uS1 = bass, mid, high, beat;
// uS2 / uS3 = eight octave bands (envelope of the fine ripple along x); uR.x ripple amplitude, uR.y vibration phase.
float bandv(float k) {
    return dot(uS2, saturate(1.0 - abs(k - float4(0.0, 1.0, 2.0, 3.0)))) + dot(uS3, saturate(1.0 - abs(k - float4(4.0, 5.0, 6.0, 7.0))));
}
float4 ps_wave(VO i) : SV_Target {
    float2 q = (i.pos.xy - uS0.xy) / uS0.zw;
    float edge = smoothstep(1.0, 0.66, abs(q.x)) * smoothstep(1.0, 0.76, abs(q.y));
    float t = uP.w, amp = uG.y, thk = uG.z, beat = uS1.w;
    float rip = uR.x * (0.35 + bandv(saturate(q.x * 0.5 + 0.5) * 7.0)), vib = uR.y;
    float3 sum = 0.0; float weight = 0.0;
    [unroll] for (int j = 0; j < 9; j++) {
        float z = (j - 4.0) / 4.0;
        float tr = z * z; // the thin trailing lines carry the ripple of the mids / highs
        float a = q.x * 3.1 - t * 0.38 + j * 0.105;
        float b = q.x * 5.4 + t * 0.21 - j * 0.085;
        float r1 = q.x * 23.0 + vib * (1.0 + 0.13 * j) + j * 1.7;
        float r2 = q.x * 41.0 - vib * 1.37 + j * 2.3;
        float rk = rip * tr;
        float wave = sin(a) * amp + sin(b) * 0.10 + z * 0.095 + (sin(r1) * 0.6 + sin(r2) * 0.4) * rk;
        float slope = cos(a) * 3.1 * amp + cos(b) * 0.54 + (cos(r1) * 13.8 + cos(r2) * 16.4) * rk;
        float d = abs(q.y - wave) * uS0.w / sqrt(1.0 + slope * slope * 0.25);
        float thick = (1.0 + 0.12 * (4.0 - abs(j - 4.0))) * lerp(thk, 1.0, 0.4 * tr);
        float core = exp(-d*d / (thick*thick));
        float glow = exp(-d*d / (70.0 * thk * thk)) * 0.12 * uG.w;
        float w = core * 0.78 + glow;
        float3 c = lerp(uC0.rgb, uC1.rgb, saturate(q.x * 0.58 + 0.5));
        c = lerp(c, uC2.rgb, (0.5 + 0.5*z) * 0.35);
        sum += c * w; weight += w;
    }
    float a = (1.0 - exp(-weight * uG.x)) * edge * uP.z;
    float3 c = sum / max(weight, 0.0001);
    c = lerp(c, float3(1.0, 1.0, 1.0), 0.12 * beat * saturate(weight));
    return float4(c * a, a);
}
float4 ps_copy(VO i) : SV_Target { return tA.Sample(sL, i.pos.xy * uVP.zw); }
)HLSL";

enum { PS_DOWN, PS_BLUR, PS_GLASS, PS_SHAPE, PS_BG, PS_WAVE, PS_COPY, PS_N };
static const char* g_ps_entry[PS_N] = { "ps_down", "ps_blur", "ps_glass", "ps_shape", "ps_bg", "ps_wave", "ps_copy" };

struct LGCB {
    float rect[4], vp[4], s[4][4], r[4], p[4], tint[4], gl[4], l[4], glow[4], sh[4], q[4], x[4], c[4][4], safe[4], bs[4];
};
struct LGCode { u8* p; u32 n; };
struct LGState {
    HANDLE th; LGCode code[PS_N + 1]; bool compiled; double compile_ms; bool from_cache;
    bool ok; HRESULT end_hr;
    ID3D11VertexShader* vs; ID3D11PixelShader* ps[PS_N];
    ID3D11Buffer* cb; ID3D11SamplerState* samp; ID3D11BlendState* bl_pm; ID3D11BlendState* bl_copy; ID3D11BlendState* bl_clear; ID3D11RasterizerState* rs;
    ID3D11Texture2D* bb; ID3D11RenderTargetView* bb_rtv;
    ID3D11Texture2D* cp; ID3D11ShaderResourceView* cp_srv;
    ID3D11Texture2D* saved; ID3D11ShaderResourceView* saved_srv; bool saved_valid;
    ID3D11Texture2D* qt[2]; ID3D11RenderTargetView* qrtv[2]; ID3D11ShaderResourceView* qsrv[2];
    int w, h, qw, qh;
    int n_glass, n_switch; // per-frame stats
};
static LGState lg;

// ---------------- compile (background thread, cached) ----------------
static void lg_cache_path(wchar_t* p) { swprintf(p, MAX_PATH, L"%s\\..\\shaders.bin", g_dir_cache); }
static u64 lg_src_hash() { return hmix(fnv64s(g_hlsl), 0x4C47000000000006ull); }
static bool lg_cache_load() {
    wchar_t p[MAX_PATH]; lg_cache_path(p);
    u8* d; size_t n;
    if (!file_read_all(p, &d, &n)) return false;
    bool ok = false;
    if (n > 12 + 4 * (PS_N + 1) && *(u64*)d == lg_src_hash() && *(u32*)(d + 8) == PS_N + 1) {
        size_t off = 12 + 4 * (PS_N + 1); ok = true;
        for (int i = 0; i <= PS_N; i++) {
            u32 sz = *(u32*)(d + 12 + 4 * i);
            if (!sz || off + sz > n) { ok = false; break; }
            lg.code[i].p = (u8*)xmalloc(sz); memcpy(lg.code[i].p, d + off, sz); lg.code[i].n = sz; off += sz;
        }
    }
    free(d);
    return ok;
}
static void lg_cache_save() {
    size_t tot = 12 + 4 * (PS_N + 1);
    for (int i = 0; i <= PS_N; i++) tot += lg.code[i].n;
    u8* d = (u8*)xmalloc(tot);
    *(u64*)d = lg_src_hash(); *(u32*)(d + 8) = PS_N + 1;
    size_t off = 12 + 4 * (PS_N + 1);
    for (int i = 0; i <= PS_N; i++) { *(u32*)(d + 12 + 4 * i) = lg.code[i].n; memcpy(d + off, lg.code[i].p, lg.code[i].n); off += lg.code[i].n; }
    wchar_t p[MAX_PATH]; lg_cache_path(p);
    file_write_all(p, d, tot);
    free(d);
}
static DWORD WINAPI lg_compile_thread(void*) {
    double t0 = now_sec();
    if (!getenv("PLAVNO_NOCACHE") && lg_cache_load()) { lg.compiled = true; lg.from_cache = true; lg.compile_ms = (now_sec() - t0) * 1000; return 0; }
    for (int i = 0; i <= PS_N; i++) { free(lg.code[i].p); lg.code[i].p = 0; lg.code[i].n = 0; }
    HMODULE m = LoadLibraryW(L"d3dcompiler_47.dll");
    if (!m) { LOG("glass: no d3dcompiler_47"); return 0; }
    PFN_D3DCOMPILE_ comp = (PFN_D3DCOMPILE_)GetProcAddress(m, "D3DCompile");
    if (!comp) return 0;
    bool ok = true;
    for (int i = 0; i <= PS_N && ok; i++) {
        const char* entry = i == PS_N ? "vs_main" : g_ps_entry[i];
        ID3DBlob* code = 0; ID3DBlob* err = 0;
        HRESULT hr = comp(g_hlsl, sizeof g_hlsl - 1, "plavno.hlsl", 0, 0, entry, i == PS_N ? "vs_4_0" : "ps_4_0", (1u << 15) /*O3*/, 0, &code, &err);
        if (FAILED(hr) || !code) {
            LOG("glass: compile %s failed %08lx: %s", entry, hr, err ? (const char*)err->GetBufferPointer() : "");
            ok = false;
        } else {
            lg.code[i].n = (u32)code->GetBufferSize(); lg.code[i].p = (u8*)xmalloc(lg.code[i].n);
            memcpy(lg.code[i].p, code->GetBufferPointer(), lg.code[i].n);
        }
        if (code) code->Release();
        if (err) err->Release();
    }
    lg.compile_ms = (now_sec() - t0) * 1000;
    if (ok) { lg.compiled = true; lg_cache_save(); }
    return 0;
}
static void lg_start_compile() { lg.th = CreateThread(0, 0, lg_compile_thread, 0, 0, 0); }

// ---------------- device resources ----------------
static void lg_release_target() {
    SAFE_RELEASE(lg.saved_srv); SAFE_RELEASE(lg.saved); lg.saved_valid = false;
    SAFE_RELEASE(lg.bb_rtv); SAFE_RELEASE(lg.bb); SAFE_RELEASE(lg.cp_srv); SAFE_RELEASE(lg.cp);
    for (int i = 0; i < 2; i++) { SAFE_RELEASE(lg.qrtv[i]); SAFE_RELEASE(lg.qsrv[i]); SAFE_RELEASE(lg.qt[i]); }
    lg.w = lg.h = 0;
}
static void lg_release_device() {
    lg_release_target();
    SAFE_RELEASE(lg.vs); for (int i = 0; i < PS_N; i++) SAFE_RELEASE(lg.ps[i]);
    SAFE_RELEASE(lg.cb); SAFE_RELEASE(lg.samp); SAFE_RELEASE(lg.bl_pm); SAFE_RELEASE(lg.bl_copy); SAFE_RELEASE(lg.bl_clear); SAFE_RELEASE(lg.rs);
    lg.ok = false; g_lg3d = false;
}
static bool lg_init_device() {
    lg.ok = false;
    if (getenv("PLAVNO_NOGLASS")) return false;
    if (lg.th) { WaitForSingleObject(lg.th, 8000); CloseHandle(lg.th); lg.th = 0; }
    if (!lg.compiled) return false;
    if (g.d3d->GetFeatureLevel() < D3D_FEATURE_LEVEL_10_0) { LOG("glass: feature level too low"); return false; }
    ID3D11Device* d = g.d3d;
    bool ok = SUCCEEDED(d->CreateVertexShader(lg.code[PS_N].p, lg.code[PS_N].n, 0, &lg.vs));
    for (int i = 0; i < PS_N && ok; i++) ok = SUCCEEDED(d->CreatePixelShader(lg.code[i].p, lg.code[i].n, 0, &lg.ps[i]));
    D3D11_BUFFER_DESC bd; memset(&bd, 0, sizeof bd);
    bd.ByteWidth = (sizeof(LGCB) + 15) & ~15; bd.Usage = D3D11_USAGE_DYNAMIC; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER; bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    ok = ok && SUCCEEDED(d->CreateBuffer(&bd, 0, &lg.cb));
    D3D11_SAMPLER_DESC sd; memset(&sd, 0, sizeof sd);
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxAnisotropy = 1; sd.ComparisonFunc = D3D11_COMPARISON_NEVER; sd.MaxLOD = D3D11_FLOAT32_MAX;
    ok = ok && SUCCEEDED(d->CreateSamplerState(&sd, &lg.samp));
    D3D11_BLEND_DESC bl; memset(&bl, 0, sizeof bl);
    bl.RenderTarget[0].BlendEnable = TRUE;
    bl.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE; bl.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA; bl.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bl.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE; bl.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA; bl.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bl.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    ok = ok && SUCCEEDED(d->CreateBlendState(&bl, &lg.bl_pm));
    // see-through mode: a panel only adds a little opacity instead of turning its whole area solid
    bl.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_BLEND_FACTOR; bl.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
    ok = ok && SUCCEEDED(d->CreateBlendState(&bl, &lg.bl_clear));
    bl.RenderTarget[0].BlendEnable = FALSE;
    ok = ok && SUCCEEDED(d->CreateBlendState(&bl, &lg.bl_copy));
    D3D11_RASTERIZER_DESC rd; memset(&rd, 0, sizeof rd);
    rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE; rd.ScissorEnable = TRUE; rd.DepthClipEnable = TRUE;
    ok = ok && SUCCEEDED(d->CreateRasterizerState(&rd, &lg.rs));
    if (!ok) { LOG("glass: device objects failed"); lg_release_device(); return false; }
    lg.ok = true;
    LOG("glass: ready (%s, %.0f ms)", lg.from_cache ? "cache" : "compiled", lg.compile_ms);
    return true;
}
static bool lg_tex(int w, int h, bool rt, ID3D11Texture2D** t, ID3D11ShaderResourceView** srv, ID3D11RenderTargetView** rtv) {
    D3D11_TEXTURE2D_DESC td; memset(&td, 0, sizeof td);
    td.Width = w; td.Height = h; td.MipLevels = 1; td.ArraySize = 1; td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE | (rt ? D3D11_BIND_RENDER_TARGET : 0);
    if (FAILED(g.d3d->CreateTexture2D(&td, 0, t))) return false;
    if (FAILED(g.d3d->CreateShaderResourceView(*t, 0, srv))) return false;
    if (rt && FAILED(g.d3d->CreateRenderTargetView(*t, 0, rtv))) return false;
    return true;
}
static bool lg_init_target() {
    if (!lg.ok) return false;
    lg_release_target();
    bool ok = SUCCEEDED(g.sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&lg.bb)) && SUCCEEDED(g.d3d->CreateRenderTargetView(lg.bb, 0, &lg.bb_rtv));
    lg.w = g.pw; lg.h = g.ph; lg.qw = (lg.w + 3) / 4; lg.qh = (lg.h + 3) / 4;
    ok = ok && lg_tex(lg.w, lg.h, false, &lg.cp, &lg.cp_srv, 0);
    for (int i = 0; i < 2 && ok; i++) ok = lg_tex(lg.qw, lg.qh, true, &lg.qt[i], &lg.qsrv[i], &lg.qrtv[i]);
    if (!ok) { LOG("glass: target resources failed"); lg_release_device(); return false; }
    return true;
}

// ---------------- D2D <-> D3D switching ----------------
static void d2d_clips_pop() {
    for (int i = g.ncl - 1; i >= 0; i--) { if (g.cl[i].kind == 0) g.dc->PopAxisAlignedClip(); else g.dc->PopLayer(); }
}
static void d2d_clips_push() {
    for (int i = 0; i < g.ncl; i++) {
        g.dc->SetTransform(g.cl[i].xf);
        if (g.cl[i].kind == 0) g.dc->PushAxisAlignedClip(g.cl[i].r, D2D1_ANTIALIAS_MODE_ALIASED);
        else {
            D2D1_LAYER_PARAMETERS1 lp = D2D1::LayerParameters1(g.cl[i].r, g.cl[i].geo, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), 1.f, 0, D2D1_LAYER_OPTIONS1_NONE);
            g.dc->PushLayer(&lp, 0);
        }
    }
    g.dc->SetTransform(g.xf);
}
static void lg_begin3d() {
    if (g_lg3d) return;
    d2d_clips_pop();
    HRESULT hr = g.dc->EndDraw();
    if (FAILED(hr) && SUCCEEDED(lg.end_hr)) lg.end_hr = hr;
    g_lg3d = true; lg.n_switch++;
    ID3D11DeviceContext* c = g.d3dc;
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    c->IASetInputLayout(0);
    c->VSSetShader(lg.vs, 0, 0);
    c->GSSetShader(0, 0, 0);
    c->VSSetConstantBuffers(0, 1, &lg.cb);
    c->PSSetConstantBuffers(0, 1, &lg.cb);
    c->PSSetSamplers(0, 1, &lg.samp);
    c->RSSetState(lg.rs);
    c->OMSetDepthStencilState(0, 0);
}
static void lg_end3d() {
    if (!g_lg3d) return;
    ID3D11ShaderResourceView* nul[2] = { 0, 0 };
    g.d3dc->PSSetShaderResources(0, 2, nul);
    g.d3dc->OMSetRenderTargets(0, 0, 0);
    g_lg3d = false;
    g.dc->BeginDraw();
    d2d_clips_push();
}
// px rect of the current clip stack (rounded clips use their bounds)
static void lg_clip_px(float* x0, float* y0, float* x1, float* y1) {
    *x0 = 0; *y0 = 0; *x1 = (float)lg.w; *y1 = (float)lg.h;
    for (int i = 0; i < g.ncl; i++) {
        const D2D1_MATRIX_3X2_F& m = g.cl[i].xf; const D2D1_RECT_F& r = g.cl[i].r;
        float a = (r.left * m._11 + m._31) * g.scale, b = (r.top * m._22 + m._32) * g.scale;
        float c = (r.right * m._11 + m._31) * g.scale, d = (r.bottom * m._22 + m._32) * g.scale;
        *x0 = Max(*x0, a); *y0 = Max(*y0, b); *x1 = Min(*x1, c); *y1 = Min(*y1, d);
    }
}
static inline float lgx(float x) { return (x * g.xf._11 + g.xf._31) * g.scale; }
static inline float lgy(float y) { return (y * g.xf._22 + g.xf._32) * g.scale; }
static inline float lgs() { return g.xf._11 * g.scale; }
static void lg_cb(const LGCB& cb) {
    D3D11_MAPPED_SUBRESOURCE ms;
    if (SUCCEEDED(g.d3dc->Map(lg.cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &ms))) { memcpy(ms.pData, &cb, sizeof cb); g.d3dc->Unmap(lg.cb, 0); }
}
static void lg_viewport(int w, int h) { D3D11_VIEWPORT v = { 0, 0, (float)w, (float)h, 0, 1 }; g.d3dc->RSSetViewports(1, &v); }
static bool lg_scissor(float x0, float y0, float x1, float y1) {
    D3D11_RECT r = { (LONG)floorf(x0), (LONG)floorf(y0), (LONG)ceilf(x1), (LONG)ceilf(y1) };
    if (r.right <= r.left || r.bottom <= r.top) return false;
    g.d3dc->RSSetScissorRects(1, &r); return true;
}
static void lg_rt(ID3D11RenderTargetView* rtv, ID3D11ShaderResourceView* a, ID3D11ShaderResourceView* b) {
    ID3D11ShaderResourceView* nul[2] = { 0, 0 };
    g.d3dc->PSSetShaderResources(0, 2, nul);
    g.d3dc->OMSetRenderTargets(1, &rtv, 0);
    ID3D11ShaderResourceView* s[2] = { a, b };
    g.d3dc->PSSetShaderResources(0, 2, s);
}
static void lg_col(float* o, u32 c) { o[0] = ((c >> 16) & 255) / 255.f; o[1] = ((c >> 8) & 255) / 255.f; o[2] = (c & 255) / 255.f; o[3] = (c >> 24) / 255.f; }
static void lg_draw_target(LGCB& cb, int ps, float x0, float y0, float x1, float y1, bool blend = true) {
    float cx0, cy0, cx1, cy1; lg_clip_px(&cx0, &cy0, &cx1, &cy1);
    if (!lg_scissor(Max(x0, cx0), Max(y0, cy0), Min(x1, cx1), Min(y1, cy1))) return;
    cb.rect[0] = x0; cb.rect[1] = y0; cb.rect[2] = x1; cb.rect[3] = y1;
    cb.vp[0] = (float)lg.w; cb.vp[1] = (float)lg.h; cb.vp[2] = 1.f / lg.w; cb.vp[3] = 1.f / lg.h;
    lg_cb(cb);
    lg_viewport(lg.w, lg.h);
    lg_rt(lg.bb_rtv, ps == PS_COPY ? lg.saved_srv : lg.cp_srv, ps == PS_COPY ? 0 : lg.qsrv[0]);
    float bf[4] = { .2f, .2f, .2f, .2f };
    g.d3dc->OMSetBlendState(!blend ? lg.bl_copy : ps == PS_GLASS && g_desktop_mode ? lg.bl_clear : lg.bl_pm, bf, 0xFFFFFFFFu);
    g.d3dc->PSSetShader(lg.ps[ps], 0, 0);
    g.d3dc->Draw(4, 0);
}
// Freeze the page behind a modal: do not animate / re-render an entire music library under a sheet.
// Separate from the glass scratch texture, which is overwritten for every lens.
static bool lg_save_backdrop() {
    if (!lg.ok || !lg.w || g_dry) return false;
    if (!lg.saved && !lg_tex(lg.w, lg.h, false, &lg.saved, &lg.saved_srv, 0)) {
        SAFE_RELEASE(lg.saved_srv); SAFE_RELEASE(lg.saved); return false;
    }
    lg_begin3d();
    ID3D11ShaderResourceView* nul[2] = { 0, 0 };
    g.d3dc->PSSetShaderResources(0, 2, nul); g.d3dc->OMSetRenderTargets(0, 0, 0);
    g.d3dc->CopyResource(lg.saved, lg.bb); lg.saved_valid = true;
    return true;
}
static void lg_draw_backdrop() {
    if (g_dry || !lg.saved_valid) return;
    LGCB cb; memset(&cb, 0, sizeof cb);
    lg_begin3d();
    lg_draw_target(cb, PS_COPY, 0, 0, (float)lg.w, (float)lg.h, false);
}

// ---------------- glass ----------------
struct GlassShape { Rect r; float rad; };
struct GlassStyle {
    float frost, blur, refract, bevel, zoom, chroma;
    u32 tint; float sat, rim;
    float shadow, shadow_blur, shadow_dy;
    float glow, gx, gy, grad; // pointer light inside the glass (DIP)
    float smooth;             // liquid merge radius for several shapes (DIP)
    float fade_b, fade_t;     // soft vertical fade-out at the bottom / top edge (DIP): scroll-edge blur
};
enum { GS_BAR, GS_LENS, GS_PANEL, GS_BUTTON, GS_ORB, GS_CHIP, GS_TINT, GS_EDGE, GS_CLEAR };
static bool g_glass_quiet; // user-selectable, predictable translucent surfaces; no refraction / blur passes
static GlassStyle glass_style(int kind) {
    GlassStyle s; memset(&s, 0, sizeof s);
    s.zoom = 1; s.sat = 1.10f; s.rim = 0.85f; s.smooth = 18;
    switch (kind) {
    case GS_BAR:    s.frost = 0.72f; s.blur = 10; s.refract = 7; s.bevel = 12; s.chroma = 0.65f; s.tint = 0x661F1E27u; s.shadow = 0.23f; s.shadow_blur = 20; s.shadow_dy = 6; break;
    case GS_LENS:   s.frost = 0.0f; s.refract = 8; s.bevel = 12; s.zoom = 1.08f; s.chroma = 0.85f; s.tint = 0x12FFFFFFu; s.rim = 1.05f; s.shadow = 0.12f; s.shadow_blur = 8; s.shadow_dy = 2; break;
    case GS_PANEL:  s.frost = 0.85f; s.blur = 12; s.refract = 4; s.bevel = 12; s.chroma = 0.4f; s.tint = 0xA31E1D25u; s.rim = 0.7f; s.shadow = 0.30f; s.shadow_blur = 24; s.shadow_dy = 10; break;
    case GS_BUTTON: s.frost = 0; s.refract = 3; s.bevel = 6; s.chroma = 0.4f; s.tint = 0x182E2D36u; s.rim = 0.7f; s.shadow = 0.12f; s.shadow_blur = 10; s.shadow_dy = 3; break;
    case GS_ORB:    s.frost = 0.10f; s.blur = 6; s.refract = 34; s.bevel = 60; s.zoom = 1.22f; s.chroma = 4.5f; s.tint = SK(lav, 0x14); s.sat = 1.5f; s.rim = 1.25f; s.shadow = 0.28f; s.shadow_blur = 40; s.shadow_dy = 18; s.smooth = 46; break;
    case GS_CHIP:   s.frost = 0.25f; s.blur = 6; s.refract = 4; s.bevel = 8; s.chroma = 0.4f; s.tint = 0x48201F28u; s.rim = 0.6f; break;
    case GS_TINT:   s.frost = 0.2f; s.blur = 6; s.refract = 4; s.bevel = 9; s.chroma = 0.5f; s.tint = SK(lav, 0xE6); s.rim = 0.9f; s.shadow = 0.20f; s.shadow_blur = 14; s.shadow_dy = 4; break;
    case GS_EDGE:   s.frost = 1.0f; s.blur = 10; s.refract = 0; s.bevel = 1; s.chroma = 0; s.tint = 0x40232329u; s.rim = 0; s.smooth = 1; break;
    case GS_CLEAR:  s.frost = 0; s.refract = 4; s.bevel = 8; s.zoom = 1.04f; s.chroma = 0.65f; s.tint = 0x18FFFFFFu; s.rim = 0.9f; s.shadow = 0.13f; s.shadow_blur = 10; s.shadow_dy = 3; break;
    }
    return s;
}
static float g_light_x = -0.38f, g_light_y = -0.92f; // default light: from the top, a little to the left
static bool g_pointer_glass; // the pointer is over a reactive glass element (moves the light: needs frames)
static void glass_fallback(const GlassShape* sh, int n, const GlassStyle& st) {
    for (int i = 0; i < n; i++) {
        Rect r = sh[i].r; float rad = sh[i].rad;
        // Deliberately avoid transparent D2D gradients/effects in the compatibility path.
        if (st.shadow > 0) shadow(r, rad, Min(18.f, st.shadow_blur), st.shadow * 0.7f, st.shadow_dy);
        u32 t = st.tint; float ta = (t >> 24) / 255.f;
        float alpha = Clamp(ta * 1.1f + st.frost * 0.58f + 0.08f, 0.12f, 0.97f);
        if (st.fade_b > 0 || st.fade_t > 0) {
            for (float y = r.y; y < r.b(); y += 3.f) {
                float h = Min(3.f, r.b()-y), cy = y+h*0.5f, a = alpha;
                if (st.fade_b > 0) a *= smooth01((r.b()-cy)/st.fade_b);
                if (st.fade_t > 0) a *= smooth01((cy-r.y)/st.fade_t);
                fill_rect({ r.x, y, r.w, h }, with_a(t | 0xFF000000u, a));
            }
        } else fill_rrect(r, rad, with_a(t | 0xFF000000u, alpha));
        if (st.rim > 0) stroke_rrect(r, rad, with_a(0xFFFFFFFFu, 0.16f * st.rim), 1.f);
    }
}
static void glass_shapes(const GlassShape* sh, int n, const GlassStyle& st0, float alpha = 1.f) {
    if (g_dry || n <= 0) return;
    float a = g.alpha * alpha;
    if (a <= 0.004f) return;
    n = Min(n, 4);
    GlassStyle st = st0; st.tint = ny_glass_tint(st0.tint);
    if (!lg.ok || !lg.w || g_glass_quiet) { push_alpha(alpha); glass_fallback(sh, n, st); pop_alpha(); return; }
    LGCB cb; memset(&cb, 0, sizeof cb);
    float s = lgs();
    float bx0 = 1e9f, by0 = 1e9f, bx1 = -1e9f, by1 = -1e9f;
    for (int i = 0; i < n; i++) {
        float x0 = lgx(sh[i].r.x), y0 = lgy(sh[i].r.y), x1 = lgx(sh[i].r.r()), y1 = lgy(sh[i].r.b());
        cb.s[i][0] = (x0 + x1) * 0.5f; cb.s[i][1] = (y0 + y1) * 0.5f; cb.s[i][2] = Max(0.5f, (x1 - x0) * 0.5f); cb.s[i][3] = Max(0.5f, (y1 - y0) * 0.5f);
        cb.r[i] = Clamp(sh[i].rad * s, 0.f, Min(cb.s[i][2], cb.s[i][3]));
        bx0 = Min(bx0, x0); by0 = Min(by0, y0); bx1 = Max(bx1, x1); by1 = Max(by1, y1);
    }
    float k = Max(1.f, st.smooth * s);
    float grow = n > 1 ? k * 0.25f * (n-1) : 0;
    bx0 -= grow; by0 -= grow; bx1 += grow; by1 += grow;
    float disp = st.chroma * s, blur = st.blur * s;
    float shb = st.shadow > 0 ? Max(1.f, st.shadow_blur * s) : 0, shdy = st.shadow_dy * s;
    // quad: shape + shadow; copy: what the shader may sample
    float qx0 = bx0 - shb * 1.3f - 1, qy0 = by0 - shb * 1.3f + Min(0.f, shdy) - 1, qx1 = bx1 + shb * 1.3f + 1, qy1 = by1 + shb * 1.3f + Max(0.f, shdy) + 1;
    float cx0, cy0, cx1, cy1; lg_clip_px(&cx0, &cy0, &cx1, &cy1);
    if (qx1 <= cx0 || qy1 <= cy0 || qx0 >= cx1 || qy0 >= cy1) return;
    bool frosted = st.frost > 0.01f && blur > 0.5f;
    float zoom_pad = Max(0.f, 1.f / Max(0.2f, st.zoom) - 1.f) * Max(bx1 - bx0, by1 - by0);
    float m = fabsf(st.refract * s) + disp + zoom_pad + 4 + (frosted ? blur * 3.2f + 12 : 0);
    int px0 = Clamp((int)floorf(bx0 - m), 0, lg.w), py0 = Clamp((int)floorf(by0 - m), 0, lg.h);
    int px1 = Clamp((int)ceilf(bx1 + m), 0, lg.w), py1 = Clamp((int)ceilf(by1 + m), 0, lg.h);
    if (frosted) { px0 &= ~3; py0 &= ~3; px1 = Min(lg.w, (px1 + 3) & ~3); py1 = Min(lg.h, (py1 + 3) & ~3); }
    if (px1 <= px0 || py1 <= py0) return;
    lg_begin3d();
    lg.n_glass++;
    // A snapshot must not still be bound as an SRV, and the source must not be an active RTV.
    // Without this explicit barrier some Windows drivers return stale / partially updated regions.
    ID3D11ShaderResourceView* nul[2] = { 0, 0 };
    g.d3dc->PSSetShaderResources(0, 2, nul);
    g.d3dc->OMSetRenderTargets(0, 0, 0);
    D3D11_BOX box = { (UINT)px0, (UINT)py0, 0, (UINT)px1, (UINT)py1, 1 };
    g.d3dc->CopySubresourceRegion(lg.cp, 0, px0, py0, 0, lg.bb, 0, &box);
    cb.safe[0] = (px0 + 0.5f) / lg.w; cb.safe[1] = (py0 + 0.5f) / lg.h;
    cb.safe[2] = (px1 - 0.5f) / lg.w; cb.safe[3] = (py1 - 0.5f) / lg.h;
    cb.q[0] = 0.25f / lg.qw; cb.q[1] = 0.25f / lg.qh; cb.q[2] = 1.f / lg.qw; cb.q[3] = 1.f / lg.qh;
    cb.x[2] = 1.f / lg.w; cb.x[3] = 1.f / lg.h;
    if (frosted) {
        int q0x = px0 / 4, q0y = py0 / 4, q1x = Min(lg.qw, (px1 + 3) / 4), q1y = Min(lg.qh, (py1 + 3) / 4);
        cb.bs[0] = (q0x + 0.5f) / lg.qw; cb.bs[1] = (q0y + 0.5f) / lg.qh;
        cb.bs[2] = (q1x - 0.5f) / lg.qw; cb.bs[3] = (q1y - 0.5f) / lg.qh;
        LGCB pc = cb;
        pc.rect[0] = (float)q0x; pc.rect[1] = (float)q0y; pc.rect[2] = (float)q1x; pc.rect[3] = (float)q1y;
        pc.vp[0] = (float)lg.qw; pc.vp[1] = (float)lg.qh; pc.vp[2] = 1.f / lg.qw; pc.vp[3] = 1.f / lg.qh;
        float bf[4] = { 0, 0, 0, 0 };
        g.d3dc->OMSetBlendState(lg.bl_copy, bf, 0xFFFFFFFFu);
        lg_viewport(lg.qw, lg.qh);
        lg_scissor((float)q0x, (float)q0y, (float)q1x, (float)q1y);
        lg_cb(pc); lg_rt(lg.qrtv[0], lg.cp_srv, 0); g.d3dc->PSSetShader(lg.ps[PS_DOWN], 0, 0); g.d3dc->Draw(4, 0);
        float sc = blur / 7.2f; int iters = sc > 1.7f ? 2 : 1; if (iters == 2) sc *= 0.7071f; sc = Clamp(sc, 0.3f, 2.2f);
        for (int it = 0; it < iters; it++) {
            pc.x[0] = sc / lg.qw; pc.x[1] = 0; lg_cb(pc); lg_rt(lg.qrtv[1], lg.qsrv[0], 0); g.d3dc->PSSetShader(lg.ps[PS_BLUR], 0, 0); g.d3dc->Draw(4, 0);
            pc.x[0] = 0; pc.x[1] = sc / lg.qh; lg_cb(pc); lg_rt(lg.qrtv[0], lg.qsrv[1], 0); g.d3dc->Draw(4, 0);
        }
    }
    cb.x[0] = st.fade_b * s; cb.x[1] = st.fade_t * s;
    cb.p[0] = (float)n; cb.p[1] = k; cb.p[2] = a; cb.p[3] = (float)fmod(ui.t, 1000.0);
    lg_col(cb.tint, st.tint);
    cb.gl[0] = st.refract * s; cb.gl[1] = Max(1.f, st.bevel * s); cb.gl[2] = frosted ? Clamp(st.frost, 0.f, 1.f) : 0.f; cb.gl[3] = disp;
    // light: default direction, pulled toward the pointer when it is close
    float lx = g_light_x, ly = g_light_y;
    if (ui.mouse_in && st.glow > 0.001f) {
        float mx = ui.mx * g.scale - cb.s[0][0], my = ui.my * g.scale - cb.s[0][1];
        float dl = sqrtf(mx * mx + my * my);
        if (dl > 1) { float w = 0.6f * sat(1.f - dl / (520.f * g.scale)); lx = lerpf(lx, mx / dl, w); ly = lerpf(ly, my / dl, w); }
    }
    float ll = sqrtf(lx * lx + ly * ly); if (ll > 1e-4f) { lx /= ll; ly /= ll; }
    cb.l[0] = lx; cb.l[1] = ly; cb.l[2] = st.rim; cb.l[3] = Max(0.2f, st.zoom);
    if (st.glow > 0.001f) { cb.glow[0] = lgx(st.gx); cb.glow[1] = lgy(st.gy); cb.glow[2] = Max(1.f, st.grad * s); cb.glow[3] = st.glow; }
    cb.sh[0] = st.shadow; cb.sh[1] = shb; cb.sh[2] = shdy; cb.sh[3] = st.sat;
    lg_draw_target(cb, PS_GLASS, qx0, qy0, qx1, qy1);
}
static void glass_rrect(Rect r, float rad, const GlassStyle& st, float alpha = 1.f) { GlassShape s = { r, rad }; glass_shapes(&s, 1, st, alpha); }

// ---------------- shader primitives ----------------
static bool lg_waves(Rect r, float phase, const WaveFx& fx, const u32* colors) {
    if (!lg.ok || !lg.w) return false;
    if (g_dry) return true;
    LGCB cb; memset(&cb, 0, sizeof cb);
    cb.s[0][0] = lgx(r.cx()); cb.s[0][1] = lgy(r.cy());
    cb.s[0][2] = r.w * lgs() * 0.5f; cb.s[0][3] = r.h * lgs() * 0.5f;
    cb.p[2] = g.alpha; cb.p[3] = phase;
    cb.gl[0] = fx.bright; cb.gl[1] = fx.amp; cb.gl[2] = Max(0.3f, fx.thick); cb.gl[3] = fx.glow;
    cb.s[1][0] = fx.bass; cb.s[1][1] = fx.mid; cb.s[1][2] = fx.high; cb.s[1][3] = fx.beat;
    for (int i = 0; i < 4; i++) { cb.s[2][i] = fx.band[i]; cb.s[3][i] = fx.band[4 + i]; }
    cb.r[0] = fx.rip; cb.r[1] = fx.vib;
    for (int i = 0; i < 3; i++) lg_col(cb.c[i], colors[i]);
    lg_begin3d();
    lg_draw_target(cb, PS_WAVE, lgx(r.x), lgy(r.y), lgx(r.r()), lgy(r.b()));
    return true;
}
// soft rounded rect (feather > 0: gaussian edge, e.g. glows/shadows), vertical gradient c0 -> c1
static bool lg_rrect(Rect r, float rad, u32 c0, u32 c1, float feather) {
    if (!lg.ok || !lg.w) return false;
    if (g_dry) return true;
    LGCB cb; memset(&cb, 0, sizeof cb);
    float s = lgs();
    float x0 = lgx(r.x), y0 = lgy(r.y), x1 = lgx(r.r()), y1 = lgy(r.b());
    cb.s[0][0] = (x0 + x1) * 0.5f; cb.s[0][1] = (y0 + y1) * 0.5f; cb.s[0][2] = (x1 - x0) * 0.5f; cb.s[0][3] = (y1 - y0) * 0.5f;
    cb.r[0] = Clamp(rad * s, 0.f, Min(cb.s[0][2], cb.s[0][3]));
    float f = feather * s; cb.gl[0] = f;
    cb.p[1] = 0; cb.p[2] = g.alpha;
    lg_col(cb.c[0], c0); lg_col(cb.c[1], c1);
    float e = f > 0.5f ? f * 1.6f : 1.f;
    lg_begin3d();
    lg_draw_target(cb, PS_SHAPE, x0 - e, y0 - e, x1 + e, y1 + e);
    return true;
}
static bool lg_rrect_grad(Rect r, float rad, u32 c0, u32 c1, bool vertical) {
    if (!lg.ok || !lg.w) return false;
    if (g_dry) return true;
    LGCB cb; memset(&cb, 0, sizeof cb);
    float s = lgs();
    float x0 = lgx(r.x), y0 = lgy(r.y), x1 = lgx(r.r()), y1 = lgy(r.b());
    cb.s[0][0] = (x0 + x1) * 0.5f; cb.s[0][1] = (y0 + y1) * 0.5f; cb.s[0][2] = (x1 - x0) * 0.5f; cb.s[0][3] = (y1 - y0) * 0.5f;
    cb.r[0] = Clamp(rad * s, 0.f, Min(cb.s[0][2], cb.s[0][3]));
    cb.p[1] = 0; cb.p[2] = g.alpha; cb.p[3] = vertical ? 0.f : 1.f;
    lg_col(cb.c[0], c0); lg_col(cb.c[1], c1);
    lg_begin3d();
    lg_draw_target(cb, PS_SHAPE, x0 - 1, y0 - 1, x1 + 1, y1 + 1);
    return true;
}
static bool lg_radial(float cx, float cy, float rx, float ry, u32 c0, u32 c1) {
    if (!lg.ok || !lg.w) return false;
    if (g_dry) return true;
    LGCB cb; memset(&cb, 0, sizeof cb);
    float s = lgs();
    cb.s[0][0] = lgx(cx); cb.s[0][1] = lgy(cy); cb.s[0][2] = Max(1.f, rx * s); cb.s[0][3] = Max(1.f, ry * s);
    cb.p[1] = 1; cb.p[2] = g.alpha;
    lg_col(cb.c[0], c0); lg_col(cb.c[1], c1);
    lg_begin3d();
    lg_draw_target(cb, PS_SHAPE, cb.s[0][0] - cb.s[0][2] - 1, cb.s[0][1] - cb.s[0][3] - 1, cb.s[0][0] + cb.s[0][2] + 1, cb.s[0][1] + cb.s[0][3] + 1);
    return true;
}
// living background: base colour + up to 4 soft colour fields (DIP centre/radii), fade = darkening toward the bottom,
// frost = «Новогодний режим» white creeping in from the window edges (colour fc)
struct BgBlob { float x, y, rx, ry; u32 c; };
static bool lg_background(u32 base, const BgBlob* b, int n, float fade, float vignette, float alpha = 1.f, float frost = 0.f, u32 fc = 0) {
    if (!lg.ok || !lg.w) return false;
    if (g_dry) return true;
    LGCB cb; memset(&cb, 0, sizeof cb);
    lg_col(cb.tint, base);
    for (int i = 0; i < 4; i++) {
        if (i < n) { cb.s[i][0] = b[i].x * g.scale; cb.s[i][1] = b[i].y * g.scale; cb.s[i][2] = b[i].rx * g.scale; cb.s[i][3] = b[i].ry * g.scale; lg_col(cb.c[i], b[i].c); }
        else { cb.s[i][2] = cb.s[i][3] = 1; }
    }
    cb.gl[0] = fade; cb.gl[1] = vignette; cb.gl[2] = frost; lg_col(cb.l, fc); cb.p[2] = g.alpha * alpha;
    lg_begin3d();
    lg_draw_target(cb, PS_BG, 0, 0, (float)lg.w, (float)lg.h, true);
    return true;
}
static bool lg_glass_ok() { return lg.ok; }
static void lg_frame_begin() { lg.end_hr = S_OK; lg.n_glass = lg.n_switch = 0; }
static HRESULT lg_frame_end() {
    HRESULT hr;
    if (g_lg3d) {
        ID3D11ShaderResourceView* nul[2] = { 0, 0 };
        g.d3dc->PSSetShaderResources(0, 2, nul); g.d3dc->OMSetRenderTargets(0, 0, 0);
        g_lg3d = false; hr = lg.end_hr;
    } else {
        d2d_clips_pop();
        hr = g.dc->EndDraw();
        if (SUCCEEDED(hr)) hr = lg.end_hr;
    }
    return hr;
}

#endif // __linux__
