// 100% Standard Unmodified Khronos Vulkan 1.4 C Application.
// ZERO brooom_* headers, ZERO custom symbols — links ONLY against official libvulkan!
// Builds a real 3D faceted geodesic torus+core mesh in C, uploads VkBuffer vertex+index buffers,
// loads BOTH target/reactor.vert.spv & target/reactor.frag.spv, pushes MVP via vkCmdPushConstants,
// and renders 1280x720 via vkCmdDrawIndexed -> vkQueueSubmit -> vkMapMemory!
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>

typedef struct {
    float px, py, pz;
    float nx, ny, nz;
    float u, v;
    float r, g, b;
    float mat;
} AppVertex;

static uint32_t *read_spv(const char *path, size_t *out_bytes) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || (sz % 4) != 0) { fclose(f); return NULL; }
    uint32_t *buf = (uint32_t *)malloc((size_t)sz);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) { free(buf); fclose(f); return NULL; }
    fclose(f);
    *out_bytes = (size_t)sz;
    return buf;
}

static void mat4_mul(const float *a, const float *b, float *o) {
    for (int c = 0; c < 4; c++) {
        for (int r = 0; r < 4; r++) {
            float s = 0.0f;
            for (int k = 0; k < 4; k++) s += a[k * 4 + r] * b[c * 4 + k];
            o[c * 4 + r] = s;
        }
    }
}

static void mat4_persp(float fovy, float aspect, float zn, float zf, float *m) {
    memset(m, 0, 64);
    float f = 1.0f / tanf(fovy * 0.5f);
    m[0] = f / aspect;
    m[5] = f;
    m[10] = zf / (zn - zf);
    m[11] = -1.0f;
    m[14] = (zf * zn) / (zn - zf);
}

static void mat4_lookat(const float *e, const float *t, float *m) {
    float fx = t[0]-e[0], fy = t[1]-e[1], fz = t[2]-e[2];
    float fl = sqrtf(fx*fx + fy*fy + fz*fz);
    fx /= fl; fy /= fl; fz /= fl;
    float sx = fy*0 - fz*1, sy = fz*0 - fx*0, sz = fx*1 - fy*0;
    float sl = sqrtf(sx*sx + sy*sy + sz*sz);
    sx /= sl; sy /= sl; sz /= sl;
    float ux = sy*fz - sz*fy, uy = sz*fx - sx*fz, uz = sx*fy - sy*fx;
    memset(m, 0, 64);
    m[0] = sx; m[4] = sy; m[8]  = sz; m[12] = -(sx*e[0] + sy*e[1] + sz*e[2]);
    m[1] = ux; m[5] = uy; m[9]  = uz; m[13] = -(ux*e[0] + uy*e[1] + uz*e[2]);
    m[2] = -fx; m[6] = -fy; m[10] = -fz; m[14] = (fx*e[0] + fy*e[1] + fz*e[2]);
    m[15] = 1.0f;
}

