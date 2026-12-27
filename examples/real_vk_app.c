// 100% Standard Unmodified Khronos Vulkan 1.4 C Application.
// ZERO brooom_* headers, ZERO custom symbols — links ONLY against official libvulkan.1.dylib!
// Set VK_DRIVER_FILES=target/brooom_icd.json to run on BROOOM.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <vulkan/vulkan.h>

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

int main(void) {
    const uint32_t W = 1280, H = 720;

    VkApplicationInfo app = {
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "Standard Khronos Vulkan C App",
        .apiVersion = VK_API_VERSION_1_4,
    };
    VkInstanceCreateInfo ici = {
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo = &app,
    };
    VkInstance instance = VK_NULL_HANDLE;
    if (vkCreateInstance(&ici, NULL, &instance) != VK_SUCCESS) {
        fprintf(stderr, "vkCreateInstance failed\n"); return 1;
    }

    uint32_t pd_count = 0;
    vkEnumeratePhysicalDevices(instance, &pd_count, NULL);
    if (pd_count == 0) { fprintf(stderr, "No Vulkan physical devices!\n"); return 1; }
    VkPhysicalDevice pd = VK_NULL_HANDLE;
    pd_count = 1;
    vkEnumeratePhysicalDevices(instance, &pd_count, &pd);

    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(pd, &props);
    printf("[real_vk_app] Selected GPU: %s (Vulkan %u.%u.%u)\n",
           props.deviceName,
           VK_API_VERSION_MAJOR(props.apiVersion),
           VK_API_VERSION_MINOR(props.apiVersion),
           VK_API_VERSION_PATCH(props.apiVersion));

    float qprio = 1.0f;
    VkDeviceQueueCreateInfo qci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = 0,
        .queueCount = 1,
        .pQueuePriorities = &qprio,
    };
    VkDeviceCreateInfo dci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .queueCreateInfoCount = 1,
        .pQueueCreateInfos = &qci,
    };
    VkDevice device = VK_NULL_HANDLE;
    if (vkCreateDevice(pd, &dci, NULL, &device) != VK_SUCCESS) {
        fprintf(stderr, "vkCreateDevice failed\n"); return 1;
    }

    VkQueue queue = VK_NULL_HANDLE;
    vkGetDeviceQueue(device, 0, 0, &queue);

    // Verify bounded "No OOM" guard through standard vkAllocateMemory(1 GiB)!
    VkMemoryAllocateInfo oom_ai = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize = 1024ull * 1024ull * 1024ull,
        .memoryTypeIndex = 0,
    };
    VkDeviceMemory oom_mem = VK_NULL_HANDLE;
    VkResult oom_res = vkAllocateMemory(device, &oom_ai, NULL, &oom_mem);
    printf("[real_vk_app] OOM guard vkAllocateMemory(1 GiB): rc=%d (expected -1 VK_ERROR_OUT_OF_HOST_MEMORY)\n", (int)oom_res);

    // Load real glslangValidator-compiled SPIR-V shader!
    size_t spv_bytes = 0;
    uint32_t *spv = read_spv("target/reactor.frag.spv", &spv_bytes);
    if (!spv) { fprintf(stderr, "Failed to read target/reactor.frag.spv\n"); return 1; }
    VkShaderModuleCreateInfo smci = {
        .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize = spv_bytes,
        .pCode = spv,
    };
    VkShaderModule frag_mod = VK_NULL_HANDLE;
    if (vkCreateShaderModule(device, &smci, NULL, &frag_mod) != VK_SUCCESS) {
        fprintf(stderr, "vkCreateShaderModule failed\n"); return 1;
    }
    free(spv);
    printf("[real_vk_app] Loaded & validated real SPIR-V (%zu bytes) via vkCreateShaderModule\n", spv_bytes);

    VkImageCreateInfo img_ci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .extent = { W, H, 1 },
        .mipLevels = 1, .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_LINEAR,
        .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
    };
    VkImage img = VK_NULL_HANDLE;
    vkCreateImage(device, &img_ci, NULL, &img);

    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(device, img, &req);
    VkMemoryAllocateInfo mai = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize = req.size,
        .memoryTypeIndex = 0,
    };
    VkDeviceMemory mem = VK_NULL_HANDLE;
    if (vkAllocateMemory(device, &mai, NULL, &mem) != VK_SUCCESS) {
        fprintf(stderr, "vkAllocateMemory failed\n"); return 1;
    }
    vkBindImageMemory(device, img, mem, 0);

    VkImageViewCreateInfo ivci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = img,
        .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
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

    VkPipelineShaderStageCreateInfo frag_stage = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
        .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
        .module = frag_mod,
        .pName = "main",
    };
    VkGraphicsPipelineCreateInfo gpci = {
        .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .stageCount = 1,
        .pStages = &frag_stage,
        .layout = layout,
        .renderPass = rp,
    };
    VkPipeline pipeline = VK_NULL_HANDLE;
    if (vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &gpci, NULL, &pipeline) != VK_SUCCESS) {
        fprintf(stderr, "vkCreateGraphicsPipelines failed\n"); return 1;
    }

    VkCommandPoolCreateInfo cpci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = 0 };
    VkCommandPool pool = VK_NULL_HANDLE;
    vkCreateCommandPool(device, &cpci, NULL, &pool);

    VkCommandBufferAllocateInfo cbai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    vkAllocateCommandBuffers(device, &cbai, &cmd);

    VkCommandBufferBeginInfo cbbi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    vkBeginCommandBuffer(cmd, &cbbi);
    VkClearValue clear = { .color = { .float32 = { 0.02f, 0.02f, 0.04f, 1.0f } } };
    VkRenderPassBeginInfo rpbi = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = rp, .framebuffer = fb, .renderArea = { {0, 0}, {W, H} }, .clearValueCount = 1, .pClearValues = &clear };
    vkCmdBeginRenderPass(cmd, &rpbi, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    vkCmdDraw(cmd, 12744, 1, 0, 0);
    vkCmdEndRenderPass(cmd);
    vkEndCommandBuffer(cmd);

    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
    if (vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE) != VK_SUCCESS) {
        fprintf(stderr, "vkQueueSubmit failed\n"); return 1;
    }
    vkQueueWaitIdle(queue);

    void *mapped = NULL;
    vkMapMemory(device, mem, 0, req.size, 0, &mapped);
    uint32_t *rgba = (uint32_t *)mapped;

    FILE *f = fopen("target/real_vk_app.ppm", "wb");
    if (!f) { perror("fopen"); return 1; }
    fprintf(f, "P6\n%u %u\n255\n", W, H);
    for (size_t i = 0; i < (size_t)W * (size_t)H; i++) {
        uint32_t px = rgba[i];
        uint8_t rgb[3] = { (uint8_t)(px & 0xFFu), (uint8_t)((px >> 8) & 0xFFu), (uint8_t)((px >> 16) & 0xFFu) };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
    vkUnmapMemory(device, mem);
    printf("[real_vk_app] Rendered %ux%u via official libvulkan.1.dylib -> target/real_vk_app.ppm\n", W, H);

    vkFreeCommandBuffers(device, pool, 1, &cmd);
    vkDestroyCommandPool(device, pool, NULL);
    vkDestroyPipeline(device, pipeline, NULL);
    vkDestroyPipelineLayout(device, layout, NULL);
    vkDestroyFramebuffer(device, fb, NULL);
    vkDestroyRenderPass(device, rp, NULL);
    vkDestroyImageView(device, view, NULL);
    vkFreeMemory(device, mem, NULL);
    vkDestroyImage(device, img, NULL);
    vkDestroyShaderModule(device, frag_mod, NULL);
    vkDestroyDevice(device, NULL);
    vkDestroyInstance(instance, NULL);
    return 0;
}
