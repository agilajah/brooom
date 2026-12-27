// Minimal handle storage shim for C-ABI cdylib persistence across vk* calls.
// All Vulkan validation, SPIR-V decoding/VM, SIMD rasterization & scheduling live in Blood.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint32_t width;
    uint32_t height;
    uint32_t tri_input;
    uint32_t tri_visible;
    uint32_t active_tiles;
    uint32_t total_tiles;
    uint32_t worker_threads;
    uint32_t shade_mode;
    uint64_t render_ns;
    uint64_t hot_allocs;
    uint64_t budget_cap;
    uint64_t budget_used;
    uint64_t rejected_oom;
    uint32_t shader_loaded;
    uint32_t cmd_recording;
    uint32_t cmd_draw_count;
    uint32_t *framebuffer;
    size_t fb_pixels;
} BrooomHandleState;

static BrooomHandleState g_state;

int32_t brooom_shim_init(uint32_t width, uint32_t height, uint64_t budget_cap) {
    memset(&g_state, 0, sizeof(g_state));
    size_t pixels = (size_t)width * (size_t)height;
    g_state.framebuffer = (uint32_t *)calloc(pixels, sizeof(uint32_t));
    if (!g_state.framebuffer) return -2;
    g_state.width = width;
    g_state.height = height;
    g_state.fb_pixels = pixels;
    g_state.budget_cap = budget_cap;
    g_state.budget_used = pixels * sizeof(uint32_t);
    return 0;
}

void brooom_shim_destroy(void) {
    free(g_state.framebuffer);
    memset(&g_state, 0, sizeof(g_state));
}

void brooom_shim_write_fb(const uint32_t *src, size_t count) {
    if (!g_state.framebuffer || !src) return;
    size_t n = count < g_state.fb_pixels ? count : g_state.fb_pixels;
    memcpy(g_state.framebuffer, src, n * sizeof(uint32_t));
}

uint32_t brooom_shim_read_fb(uint32_t *dst, size_t count) {
    if (!g_state.framebuffer || !dst) return 0;
    size_t n = count < g_state.fb_pixels ? count : g_state.fb_pixels;
    memcpy(dst, g_state.framebuffer, n * sizeof(uint32_t));
    return (uint32_t)n;
}

void brooom_shim_set_stats(
    uint32_t width, uint32_t height,
    uint32_t tri_input, uint32_t tri_visible,
    uint32_t active_tiles, uint32_t total_tiles,
    uint32_t worker_threads, uint64_t render_ns,
    uint64_t hot_allocs
) {
    g_state.width = width;
    g_state.height = height;
    g_state.tri_input = tri_input;
    g_state.tri_visible = tri_visible;
    g_state.active_tiles = active_tiles;
    g_state.total_tiles = total_tiles;
    g_state.worker_threads = worker_threads;
    g_state.render_ns = render_ns;
    g_state.hot_allocs = hot_allocs;
}

void brooom_shim_set_flags(uint32_t shader_loaded, uint32_t cmd_recording, uint32_t cmd_draw_count, uint32_t shade_mode) {
    g_state.shader_loaded = shader_loaded;
    g_state.cmd_recording = cmd_recording;
    g_state.cmd_draw_count = cmd_draw_count;
    g_state.shade_mode = shade_mode;
}

uint32_t brooom_shim_get_u32(uint32_t field) {
    switch (field) {
        case 0: return g_state.width;
        case 1: return g_state.height;
        case 2: return g_state.tri_input;
        case 3: return g_state.tri_visible;
        case 4: return g_state.active_tiles;
        case 5: return g_state.total_tiles;
        case 6: return g_state.worker_threads;
        case 7: return g_state.shade_mode;
        case 8: return g_state.shader_loaded;
        case 9: return g_state.cmd_recording;
        case 10: return g_state.cmd_draw_count;
        default: return 0;
    }
}

uint64_t brooom_shim_get_u64(uint32_t field) {
    switch (field) {
        case 0: return g_state.render_ns;
        case 1: return g_state.hot_allocs;
        case 2: return g_state.budget_cap;
        case 3: return g_state.budget_used;
        case 4: return g_state.rejected_oom;
        default: return 0;
    }
}

int32_t brooom_shim_try_budget_alloc(uint64_t bytes) {
    if (bytes > g_state.budget_cap || g_state.budget_used > g_state.budget_cap - bytes) {
        g_state.rejected_oom++;
        return -2;
    }
    g_state.budget_used += bytes;
    return 0;
}

void brooom_shim_budget_free(uint64_t bytes) {
    if (bytes >= g_state.budget_used) g_state.budget_used = 0;
    else g_state.budget_used -= bytes;
}
