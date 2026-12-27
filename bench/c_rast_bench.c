// Apples-to-apples SIMD f32x4 rasterizer micro-benchmark: Clang -O3 -mcpu=native vs Blood!
// Exact same 64 overlapping triangles in a 32x32 tile, edge equations, barycentrics, Z-test,
// and 3-sqrt sRGB packing for 20,000 iterations.
#include <arm_neon.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

typedef struct {
    float e0_dx, e0_dy, e0_c;
    float e1_dx, e1_dy, e1_c;
    float e2_dx, e2_dy, e2_c;
    float inv_area;
    float z0, z1, z2;
    float cr, cg, cb;
} BenchTri;

static inline float clampf(float x, float lo, float hi) {
    return x < lo ? lo : (x > hi ? hi : x);
}

static inline uint32_t fast_srgb_pack(float r, float g, float b) {
    float rs = clampf(r, 0.0f, 1.0f);
    float gs = clampf(g, 0.0f, 1.0f);
    float bs = clampf(b, 0.0f, 1.0f);
    float r1 = __builtin_sqrtf(rs), r2 = __builtin_sqrtf(r1), r3 = __builtin_sqrtf(r2);
    float g1 = __builtin_sqrtf(gs), g2 = __builtin_sqrtf(g1), g3 = __builtin_sqrtf(g2);
    float b1 = __builtin_sqrtf(bs), b2 = __builtin_sqrtf(b1), b3 = __builtin_sqrtf(b2);
    uint32_t ru = (uint32_t)clampf((0.585122381f * r1 + 0.783140355f * r2 - 0.368262736f * r3) * 255.0f + 0.5f, 0.0f, 255.0f);
    uint32_t gu = (uint32_t)clampf((0.585122381f * g1 + 0.783140355f * g2 - 0.368262736f * g3) * 255.0f + 0.5f, 0.0f, 255.0f);
    uint32_t bu = (uint32_t)clampf((0.585122381f * b1 + 0.783140355f * b2 - 0.368262736f * b3) * 255.0f + 0.5f, 0.0f, 255.0f);
    return ru | (gu << 8) | (bu << 16) | 0xFF000000u;
}

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static void build_tris(BenchTri *tris, int n) {
    for (int i = 0; i < n; i++) {
        float off = (float)(i % 8) * 1.1f;
        float x0 = 16.0f + (off - 4.0f) * 0.6f, y0 = 2.0f + (float)(i / 8) * 0.5f;
        float x1 = 29.0f - (float)(i % 5) * 0.8f, y1 = 29.0f - (float)(i % 4) * 0.7f;
        float x2 = 3.0f + (float)(i % 6) * 0.7f, y2 = 28.0f - (float)(i % 3) * 0.9f;
        float area = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
        tris[i] = (BenchTri){
            .e0_dx = y1 - y2, .e0_dy = x2 - x1, .e0_c = x1 * y2 - x2 * y1,
            .e1_dx = y2 - y0, .e1_dy = x0 - x2, .e1_c = x2 * y0 - x0 * y2,
            .e2_dx = y0 - y1, .e2_dy = x1 - x0, .e2_c = x0 * y1 - x1 * y0,
            .inv_area = 1.0f / area,
            .z0 = 0.25f + (float)(n - i) * 0.008f,
            .z1 = 0.26f + (float)(n - i) * 0.008f,
            .z2 = 0.24f + (float)(n - i) * 0.008f,
            .cr = 0.2f + 0.01f * (float)i,
            .cg = 0.3f + 0.008f * (float)(n - i),
            .cb = 0.65f,
        };
    }
}

static inline uint32x4_t simd_srgb_ch(float32x4_t v) {
    float32x4_t c = vminq_f32(vmaxq_f32(v, vdupq_n_f32(0.0f)), vdupq_n_f32(1.0f));
    float32x4_t s1 = vsqrtq_f32(c);
    float32x4_t s2 = vsqrtq_f32(s1);
    float32x4_t s3 = vsqrtq_f32(s2);
    float32x4_t s = vfmaq_f32(vfmaq_f32(vmulq_f32(s1, vdupq_n_f32(0.585122381f)), s2, vdupq_n_f32(0.783140355f)), s3, vdupq_n_f32(-0.368262736f));
    float32x4_t sc = vminq_f32(vmaxq_f32(vfmaq_f32(vdupq_n_f32(0.5f), s, vdupq_n_f32(255.0f)), vdupq_n_f32(0.0f)), vdupq_n_f32(255.0f));
    return vcvtq_u32_f32(sc);
}