static void append_torus(AppVertex **vs, uint32_t *vc, uint32_t *vcap,
                         uint32_t **is, uint32_t *ic, uint32_t *icap,
                         float R, float r, uint32_t su, uint32_t sv,
                         float cr, float cg, float cb, float tilt_x, float tilt_y) {
    uint32_t base = *vc;
    float cx = cosf(tilt_x), sx = sinf(tilt_x);
    float cy = cosf(tilt_y), sy = sinf(tilt_y);
    for (uint32_t iu = 0; iu <= su; iu++) {
        float u = (float)iu / (float)su;
        float th = u * 6.2831853f;
        float ct = cosf(th), st = sinf(th);
        for (uint32_t iv = 0; iv <= sv; iv++) {
            float v = (float)iv / (float)sv;
            float ph = v * 6.2831853f;
            float cp = cosf(ph), sp = sinf(ph);
            float lx = (R + r * cp) * ct;
            float ly = r * sp;
            float lz = (R + r * cp) * st;
            float nx = cp * ct, ny = sp, nz = cp * st;
            // rotate X then Y
            float px1 = lx, py1 = ly * cx - lz * sx, pz1 = ly * sx + lz * cx;
            float px2 = px1 * cy + pz1 * sy, py2 = py1, pz2 = -px1 * sy + pz1 * cy;
            float nx1 = nx, ny1 = ny * cx - nz * sx, nz1 = ny * sx + nz * cx;
            float nx2 = nx1 * cy + nz1 * sy, ny2 = ny1, nz2 = -nx1 * sy + nz1 * cy;
            if (*vc >= *vcap) { *vcap *= 2; *vs = realloc(*vs, *vcap * sizeof(AppVertex)); }
            (*vs)[(*vc)++] = (AppVertex){ px2, py2, pz2, nx2, ny2, nz2, u, v, cr, cg, cb, 0.0f };
        }
    }
    uint32_t stride = sv + 1;
    for (uint32_t iu = 0; iu < su; iu++) {
        for (uint32_t iv = 0; iv < sv; iv++) {
            uint32_t a = base + iu * stride + iv;
            uint32_t b = a + stride;
            uint32_t c = b + 1;
            uint32_t d = a + 1;
            if (*ic + 6 > *icap) { *icap *= 2; *is = realloc(*is, *icap * sizeof(uint32_t)); }
            (*is)[(*ic)++] = a; (*is)[(*ic)++] = d; (*is)[(*ic)++] = c;
            (*is)[(*ic)++] = a; (*is)[(*ic)++] = c; (*is)[(*ic)++] = b;
        }
    }
}

static void append_sphere(AppVertex **vs, uint32_t *vc, uint32_t *vcap,
                          uint32_t **is, uint32_t *ic, uint32_t *icap,
                          float rad, uint32_t slon, uint32_t slat,
                          float cr, float cg, float cb, float mat_id) {
    uint32_t base = *vc;
    for (uint32_t iy = 0; iy <= slat; iy++) {
        float v = (float)iy / (float)slat;
        float th = v * 3.14159265f;
        float st = sinf(th), ct = cosf(th);
        for (uint32_t ix = 0; ix <= slon; ix++) {
            float u = (float)ix / (float)slon;
            float ph = u * 6.2831853f;
            float cp = cosf(ph), sp = sinf(ph);
            float nx = st * cp, ny = ct, nz = st * sp;
            float wave = 1.0f + 0.06f * sinf(nx * 6.0f) * cosf(ny * 6.0f);
            if (*vc >= *vcap) { *vcap *= 2; *vs = realloc(*vs, *vcap * sizeof(AppVertex)); }
            (*vs)[(*vc)++] = (AppVertex){ nx * rad * wave, ny * rad * wave, nz * rad * wave, nx, ny, nz, u, v, cr, cg, cb, mat_id };
        }
    }
    uint32_t stride = slon + 1;
    for (uint32_t iy = 0; iy < slat; iy++) {
        for (uint32_t ix = 0; ix < slon; ix++) {
            uint32_t a = base + iy * stride + ix;
            uint32_t b = a + 1;
            uint32_t c = a + stride + 1;
            uint32_t d = a + stride;
            if (*ic + 6 > *icap) { *icap *= 2; *is = realloc(*is, *icap * sizeof(uint32_t)); }
            (*is)[(*ic)++] = a; (*is)[(*ic)++] = b; (*is)[(*ic)++] = c;
            (*is)[(*ic)++] = a; (*is)[(*ic)++] = c; (*is)[(*ic)++] = d;
        }
    }
}

