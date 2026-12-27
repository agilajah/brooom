#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "brooom.h"

int main(void) {
    const uint32_t W = 1280, H = 720;
    const uint32_t VK_API_1_4 = (1u << 22) | (4u << 12);

    uint64_t inst = 0, dev = 0, shader = 0, oom_buf = 0;
    int32_t rc = brooom_demo_create_instance(VK_API_1_4, &inst, 1);
    if (rc != 0) { fprintf(stderr, "brooom_demo_create_instance failed: %d\n", rc); return 1; }

    rc = brooom_demo_create_device(W, H, 64ull * 1024ull * 1024ull, &dev, 1);
    if (rc != 0) { fprintf(stderr, "brooom_demo_create_device failed: %d\n", rc); return 1; }

    int32_t oom_rc = brooom_demo_create_buffer(1024ull * 1024ull * 1024ull, &oom_buf, 1);
    printf("[C ICD] OOM guard test (1 GiB on 64 MiB cap): rc=%d (expected -2 VK_ERROR_OUT_OF_HOST_MEMORY)\n", oom_rc);

    uint32_t spirv_words[] = {
        0x07230203u, 0x00010300u, 0x56520001u, 16u, 0u,
        (2u << 16) | 17u, 1u,
        (3u << 16) | 14u, 0u, 1u,
        (3u << 16) | 15u, 4u, 1u,
    };
    rc = brooom_demo_create_shader(spirv_words, sizeof(spirv_words) / sizeof(spirv_words[0]), &shader, 1);
    if (rc != 0) { fprintf(stderr, "brooom_demo_create_shader failed: %d\n", rc); return 1; }

    brooom_demo_begin_cmd();
    brooom_demo_bind_pipeline(1u); // SHADE_HEATMAP_SPLIT
    brooom_demo_draw();
    brooom_demo_end_cmd();

    rc = brooom_demo_queue_submit(0.65f);
    if (rc != 0) { fprintf(stderr, "brooom_demo_queue_submit failed: %d\n", rc); return 1; }

    brooom_BrooomFrameStatsC stats = {0};
    brooom_get_stats(&stats, 1);
    printf("[C ICD] Driver API: Vulkan %u.%u\n", (brooom_api_version() >> 22) & 0x3FFu, (brooom_api_version() >> 12) & 0x3FFu);
    printf("[C ICD] Rendered %ux%u | tris %u/%u | tiles %u/%u | %u workers | %.2f ms (%.1f FPS) | hot_allocs=%llu | oom_rejected=%llu\n",
           stats.width, stats.height, stats.tri_visible, stats.tri_input,
           stats.active_tiles, stats.total_tiles, stats.worker_threads,
           (double)stats.render_ns / 1e6,
           stats.render_ns > 0 ? 1e9 / (double)stats.render_ns : 0.0,
           (unsigned long long)stats.hot_allocs,
           (unsigned long long)stats.rejected_oom);

    size_t px_count = (size_t)W * (size_t)H;
    uint32_t *rgba = (uint32_t *)malloc(px_count * sizeof(uint32_t));
    if (!rgba) return 1;
    uint32_t got = brooom_read_framebuffer_rgba(rgba, px_count);

    FILE *f = fopen("target/c_icd_demo.ppm", "wb");
    if (!f) { perror("fopen"); free(rgba); return 1; }
    fprintf(f, "P6\n%u %u\n255\n", W, H);
    for (size_t i = 0; i < px_count; i++) {
        uint32_t px = rgba[i];
        uint8_t rgb[3] = {
            (uint8_t)(px & 0xFFu),
            (uint8_t)((px >> 8) & 0xFFu),
            (uint8_t)((px >> 16) & 0xFFu),
        };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
    free(rgba);
    printf("[C ICD] Wrote target/c_icd_demo.ppm (%u pixels)\n", got);

    brooom_demo_destroy_shader(shader);
    brooom_demo_destroy_device(dev);
    brooom_demo_destroy_instance(inst);
    return 0;
}