static void rast_tile_c(const BenchTri *tris, int n, uint32_t *color, float *depth) {
    const float32x4_t zero = vdupq_n_f32(0.0f);
    const float32x4_t one = vdupq_n_f32(1.0f);
    const float lane_arr[4] = {0.5f, 1.5f, 2.5f, 3.5f};
    const float32x4_t lanes = vld1q_f32(lane_arr);

    for (int i = 0; i < 1024; i++) { color[i] = 0xFF000000u; depth[i] = 1.0f; }

    for (int t = 0; t < n; t++) {
        const BenchTri tr = tris[t];
        float32x4_t dx0 = vdupq_n_f32(tr.e0_dx);
        float32x4_t dx1 = vdupq_n_f32(tr.e1_dx);
        float32x4_t dx2 = vdupq_n_f32(tr.e2_dx);
        float32x4_t inv_a = vdupq_n_f32(tr.inv_area);
        float32x4_t z0 = vdupq_n_f32(tr.z0);
        float32x4_t z1 = vdupq_n_f32(tr.z1);
        float32x4_t z2 = vdupq_n_f32(tr.z2);
        float32x4_t s0 = vdupq_n_f32(tr.e0_dx * 4.0f);
        float32x4_t s1 = vdupq_n_f32(tr.e1_dx * 4.0f);
        float32x4_t s2 = vdupq_n_f32(tr.e2_dx * 4.0f);

        for (int py = 0; py < 32; py++) {
            float fy = (float)py + 0.5f;
            float32x4_t e0 = vfmaq_f32(vdupq_n_f32(tr.e0_dy * fy + tr.e0_c), dx0, lanes);
            float32x4_t e1 = vfmaq_f32(vdupq_n_f32(tr.e1_dy * fy + tr.e1_c), dx1, lanes);
            float32x4_t e2 = vfmaq_f32(vdupq_n_f32(tr.e2_dy * fy + tr.e2_c), dx2, lanes);
            int row = py * 32;

            for (int px = 0; px < 32; px += 4) {
                uint32x4_t m = vandq_u32(vcgeq_f32(e0, zero), vandq_u32(vcgeq_f32(e1, zero), vcgeq_f32(e2, zero)));
                if (vmaxvq_u32(m) != 0) {
                    float32x4_t w0 = vmulq_f32(e0, inv_a);
                    float32x4_t w1 = vmulq_f32(e1, inv_a);
                    float32x4_t w2 = vmulq_f32(e2, inv_a);
                    float32x4_t z = vfmaq_f32(vmulq_f32(w2, z2), w1, z1);
                    z = vfmaq_f32(z, w0, z0);
                    float32x4_t old_d = vld1q_f32(&depth[row + px]);
                    uint32x4_t zp = vandq_u32(m, vandq_u32(vcgeq_f32(z, zero), vandq_u32(vcleq_f32(z, one), vcltq_f32(z, old_d))));
                    if (vmaxvq_u32(zp) != 0) {
                        vst1q_f32(&depth[row + px], vbslq_f32(zp, z, old_d));
                        float32x4_t cr4 = vdupq_n_f32(tr.cr);
                        float32x4_t cg4 = vdupq_n_f32(tr.cg);
                        float32x4_t cb4 = vdupq_n_f32(tr.cb);
                        uint32x4_t ru = simd_srgb_ch(vfmaq_f32(vmulq_f32(cr4, w0), cg4, w1));
                        uint32x4_t gu = simd_srgb_ch(vfmaq_f32(vmulq_f32(cg4, w1), cb4, w2));
                        uint32x4_t bu = simd_srgb_ch(vfmaq_f32(vmulq_f32(cb4, w2), cr4, w0));
                        uint32x4_t packed = vorrq_u32(vorrq_u32(ru, vshlq_n_u32(gu, 8)), vorrq_u32(vshlq_n_u32(bu, 16), vdupq_n_u32(0xFF000000u)));
                        uint32x4_t old_c = vld1q_u32(&color[row + px]);
                        vst1q_u32(&color[row + px], vbslq_u32(zp, packed, old_c));
                    }
                }
                e0 = vaddq_f32(e0, s0);
                e1 = vaddq_f32(e1, s1);
                e2 = vaddq_f32(e2, s2);
            }
        }
    }
}

int main(void) {
    const int N_TRIS = 64;
    const int ITERS = 4000;
    BenchTri tris[64];
    uint32_t color[1024];
    float depth[1024];
    build_tris(tris, N_TRIS);

    for (int i = 0; i < 100; i++) rast_tile_c(tris, N_TRIS, color, depth);
    uint64_t t0 = now_ns();
    for (int i = 0; i < ITERS; i++) rast_tile_c(tris, N_TRIS, color, depth);
    uint64_t dt = now_ns() - t0;

    uint64_t csum = 0;
    for (int i = 0; i < 1024; i++) csum += color[i];
    double us = (double)dt / (double)ITERS / 1000.0;
    double mpix = (1024.0 * 1000.0) / ((double)dt / (double)ITERS);
    printf("C NEON (-O3 -mcpu=native): %.2f us/tile | %.2f MPix/s (64 overlapping tris) | checksum=%llu\n",
           us, mpix, (unsigned long long)csum);
    return 0;
}