int main(void) {
    const uint32_t W = 1280, H = 720;

    VkApplicationInfo app = {
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "Standard Khronos Vulkan 1.4 C App",
        .apiVersion = VK_API_VERSION_1_4,
    };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app };
    VkInstance instance = VK_NULL_HANDLE;
    if (vkCreateInstance(&ici, NULL, &instance) != VK_SUCCESS) { fprintf(stderr, "vkCreateInstance failed\n"); return 1; }

    uint32_t pd_count = 1;
    VkPhysicalDevice pd = VK_NULL_HANDLE;
    vkEnumeratePhysicalDevices(instance, &pd_count, &pd);
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(pd, &props);
    printf("[real_vk_app] Selected GPU: %s (Vulkan %u.%u.%u)\n",
           props.deviceName, VK_API_VERSION_MAJOR(props.apiVersion),
           VK_API_VERSION_MINOR(props.apiVersion), VK_API_VERSION_PATCH(props.apiVersion));

    float qprio = 1.0f;
    VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = 0, .queueCount = 1, .pQueuePriorities = &qprio };
    VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci };
    VkDevice device = VK_NULL_HANDLE;
    if (vkCreateDevice(pd, &dci, NULL, &device) != VK_SUCCESS) { fprintf(stderr, "vkCreateDevice failed\n"); return 1; }
    VkQueue queue = VK_NULL_HANDLE;
    vkGetDeviceQueue(device, 0, 0, &queue);

    // Bounded OOM guard test via standard vkAllocateMemory(1 GiB)
    VkMemoryAllocateInfo oom_ai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = 1024ull * 1024ull * 1024ull };
    VkDeviceMemory oom_mem = VK_NULL_HANDLE;
    printf("[real_vk_app] OOM guard vkAllocateMemory(1 GiB): rc=%d (expected -2 VK_ERROR_OUT_OF_HOST_MEMORY)\n",
           (int)vkAllocateMemory(device, &oom_ai, NULL, &oom_mem));

    // Load BOTH real glslangValidator-compiled SPIR-V shaders (vertex + fragment)!
    size_t vspv_bytes = 0, fspv_bytes = 0;
    uint32_t *vspv = read_spv("target/reactor.vert.spv", &vspv_bytes);
    uint32_t *fspv = read_spv("target/reactor.frag.spv", &fspv_bytes);
    if (!vspv || !fspv) { fprintf(stderr, "Failed to read SPIR-V shaders\n"); return 1; }
    VkShaderModule vert_mod = VK_NULL_HANDLE, frag_mod = VK_NULL_HANDLE;
    VkShaderModuleCreateInfo vci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = vspv_bytes, .pCode = vspv };
    VkShaderModuleCreateInfo fci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = fspv_bytes, .pCode = fspv };
    if (vkCreateShaderModule(device, &vci, NULL, &vert_mod) != VK_SUCCESS ||
        vkCreateShaderModule(device, &fci, NULL, &frag_mod) != VK_SUCCESS) {
        fprintf(stderr, "vkCreateShaderModule failed\n"); return 1;
    }
    free(vspv); free(fspv);
    printf("[real_vk_app] Loaded real vertex (%zu B) + fragment (%zu B) SPIR-V via vkCreateShaderModule\n", vspv_bytes, fspv_bytes);

    // Build real 3D caller-owned geometry in C: molten core + 3 tilted anodized tori!
    uint32_t vcap = 4096, vc = 0, icap = 16384, ic = 0;
    AppVertex *verts = malloc(vcap * sizeof(AppVertex));
    uint32_t *idxs = malloc(icap * sizeof(uint32_t));
    append_sphere(&verts, &vc, &vcap, &idxs, &ic, &icap, 0.72f, 32, 18, 1.0f, 0.42f, 0.14f, 3.0f);
    append_torus(&verts, &vc, &vcap, &idxs, &ic, &icap, 1.38f, 0.14f, 56, 16, 0.16f, 0.88f, 1.0f, 0.55f, 0.35f);
    append_torus(&verts, &vc, &vcap, &idxs, &ic, &icap, 1.92f, 0.16f, 64, 16, 1.0f, 0.68f, 0.18f, -0.72f, 0.62f);
    append_torus(&verts, &vc, &vcap, &idxs, &ic, &icap, 2.45f, 0.15f, 72, 16, 0.92f, 0.22f, 0.48f, 0.32f, -0.84f);
    printf("[real_vk_app] Built caller-owned mesh: %u verts, %u indices (%u tris)\n", vc, ic, ic / 3);

    // Upload Vertex + Index Buffers via standard VkBuffer + vkAllocateMemory + vkMapMemory
    VkDeviceSize vb_size = (VkDeviceSize)vc * sizeof(AppVertex);
    VkDeviceSize ib_size = (VkDeviceSize)ic * sizeof(uint32_t);
    VkBuffer vbuf = VK_NULL_HANDLE, ibuf = VK_NULL_HANDLE;
    VkBufferCreateInfo vbci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = vb_size, .usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT };
    VkBufferCreateInfo ibci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = ib_size, .usage = VK_BUFFER_USAGE_INDEX_BUFFER_BIT };
    vkCreateBuffer(device, &vbci, NULL, &vbuf);
    vkCreateBuffer(device, &ibci, NULL, &ibuf);

    VkMemoryRequirements vreq, ireq;
    vkGetBufferMemoryRequirements(device, vbuf, &vreq);
    vkGetBufferMemoryRequirements(device, ibuf, &ireq);
    VkDeviceMemory vmem = VK_NULL_HANDLE, imem = VK_NULL_HANDLE;
    VkMemoryAllocateInfo vmai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = vreq.size };
    VkMemoryAllocateInfo imai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = ireq.size };
    vkAllocateMemory(device, &vmai, NULL, &vmem);
    vkAllocateMemory(device, &imai, NULL, &imem);
    vkBindBufferMemory(device, vbuf, vmem, 0);
    vkBindBufferMemory(device, ibuf, imem, 0);
    void *vp = NULL, *ip = NULL;
    vkMapMemory(device, vmem, 0, vb_size, 0, &vp); memcpy(vp, verts, (size_t)vb_size); vkUnmapMemory(device, vmem);
    vkMapMemory(device, imem, 0, ib_size, 0, &ip); memcpy(ip, idxs, (size_t)ib_size); vkUnmapMemory(device, imem);
    free(verts); free(idxs);

    // Output color image
    VkImageCreateInfo img_ci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM, .extent = { W, H, 1 },
        .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_LINEAR, .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
    };
    VkImage img = VK_NULL_HANDLE;
    vkCreateImage(device, &img_ci, NULL, &img);
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(device, img, &req);
    VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = req.size };
    VkDeviceMemory mem = VK_NULL_HANDLE;
    vkAllocateMemory(device, &mai, NULL, &mem);
    vkBindImageMemory(device, img, mem, 0);

    VkImageViewCreateInfo ivci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = img, .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
    };
    VkImageView view = VK_NULL_HANDLE;
    vkCreateImageView(device, &ivci, NULL, &view);

    VkAttachmentDescription att = { .format = VK_FORMAT_R8G8B8A8_UNORM, .samples = VK_SAMPLE_COUNT_1_BIT, .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE, .finalLayout = VK_IMAGE_LAYOUT_GENERAL };
    VkAttachmentReference aref = { .attachment = 0, .layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkSubpassDescription sub = { .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS, .colorAttachmentCount = 1, .pColorAttachments = &aref };
    VkRenderPassCreateInfo rpci = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .attachmentCount = 1, .pAttachments = &att, .subpassCount = 1, .pSubpasses = &sub };
    VkRenderPass rp = VK_NULL_HANDLE;
    vkCreateRenderPass(device, &rpci, NULL, &rp);
    VkFramebufferCreateInfo fbci = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = rp, .attachmentCount = 1, .pAttachments = &view, .width = W, .height = H, .layers = 1 };
    VkFramebuffer fb = VK_NULL_HANDLE;
    vkCreateFramebuffer(device, &fbci, NULL, &fb);
    VkPipelineLayoutCreateInfo plci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkPipelineLayout layout = VK_NULL_HANDLE;
    vkCreatePipelineLayout(device, &plci, NULL, &layout);

    VkPipelineShaderStageCreateInfo stages[2] = {
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = vert_mod, .pName = "main" },
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = frag_mod, .pName = "main" },
    };
    VkGraphicsPipelineCreateInfo gpci = { .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stageCount = 2, .pStages = stages, .layout = layout, .renderPass = rp };
    VkPipeline pipe = VK_NULL_HANDLE;
    vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &gpci, NULL, &pipe);

    VkCommandPoolCreateInfo cpci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
    VkCommandPool pool = VK_NULL_HANDLE;
    vkCreateCommandPool(device, &cpci, NULL, &pool);
    VkCommandBufferAllocateInfo cbai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    vkAllocateCommandBuffers(device, &cbai, &cmd);

    float proj[16], view_m[16], pc[24];
    float eye[3] = { 0.0f, 1.5f, 6.2f }, target[3] = { 0.0f, 0.0f, 0.0f };
    mat4_persp(0.76f, (float)W / (float)H, 0.2f, 80.0f, proj);
    mat4_lookat(eye, target, view_m);
    mat4_mul(proj, view_m, pc);
    pc[16] = 0.58f; pc[17] = 0.72f; pc[18] = 0.39f; pc[19] = 0.0f; // light_dir
    pc[20] = 0.65f; pc[21] = 0.0f;  pc[22] = 0.0f;  pc[23] = 1.0f; // params

    VkCommandBufferBeginInfo cbbi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    VkRenderPassBeginInfo rpbi = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = rp, .framebuffer = fb, .renderArea = { { 0, 0 }, { W, H } } };
    VkDeviceSize voff = 0;
    vkBeginCommandBuffer(cmd, &cbbi);
    vkCmdBeginRenderPass(cmd, &rpbi, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
    vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), pc);
    vkCmdBindVertexBuffers(cmd, 0, 1, &vbuf, &voff);
    vkCmdBindIndexBuffer(cmd, ibuf, 0, VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexed(cmd, ic, 1, 0, 0, 0);
    vkCmdEndRenderPass(cmd);
    vkEndCommandBuffer(cmd);

    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
    if (vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE) != VK_SUCCESS) { fprintf(stderr, "vkQueueSubmit failed\n"); return 1; }
    vkQueueWaitIdle(queue);

    uint8_t *rgba = NULL;
    vkMapMemory(device, mem, 0, (VkDeviceSize)W * H * 4u, 0, (void **)&rgba);
    FILE *out = fopen("target/real_vk_app.ppm", "wb");
    if (out) {
        fprintf(out, "P6\n%u %u\n255\n", W, H);
        for (uint32_t i = 0; i < W * H; i++) {
            uint8_t rgb[3] = { rgba[i * 4 + 0], rgba[i * 4 + 1], rgba[i * 4 + 2] };
            fwrite(rgb, 1, 3, out);
        }
        fclose(out);
    }
    vkUnmapMemory(device, mem);
    printf("[real_vk_app] Rendered 1280x720 caller mesh via vkCmdDrawIndexed -> target/real_vk_app.ppm\n");

    vkFreeCommandBuffers(device, pool, 1, &cmd);
    vkDestroyCommandPool(device, pool, NULL);
    vkDestroyPipeline(device, pipe, NULL);
    vkDestroyPipelineLayout(device, layout, NULL);
    vkDestroyFramebuffer(device, fb, NULL);
    vkDestroyRenderPass(device, rp, NULL);
    vkDestroyImageView(device, view, NULL);
    vkDestroyImage(device, img, NULL);
    vkFreeMemory(device, mem, NULL);
    vkDestroyBuffer(device, vbuf, NULL);
    vkDestroyBuffer(device, ibuf, NULL);
    vkFreeMemory(device, vmem, NULL);
    vkFreeMemory(device, imem, NULL);
    vkDestroyShaderModule(device, vert_mod, NULL);
    vkDestroyShaderModule(device, frag_mod, NULL);
    vkDestroyDevice(device, NULL);
    vkDestroyInstance(instance, NULL);
    return 0;
}
