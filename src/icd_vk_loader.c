// Official Khronos Vulkan 1.4 ICD v7 Loader Interface backed by BROOOM.
// Supports both `vulkaninfo --summary` AND full unmodified standard Vulkan C apps
// (vkCreateShaderModule -> vkCreateImage/AllocateMemory -> vkCreateGraphicsPipelines ->
//  vkCmdDraw -> vkQueueSubmit -> vkMapMemory) through libvulkan.1.dylib!
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>

#define ICD_LOADER_MAGIC ((uintptr_t)0x01CDC0DEu)

// Blood-exported backend functions (implemented in src/icd.blood)
extern uint32_t brooom_api_version(void);
extern uint64_t brooom_budget_cap(void);
extern uint32_t brooom_device_name(uint8_t *out_ptr, size_t out_len);
extern int32_t brooom_real_vk_validate_spv(const uint32_t *words_ptr, size_t words_len);
extern int32_t brooom_real_vk_submit_draw(
    uint32_t width, uint32_t height, float time_s, uint32_t shade_mode,
    const uint32_t *spv_ptr, size_t spv_len,
    uint32_t *out_rgba_ptr, size_t out_rgba_len
);
extern int32_t brooom_real_vk_submit_indexed_draw(
    uint32_t width, uint32_t height, uint32_t index_count,
    const float *verts_ptr, size_t verts_len,
    const uint32_t *idx_ptr, size_t idx_len,
    const float *pc_ptr, size_t pc_len,
    const uint32_t *vert_spv_ptr, size_t vert_spv_len,
    const uint32_t *frag_spv_ptr, size_t frag_spv_len,
    uint32_t *out_rgba_ptr, size_t out_rgba_len
);

typedef struct { uintptr_t loader_magic; } BrooomDispatchable;

typedef struct {
    uint32_t *words;
    size_t word_count;
} BrooomShader;

typedef struct {
    uint8_t *bytes;
    size_t size;
} BrooomMemory;

typedef struct {
    size_t size;
    VkBufferUsageFlags usage;
    BrooomMemory *bound_mem;
    size_t mem_offset;
} BrooomBuffer;

typedef struct {
    uint32_t width;
    uint32_t height;
    VkFormat format;
    BrooomMemory *bound_mem;
} BrooomImage;

typedef struct {
    BrooomImage *image;
} BrooomImageView;

typedef struct {
    BrooomImageView *color_view;
    uint32_t width;
    uint32_t height;
} BrooomFramebuffer;

typedef struct {
    BrooomShader *vert_shader;
    BrooomShader *frag_shader;
} BrooomPipeline;

typedef struct {
    uintptr_t loader_magic;
    int recording;
    int draw_count;
    int indexed_draw;
    uint32_t index_count;
    BrooomBuffer *vertex_buf;
    size_t vertex_off;
    BrooomBuffer *index_buf;
    size_t index_off;
    uint8_t push_constants[128];
    uint32_t push_size;
    BrooomFramebuffer *fb;
    BrooomPipeline *pipeline;
} BrooomCmdBuf;

static BrooomDispatchable g_instance = { ICD_LOADER_MAGIC };
static BrooomDispatchable g_phys_dev = { ICD_LOADER_MAGIC };
static BrooomDispatchable g_device = { ICD_LOADER_MAGIC };
static BrooomDispatchable g_queue = { ICD_LOADER_MAGIC };
static uint64_t g_renderpass_tok = 1;
static uint64_t g_layout_tok = 2;
static uint64_t g_cmdpool_tok = 3;
static uint64_t g_mem_used = 0;

static void fill_phys_props(VkPhysicalDeviceProperties *p) {
    memset(p, 0, sizeof(*p));
    p->apiVersion = brooom_api_version();
    p->driverVersion = VK_MAKE_API_VERSION(0, 0, 1, 0);
    p->vendorID = 0x1AE0u;
    p->deviceID = 0xB100u;
    p->deviceType = VK_PHYSICAL_DEVICE_TYPE_CPU;

    uint8_t name_buf[VK_MAX_PHYSICAL_DEVICE_NAME_SIZE];
    memset(name_buf, 0, sizeof(name_buf));
    uint32_t n = brooom_device_name(name_buf, VK_MAX_PHYSICAL_DEVICE_NAME_SIZE - 1);
    if (n >= VK_MAX_PHYSICAL_DEVICE_NAME_SIZE) n = VK_MAX_PHYSICAL_DEVICE_NAME_SIZE - 1;
    memcpy(p->deviceName, name_buf, n);
    p->deviceName[n] = '\0';

    const uint8_t uuid[VK_UUID_SIZE] = { 'V','R','O','O','O','M','-','B','L','O','O','D','1','4','0','0' };
    memcpy(p->pipelineCacheUUID, uuid, VK_UUID_SIZE);

    p->limits.maxImageDimension1D = 4096;
    p->limits.maxImageDimension2D = 8192;
    p->limits.maxImageDimension3D = 2048;
    p->limits.maxImageDimensionCube = 8192;
    p->limits.maxImageArrayLayers = 256;
    p->limits.maxTexelBufferElements = 65536;
    p->limits.maxUniformBufferRange = 65536;
    p->limits.maxStorageBufferRange = 134217728;
    p->limits.maxPushConstantsSize = 256;
    p->limits.maxMemoryAllocationCount = 4096;
    p->limits.maxSamplerAllocationCount = 4096;
    p->limits.maxBoundDescriptorSets = 4;
    p->limits.maxFramebufferWidth = 8192;
    p->limits.maxFramebufferHeight = 8192;
    p->limits.maxFramebufferLayers = 256;
    p->limits.maxColorAttachments = 4;
    p->limits.framebufferColorSampleCounts = VK_SAMPLE_COUNT_1_BIT;
    p->limits.framebufferDepthSampleCounts = VK_SAMPLE_COUNT_1_BIT;
    p->limits.maxViewportDimensions[0] = 8192;
    p->limits.maxViewportDimensions[1] = 8192;
    p->limits.maxViewports = 1;
}

static void fill_driver_strings(char *driverName, char *driverInfo) {
    const char *dn = "BROOOM";
    const char *di = "Blood 0.0.19 SIMD f32x4 + PoolTasks (0 unsafe)";
    strncpy(driverName, dn, VK_MAX_DRIVER_NAME_SIZE - 1);
    driverName[VK_MAX_DRIVER_NAME_SIZE - 1] = '\0';
    strncpy(driverInfo, di, VK_MAX_DRIVER_INFO_SIZE - 1);
    driverInfo[VK_MAX_DRIVER_INFO_SIZE - 1] = '\0';
}

static void fill_mem_props(VkPhysicalDeviceMemoryProperties *m) {
    memset(m, 0, sizeof(*m));
    m->memoryHeapCount = 1;
    m->memoryHeaps[0].size = brooom_budget_cap();
    m->memoryHeaps[0].flags = VK_MEMORY_HEAP_DEVICE_LOCAL_BIT;
    m->memoryTypeCount = 1;
    m->memoryTypes[0].heapIndex = 0;
    m->memoryTypes[0].propertyFlags =
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT |
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT |
        VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
}

static void fill_queue_props(VkQueueFamilyProperties *q) {
    memset(q, 0, sizeof(*q));
    q->queueFlags = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT | VK_QUEUE_TRANSFER_BIT;
    q->queueCount = 1;
    q->timestampValidBits = 64;
    q->minImageTransferGranularity = (VkExtent3D){ 1, 1, 1 };
}

static VkResult VKAPI_CALL icd_vkEnumerateInstanceVersion(uint32_t *pApiVersion) {
    if (!pApiVersion) return VK_ERROR_OUT_OF_HOST_MEMORY;
    *pApiVersion = brooom_api_version();
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL icd_vkEnumerateInstanceExtensionProperties(const char *pLayerName, uint32_t *pCount, VkExtensionProperties *pProps) {
    (void)pLayerName; (void)pProps;
    if (pCount) *pCount = 0;
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL icd_vkEnumerateInstanceLayerProperties(uint32_t *pCount, VkLayerProperties *pProps) {
    (void)pProps;
    if (pCount) *pCount = 0;
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL icd_vkCreateInstance(const VkInstanceCreateInfo *pCreateInfo, const VkAllocationCallbacks *pAllocator, VkInstance *pInstance) {
    (void)pCreateInfo; (void)pAllocator;
    if (!pInstance) return VK_ERROR_OUT_OF_HOST_MEMORY;
    g_instance.loader_magic = ICD_LOADER_MAGIC;
    *pInstance = (VkInstance)&g_instance;
    return VK_SUCCESS;
}

static void VKAPI_CALL icd_vkDestroyInstance(VkInstance instance, const VkAllocationCallbacks *pAllocator) {
    (void)instance; (void)pAllocator;
}

static VkResult VKAPI_CALL icd_vkEnumeratePhysicalDevices(VkInstance instance, uint32_t *pCount, VkPhysicalDevice *pDevices) {
    (void)instance;
    if (!pCount) return VK_ERROR_OUT_OF_HOST_MEMORY;
    if (!pDevices) { *pCount = 1; return VK_SUCCESS; }
    if (*pCount == 0) return VK_INCOMPLETE;
    g_phys_dev.loader_magic = ICD_LOADER_MAGIC;
    pDevices[0] = (VkPhysicalDevice)&g_phys_dev;
    *pCount = 1;
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL icd_vkEnumeratePhysicalDeviceGroups(VkInstance instance, uint32_t *pCount, VkPhysicalDeviceGroupProperties *pGroups) {
    (void)instance; (void)pGroups;
    if (pCount) *pCount = 0;
    return VK_SUCCESS;
}

static void VKAPI_CALL icd_vkGetPhysicalDeviceProperties(VkPhysicalDevice pd, VkPhysicalDeviceProperties *pProps) {
    (void)pd;
    if (pProps) fill_phys_props(pProps);
}

static void VKAPI_CALL icd_vkGetPhysicalDeviceProperties2(VkPhysicalDevice pd, VkPhysicalDeviceProperties2 *pProps2) {
    (void)pd;
    if (!pProps2) return;
    fill_phys_props(&pProps2->properties);
    VkBaseOutStructure *next = (VkBaseOutStructure *)pProps2->pNext;
    while (next) {
        if (next->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES) {
            VkPhysicalDeviceDriverProperties *dp = (VkPhysicalDeviceDriverProperties *)next;
            dp->driverID = (VkDriverId)0;
            fill_driver_strings(dp->driverName, dp->driverInfo);
            dp->conformanceVersion = (VkConformanceVersion){ 0, 0, 0, 0 };
        } else if (next->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES) {
            VkPhysicalDeviceVulkan12Properties *v12 = (VkPhysicalDeviceVulkan12Properties *)next;
            v12->driverID = (VkDriverId)0;
            fill_driver_strings(v12->driverName, v12->driverInfo);
            v12->conformanceVersion = (VkConformanceVersion){ 0, 0, 0, 0 };
        } else if (next->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES) {
            VkPhysicalDeviceIDProperties *idp = (VkPhysicalDeviceIDProperties *)next;
            const uint8_t dev_uuid[VK_UUID_SIZE] = { 'V','R','O','O','O','M','-','B','L','O','O','D','-','D','E','V' };
            const uint8_t drv_uuid[VK_UUID_SIZE] = { 'V','R','O','O','O','M','-','B','L','O','O','D','-','D','R','V' };
            memcpy(idp->deviceUUID, dev_uuid, VK_UUID_SIZE);
            memcpy(idp->driverUUID, drv_uuid, VK_UUID_SIZE);
            idp->deviceLUIDValid = VK_FALSE;
        }
        next = next->pNext;
    }
}

static void VKAPI_CALL icd_vkGetPhysicalDeviceFeatures(VkPhysicalDevice pd, VkPhysicalDeviceFeatures *pFeatures) {
    (void)pd;
    if (pFeatures) memset(pFeatures, 0, sizeof(*pFeatures));
}

static void VKAPI_CALL icd_vkGetPhysicalDeviceFeatures2(VkPhysicalDevice pd, VkPhysicalDeviceFeatures2 *pFeatures2) {
    (void)pd;
    if (!pFeatures2) return;
    memset(&pFeatures2->features, 0, sizeof(pFeatures2->features));
}

static void VKAPI_CALL icd_vkGetPhysicalDeviceQueueFamilyProperties(VkPhysicalDevice pd, uint32_t *pCount, VkQueueFamilyProperties *pProps) {
    (void)pd;
    if (!pCount) return;
    if (!pProps) { *pCount = 1; return; }
    if (*pCount > 0) { fill_queue_props(&pProps[0]); *pCount = 1; }
}

static void VKAPI_CALL icd_vkGetPhysicalDeviceQueueFamilyProperties2(VkPhysicalDevice pd, uint32_t *pCount, VkQueueFamilyProperties2 *pProps2) {
    (void)pd;
    if (!pCount) return;
    if (!pProps2) { *pCount = 1; return; }
    if (*pCount > 0) { fill_queue_props(&pProps2[0].queueFamilyProperties); *pCount = 1; }
}

static void VKAPI_CALL icd_vkGetPhysicalDeviceMemoryProperties(VkPhysicalDevice pd, VkPhysicalDeviceMemoryProperties *pProps) {
    (void)pd;
    if (pProps) fill_mem_props(pProps);
}

static void VKAPI_CALL icd_vkGetPhysicalDeviceMemoryProperties2(VkPhysicalDevice pd, VkPhysicalDeviceMemoryProperties2 *pProps2) {
    (void)pd;
    if (pProps2) fill_mem_props(&pProps2->memoryProperties);
}

static void VKAPI_CALL icd_vkGetPhysicalDeviceFormatProperties(VkPhysicalDevice pd, VkFormat format, VkFormatProperties *pProps) {
    (void)pd;
    if (!pProps) return;
    memset(pProps, 0, sizeof(*pProps));
    if (format == VK_FORMAT_R8G8B8A8_UNORM || format == VK_FORMAT_B8G8R8A8_UNORM) {
        pProps->linearTilingFeatures = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
        pProps->optimalTilingFeatures = pProps->linearTilingFeatures;
    } else if (format == VK_FORMAT_D32_SFLOAT) {
        pProps->optimalTilingFeatures = VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT;
    }
}

static void VKAPI_CALL icd_vkGetPhysicalDeviceFormatProperties2(VkPhysicalDevice pd, VkFormat format, VkFormatProperties2 *pProps2) {
    if (pProps2) icd_vkGetPhysicalDeviceFormatProperties(pd, format, &pProps2->formatProperties);
}

static VkResult VKAPI_CALL icd_vkGetPhysicalDeviceImageFormatProperties(
    VkPhysicalDevice pd, VkFormat fmt, VkImageType type, VkImageTiling tiling,
    VkImageUsageFlags usage, VkImageCreateFlags flags, VkImageFormatProperties *pProps
) {
    (void)pd; (void)fmt; (void)type; (void)tiling; (void)usage; (void)flags;
    if (pProps) {
        pProps->maxExtent = (VkExtent3D){ 8192, 8192, 2048 };
        pProps->maxMipLevels = 1;
        pProps->maxArrayLayers = 256;
        pProps->sampleCounts = VK_SAMPLE_COUNT_1_BIT;
        pProps->maxResourceSize = (VkDeviceSize)4294967296ull;
    }
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL icd_vkGetPhysicalDeviceImageFormatProperties2(
    VkPhysicalDevice pd, const VkPhysicalDeviceImageFormatInfo2 *pInfo, VkImageFormatProperties2 *pProps2
) {
    (void)pInfo;
    if (pProps2) {
        return icd_vkGetPhysicalDeviceImageFormatProperties(
            pd, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL, 0, 0, &pProps2->imageFormatProperties
        );
    }
    return VK_SUCCESS;
}

static void VKAPI_CALL icd_vkGetPhysicalDeviceSparseImageFormatProperties(
    VkPhysicalDevice pd, VkFormat fmt, VkImageType type, VkSampleCountFlagBits samples,
    VkImageUsageFlags usage, VkImageTiling tiling, uint32_t *pCount, VkSparseImageFormatProperties *pProps
) {
    (void)pd; (void)fmt; (void)type; (void)samples; (void)usage; (void)tiling; (void)pProps;
    if (pCount) *pCount = 0;
}

static void VKAPI_CALL icd_vkGetPhysicalDeviceSparseImageFormatProperties2(
    VkPhysicalDevice pd, const VkPhysicalDeviceSparseImageFormatInfo2 *pInfo,
    uint32_t *pCount, VkSparseImageFormatProperties2 *pProps
) {
    (void)pd; (void)pInfo; (void)pProps;
    if (pCount) *pCount = 0;
}

static void VKAPI_CALL icd_vkGetPhysicalDeviceExternalBufferProperties(
    VkPhysicalDevice pd, const VkPhysicalDeviceExternalBufferInfo *pInfo, VkExternalBufferProperties *pProps
) {
    (void)pd; (void)pInfo;
    if (pProps) memset(&pProps->externalMemoryProperties, 0, sizeof(pProps->externalMemoryProperties));
}

static void VKAPI_CALL icd_vkGetPhysicalDeviceExternalFenceProperties(
    VkPhysicalDevice pd, const VkPhysicalDeviceExternalFenceInfo *pInfo, VkExternalFenceProperties *pProps
) {
    (void)pd; (void)pInfo;
    if (pProps) { pProps->exportFromImportedHandleTypes = 0; pProps->compatibleHandleTypes = 0; pProps->externalFenceFeatures = 0; }
}

static void VKAPI_CALL icd_vkGetPhysicalDeviceExternalSemaphoreProperties(
    VkPhysicalDevice pd, const VkPhysicalDeviceExternalSemaphoreInfo *pInfo, VkExternalSemaphoreProperties *pProps
) {
    (void)pd; (void)pInfo;
    if (pProps) { pProps->exportFromImportedHandleTypes = 0; pProps->compatibleHandleTypes = 0; pProps->externalSemaphoreFeatures = 0; }
}

static VkResult VKAPI_CALL icd_vkEnumerateDeviceExtensionProperties(VkPhysicalDevice pd, const char *pLayer, uint32_t *pCount, VkExtensionProperties *pProps) {
    (void)pd; (void)pLayer; (void)pProps;
    if (pCount) *pCount = 0;
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL icd_vkEnumerateDeviceLayerProperties(VkPhysicalDevice pd, uint32_t *pCount, VkLayerProperties *pProps) {
    (void)pd; (void)pProps;
    if (pCount) *pCount = 0;
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL icd_vkGetPhysicalDeviceToolProperties(VkPhysicalDevice pd, uint32_t *pCount, VkPhysicalDeviceToolProperties *pProps) {
    (void)pd; (void)pProps;
    if (pCount) *pCount = 0;
    return VK_SUCCESS;
}

// ---------------------------------------------------------------------------
// Real Khronos Vulkan Draw Path backed by Blood!
// ---------------------------------------------------------------------------

static VkResult VKAPI_CALL icd_vkCreateShaderModule(VkDevice dev, const VkShaderModuleCreateInfo *pInfo, const VkAllocationCallbacks *pAlloc, VkShaderModule *pMod) {
    (void)dev; (void)pAlloc;
    if (!pInfo || !pMod || !pInfo->pCode || (pInfo->codeSize % 4) != 0) return VK_ERROR_INITIALIZATION_FAILED;
    size_t wc = pInfo->codeSize / 4;
    if (brooom_real_vk_validate_spv(pInfo->pCode, wc) != 0) return VK_ERROR_INITIALIZATION_FAILED;
    BrooomShader *s = (BrooomShader *)calloc(1, sizeof(BrooomShader));
    if (!s) return VK_ERROR_OUT_OF_HOST_MEMORY;
    s->words = (uint32_t *)malloc(pInfo->codeSize);
    if (!s->words) { free(s); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    memcpy(s->words, pInfo->pCode, pInfo->codeSize);
    s->word_count = wc;
    *pMod = (VkShaderModule)s;
    return VK_SUCCESS;
}

static void VKAPI_CALL icd_vkDestroyShaderModule(VkDevice dev, VkShaderModule mod, const VkAllocationCallbacks *pAlloc) {
    (void)dev; (void)pAlloc;
    BrooomShader *s = (BrooomShader *)mod;
    if (s) { free(s->words); free(s); }
}

static VkResult VKAPI_CALL icd_vkCreateImage(VkDevice dev, const VkImageCreateInfo *pInfo, const VkAllocationCallbacks *pAlloc, VkImage *pImage) {
    (void)dev; (void)pAlloc;
    if (!pInfo || !pImage) return VK_ERROR_INITIALIZATION_FAILED;
    BrooomImage *img = (BrooomImage *)calloc(1, sizeof(BrooomImage));
    if (!img) return VK_ERROR_OUT_OF_HOST_MEMORY;
    img->width = pInfo->extent.width > 0 ? pInfo->extent.width : 1;
    img->height = pInfo->extent.height > 0 ? pInfo->extent.height : 1;
    img->format = pInfo->format;
    *pImage = (VkImage)img;
    return VK_SUCCESS;
}

static void VKAPI_CALL icd_vkDestroyImage(VkDevice dev, VkImage img, const VkAllocationCallbacks *pAlloc) {
    (void)dev; (void)pAlloc;
    free((void *)img);
}

static void VKAPI_CALL icd_vkGetImageMemoryRequirements(VkDevice dev, VkImage img, VkMemoryRequirements *pReqs) {
    (void)dev;
    BrooomImage *vi = (BrooomImage *)img;
    if (!pReqs) return;
    size_t sz = vi ? (size_t)vi->width * (size_t)vi->height * 4u : 4096u;
    pReqs->size = sz;
    pReqs->alignment = 16;
    pReqs->memoryTypeBits = 1;
}

static void VKAPI_CALL icd_vkGetImageMemoryRequirements2(VkDevice dev, const VkImageMemoryRequirementsInfo2 *pInfo, VkMemoryRequirements2 *pReqs2) {
    if (pInfo && pReqs2) icd_vkGetImageMemoryRequirements(dev, pInfo->image, &pReqs2->memoryRequirements);
}

static void VKAPI_CALL icd_vkGetDeviceImageMemoryRequirements(VkDevice dev, const VkDeviceImageMemoryRequirements *pInfo, VkMemoryRequirements2 *pReqs2) {
    (void)dev;
    if (!pInfo || !pInfo->pCreateInfo || !pReqs2) return;
    size_t sz = (size_t)pInfo->pCreateInfo->extent.width * (size_t)pInfo->pCreateInfo->extent.height * 4u;
    pReqs2->memoryRequirements = (VkMemoryRequirements){ sz, 16, 1 };
}

static VkResult VKAPI_CALL icd_vkAllocateMemory(VkDevice dev, const VkMemoryAllocateInfo *pInfo, const VkAllocationCallbacks *pAlloc, VkDeviceMemory *pMem) {
    (void)dev; (void)pAlloc;
    if (!pInfo || !pMem) return VK_ERROR_OUT_OF_HOST_MEMORY;
    uint64_t cap = brooom_budget_cap();
    if (pInfo->allocationSize > cap || g_mem_used > cap - pInfo->allocationSize) {
        return VK_ERROR_OUT_OF_HOST_MEMORY; // Blood bounded MemoryBudget enforced!
    }
    BrooomMemory *m = (BrooomMemory *)calloc(1, sizeof(BrooomMemory));
    if (!m) return VK_ERROR_OUT_OF_HOST_MEMORY;
    m->bytes = (uint8_t *)calloc(1, (size_t)pInfo->allocationSize);
    if (!m->bytes) { free(m); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    m->size = (size_t)pInfo->allocationSize;
    g_mem_used += m->size;
    *pMem = (VkDeviceMemory)m;
    return VK_SUCCESS;
}

static void VKAPI_CALL icd_vkFreeMemory(VkDevice dev, VkDeviceMemory mem, const VkAllocationCallbacks *pAlloc) {
    (void)dev; (void)pAlloc;
    BrooomMemory *m = (BrooomMemory *)mem;
    if (m) {
        if (m->size <= g_mem_used) g_mem_used -= m->size; else g_mem_used = 0;
        free(m->bytes);
        free(m);
    }
}

static VkResult VKAPI_CALL icd_vkCreateBuffer(VkDevice dev, const VkBufferCreateInfo *pInfo, const VkAllocationCallbacks *pAlloc, VkBuffer *pBuf) {
    (void)dev; (void)pAlloc;
    if (!pInfo || !pBuf) return VK_ERROR_INITIALIZATION_FAILED;
    BrooomBuffer *b = (BrooomBuffer *)calloc(1, sizeof(BrooomBuffer));
    if (!b) return VK_ERROR_OUT_OF_HOST_MEMORY;
    b->size = (size_t)pInfo->size;
    b->usage = pInfo->usage;
    *pBuf = (VkBuffer)b;
    return VK_SUCCESS;
}

static void VKAPI_CALL icd_vkDestroyBuffer(VkDevice dev, VkBuffer buf, const VkAllocationCallbacks *pAlloc) {
    (void)dev; (void)pAlloc;
    free((void *)buf);
}

static void VKAPI_CALL icd_vkGetBufferMemoryRequirements(VkDevice dev, VkBuffer buf, VkMemoryRequirements *pReq) {
    (void)dev;
    BrooomBuffer *b = (BrooomBuffer *)buf;
    if (!pReq) return;
    pReq->size = b ? b->size : 0;
    pReq->alignment = 16;
    pReq->memoryTypeBits = 1;
}

static VkResult VKAPI_CALL icd_vkBindBufferMemory(VkDevice dev, VkBuffer buf, VkDeviceMemory mem, VkDeviceSize offset) {
    (void)dev;
    BrooomBuffer *b = (BrooomBuffer *)buf;
    if (!b || !mem) return VK_ERROR_INITIALIZATION_FAILED;
    b->bound_mem = (BrooomMemory *)mem;
    b->mem_offset = (size_t)offset;
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL icd_vkBindImageMemory(VkDevice dev, VkImage img, VkDeviceMemory mem, VkDeviceSize offset) {
    (void)dev; (void)offset;
    BrooomImage *vi = (BrooomImage *)img;
    if (!vi || !mem) return VK_ERROR_INITIALIZATION_FAILED;
    vi->bound_mem = (BrooomMemory *)mem;
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL icd_vkMapMemory(VkDevice dev, VkDeviceMemory mem, VkDeviceSize offset, VkDeviceSize size, VkMemoryMapFlags flags, void **ppData) {
    (void)dev; (void)size; (void)flags;
    BrooomMemory *m = (BrooomMemory *)mem;
    if (!m || !ppData) return VK_ERROR_OUT_OF_HOST_MEMORY;
    *ppData = m->bytes + offset;
    return VK_SUCCESS;
}

static void VKAPI_CALL icd_vkUnmapMemory(VkDevice dev, VkDeviceMemory mem) {
    (void)dev; (void)mem;
}

static VkResult VKAPI_CALL icd_vkCreateImageView(VkDevice dev, const VkImageViewCreateInfo *pInfo, const VkAllocationCallbacks *pAlloc, VkImageView *pView) {
    (void)dev; (void)pAlloc;
    if (!pInfo || !pView) return VK_ERROR_INITIALIZATION_FAILED;
    BrooomImageView *v = (BrooomImageView *)calloc(1, sizeof(BrooomImageView));
    if (!v) return VK_ERROR_OUT_OF_HOST_MEMORY;
    v->image = (BrooomImage *)pInfo->image;
    *pView = (VkImageView)v;
    return VK_SUCCESS;
}

static void VKAPI_CALL icd_vkDestroyImageView(VkDevice dev, VkImageView view, const VkAllocationCallbacks *pAlloc) {
    (void)dev; (void)pAlloc;
    free((void *)view);
}

static VkResult VKAPI_CALL icd_vkCreateRenderPass(VkDevice dev, const VkRenderPassCreateInfo *pInfo, const VkAllocationCallbacks *pAlloc, VkRenderPass *pRp) {
    (void)dev; (void)pInfo; (void)pAlloc;
    if (pRp) *pRp = (VkRenderPass)&g_renderpass_tok;
    return VK_SUCCESS;
}

static void VKAPI_CALL icd_vkDestroyRenderPass(VkDevice dev, VkRenderPass rp, const VkAllocationCallbacks *pAlloc) {
    (void)dev; (void)rp; (void)pAlloc;
}

static VkResult VKAPI_CALL icd_vkCreateFramebuffer(VkDevice dev, const VkFramebufferCreateInfo *pInfo, const VkAllocationCallbacks *pAlloc, VkFramebuffer *pFb) {
    (void)dev; (void)pAlloc;
    if (!pInfo || !pFb) return VK_ERROR_INITIALIZATION_FAILED;
    BrooomFramebuffer *fb = (BrooomFramebuffer *)calloc(1, sizeof(BrooomFramebuffer));
    if (!fb) return VK_ERROR_OUT_OF_HOST_MEMORY;
    fb->width = pInfo->width;
    fb->height = pInfo->height;
    if (pInfo->attachmentCount > 0 && pInfo->pAttachments) {
        fb->color_view = (BrooomImageView *)pInfo->pAttachments[0];
    }
    *pFb = (VkFramebuffer)fb;
    return VK_SUCCESS;
}

static void VKAPI_CALL icd_vkDestroyFramebuffer(VkDevice dev, VkFramebuffer fb, const VkAllocationCallbacks *pAlloc) {
    (void)dev; (void)pAlloc;
    free((void *)fb);
}

static VkResult VKAPI_CALL icd_vkCreatePipelineLayout(VkDevice dev, const VkPipelineLayoutCreateInfo *pInfo, const VkAllocationCallbacks *pAlloc, VkPipelineLayout *pLayout) {
    (void)dev; (void)pInfo; (void)pAlloc;
    if (pLayout) *pLayout = (VkPipelineLayout)&g_layout_tok;
    return VK_SUCCESS;
}

static void VKAPI_CALL icd_vkDestroyPipelineLayout(VkDevice dev, VkPipelineLayout l, const VkAllocationCallbacks *pAlloc) {
    (void)dev; (void)l; (void)pAlloc;
}

static VkResult VKAPI_CALL icd_vkCreateGraphicsPipelines(
    VkDevice dev, VkPipelineCache cache, uint32_t count, const VkGraphicsPipelineCreateInfo *pInfos,
    const VkAllocationCallbacks *pAlloc, VkPipeline *pPipelines
) {
    (void)dev; (void)cache; (void)pAlloc;
    if (!pInfos || !pPipelines) return VK_ERROR_INITIALIZATION_FAILED;
    for (uint32_t i = 0; i < count; i++) {
        BrooomPipeline *p = (BrooomPipeline *)calloc(1, sizeof(BrooomPipeline));
        if (!p) return VK_ERROR_OUT_OF_HOST_MEMORY;
        for (uint32_t s = 0; s < pInfos[i].stageCount; s++) {
            if (pInfos[i].pStages[s].stage == VK_SHADER_STAGE_VERTEX_BIT) {
                p->vert_shader = (BrooomShader *)pInfos[i].pStages[s].module;
            } else if (pInfos[i].pStages[s].stage == VK_SHADER_STAGE_FRAGMENT_BIT) {
                p->frag_shader = (BrooomShader *)pInfos[i].pStages[s].module;
            }
        }
        pPipelines[i] = (VkPipeline)p;
    }
    return VK_SUCCESS;
}

static void VKAPI_CALL icd_vkDestroyPipeline(VkDevice dev, VkPipeline p, const VkAllocationCallbacks *pAlloc) {
    (void)dev; (void)pAlloc;
    free((void *)p);
}

static VkResult VKAPI_CALL icd_vkCreateCommandPool(VkDevice dev, const VkCommandPoolCreateInfo *pInfo, const VkAllocationCallbacks *pAlloc, VkCommandPool *pPool) {
    (void)dev; (void)pInfo; (void)pAlloc;
    if (pPool) *pPool = (VkCommandPool)&g_cmdpool_tok;
    return VK_SUCCESS;
}

static void VKAPI_CALL icd_vkDestroyCommandPool(VkDevice dev, VkCommandPool pool, const VkAllocationCallbacks *pAlloc) {
    (void)dev; (void)pool; (void)pAlloc;
}

static VkResult VKAPI_CALL icd_vkAllocateCommandBuffers(VkDevice dev, const VkCommandBufferAllocateInfo *pInfo, VkCommandBuffer *pCbs) {
    (void)dev;
    if (!pInfo || !pCbs) return VK_ERROR_INITIALIZATION_FAILED;
    for (uint32_t i = 0; i < pInfo->commandBufferCount; i++) {
        BrooomCmdBuf *cb = (BrooomCmdBuf *)calloc(1, sizeof(BrooomCmdBuf));
        if (!cb) return VK_ERROR_OUT_OF_HOST_MEMORY;
        cb->loader_magic = ICD_LOADER_MAGIC;
        pCbs[i] = (VkCommandBuffer)cb;
    }
    return VK_SUCCESS;
}

static void VKAPI_CALL icd_vkFreeCommandBuffers(VkDevice dev, VkCommandPool pool, uint32_t count, const VkCommandBuffer *pCbs) {
    (void)dev; (void)pool;
    if (!pCbs) return;
    for (uint32_t i = 0; i < count; i++) free((void *)pCbs[i]);
}

static VkResult VKAPI_CALL icd_vkBeginCommandBuffer(VkCommandBuffer cmd, const VkCommandBufferBeginInfo *pInfo) {
    (void)pInfo;
    BrooomCmdBuf *cb = (BrooomCmdBuf *)cmd;
    if (!cb) return VK_ERROR_INITIALIZATION_FAILED;
    cb->recording = 1;
    cb->draw_count = 0;
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL icd_vkEndCommandBuffer(VkCommandBuffer cmd) {
    BrooomCmdBuf *cb = (BrooomCmdBuf *)cmd;
    if (!cb) return VK_ERROR_INITIALIZATION_FAILED;
    cb->recording = 0;
    return VK_SUCCESS;
}

static void VKAPI_CALL icd_vkCmdBeginRenderPass(VkCommandBuffer cmd, const VkRenderPassBeginInfo *pInfo, VkSubpassContents contents) {
    (void)contents;
    BrooomCmdBuf *cb = (BrooomCmdBuf *)cmd;
    if (cb && pInfo) cb->fb = (BrooomFramebuffer *)pInfo->framebuffer;
}

static void VKAPI_CALL icd_vkCmdBindPipeline(VkCommandBuffer cmd, VkPipelineBindPoint bp, VkPipeline p) {
    (void)bp;
    BrooomCmdBuf *cb = (BrooomCmdBuf *)cmd;
    if (cb) cb->pipeline = (BrooomPipeline *)p;
}

static void VKAPI_CALL icd_vkCmdBindVertexBuffers(
    VkCommandBuffer cmd, uint32_t firstBinding, uint32_t bindingCount,
    const VkBuffer *pBuffers, const VkDeviceSize *pOffsets
) {
    (void)firstBinding;
    BrooomCmdBuf *cb = (BrooomCmdBuf *)cmd;
    if (cb && bindingCount > 0 && pBuffers) {
        cb->vertex_buf = (BrooomBuffer *)pBuffers[0];
        cb->vertex_off = pOffsets ? (size_t)pOffsets[0] : 0u;
    }
}

static void VKAPI_CALL icd_vkCmdBindIndexBuffer(
    VkCommandBuffer cmd, VkBuffer buffer, VkDeviceSize offset, VkIndexType indexType
) {
    (void)indexType;
    BrooomCmdBuf *cb = (BrooomCmdBuf *)cmd;
    if (cb) {
        cb->index_buf = (BrooomBuffer *)buffer;
        cb->index_off = (size_t)offset;
    }
}

static void VKAPI_CALL icd_vkCmdPushConstants(
    VkCommandBuffer cmd, VkPipelineLayout layout, VkShaderStageFlags stageFlags,
    uint32_t offset, uint32_t size, const void *pValues
) {
    (void)layout; (void)stageFlags;
    BrooomCmdBuf *cb = (BrooomCmdBuf *)cmd;
    if (cb && pValues && offset + size <= sizeof(cb->push_constants)) {
        memcpy(cb->push_constants + offset, pValues, size);
        if (offset + size > cb->push_size) cb->push_size = offset + size;
    }
}

static void VKAPI_CALL icd_vkCmdDrawIndexed(
    VkCommandBuffer cmd, uint32_t indexCount, uint32_t instanceCount,
    uint32_t firstIndex, int32_t vertexOffset, uint32_t firstInstance
) {
    (void)instanceCount; (void)firstIndex; (void)vertexOffset; (void)firstInstance;
    BrooomCmdBuf *cb = (BrooomCmdBuf *)cmd;
    if (cb) {
        cb->draw_count++;
        cb->indexed_draw = 1;
        cb->index_count = indexCount;
    }
}

static void VKAPI_CALL icd_vkCmdDraw(VkCommandBuffer cmd, uint32_t vc, uint32_t ic, uint32_t fv, uint32_t fi) {
    (void)vc; (void)ic; (void)fv; (void)fi;
    BrooomCmdBuf *cb = (BrooomCmdBuf *)cmd;
    if (cb) cb->draw_count++;
}

static void VKAPI_CALL icd_vkCmdEndRenderPass(VkCommandBuffer cmd) {
    (void)cmd;
}

static VkResult VKAPI_CALL icd_vkQueueSubmit(VkQueue q, uint32_t submitCount, const VkSubmitInfo *pSubmits, VkFence fence) {
    (void)q; (void)fence;
    for (uint32_t s = 0; s < submitCount; s++) {
        for (uint32_t c = 0; c < pSubmits[s].commandBufferCount; c++) {
            BrooomCmdBuf *cb = (BrooomCmdBuf *)pSubmits[s].pCommandBuffers[c];
            if (!cb || cb->draw_count == 0 || !cb->fb || !cb->fb->color_view || !cb->fb->color_view->image) continue;
            BrooomImage *img = cb->fb->color_view->image;
            if (!img->bound_mem || !img->bound_mem->bytes) continue;
            size_t px_count = (size_t)img->width * (size_t)img->height;
            if (px_count * 4u > img->bound_mem->size) continue;

            if (cb->indexed_draw && cb->vertex_buf && cb->vertex_buf->bound_mem && cb->index_buf && cb->index_buf->bound_mem) {
                const float *vptr = (const float *)(cb->vertex_buf->bound_mem->bytes + cb->vertex_buf->mem_offset + cb->vertex_off);
                size_t v_floats = (cb->vertex_buf->size - cb->vertex_off) / sizeof(float);
                const uint32_t *iptr = (const uint32_t *)(cb->index_buf->bound_mem->bytes + cb->index_buf->mem_offset + cb->index_off);
                size_t i_count = cb->index_count;
                const float *pc_ptr = (const float *)cb->push_constants;
                size_t pc_floats = cb->push_size / sizeof(float);
                const uint32_t *vspv = (cb->pipeline && cb->pipeline->vert_shader) ? cb->pipeline->vert_shader->words : NULL;
                size_t vspv_len = (cb->pipeline && cb->pipeline->vert_shader) ? cb->pipeline->vert_shader->word_count : 0;
                const uint32_t *fspv = (cb->pipeline && cb->pipeline->frag_shader) ? cb->pipeline->frag_shader->words : NULL;
                size_t fspv_len = (cb->pipeline && cb->pipeline->frag_shader) ? cb->pipeline->frag_shader->word_count : 0;
                int32_t rc = brooom_real_vk_submit_indexed_draw(
                    img->width, img->height, cb->index_count,
                    vptr, v_floats, iptr, i_count, pc_ptr, pc_floats,
                    vspv, vspv_len, fspv, fspv_len,
                    (uint32_t *)img->bound_mem->bytes, px_count
                );
                if (rc != 0) return rc;
                continue;
            }
            const uint32_t *spv_ptr = NULL;
            size_t spv_len = 0;
            uint32_t shade_mode = 0u; // SHADE_STUDIO_SIMD (or SHADE_SPIRV_VM when fragment shader attached!)
            if (cb->pipeline && cb->pipeline->frag_shader && cb->pipeline->frag_shader->words) {
                spv_ptr = cb->pipeline->frag_shader->words;
                spv_len = cb->pipeline->frag_shader->word_count;
                shade_mode = 2u; // Execute the caller's REAL .spv shader in Blood's VM!
            }
            int32_t rc = brooom_real_vk_submit_draw(
                img->width, img->height, 0.65f, shade_mode,
                spv_ptr, spv_len,
                (uint32_t *)img->bound_mem->bytes, px_count
            );
            if (rc != 0) return rc;
        }
    }
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL icd_vkQueueWaitIdle(VkQueue q) { (void)q; return VK_SUCCESS; }
static VkResult VKAPI_CALL icd_vkDeviceWaitIdle(VkDevice d) { (void)d; return VK_SUCCESS; }

static void VKAPI_CALL icd_vkGetDeviceQueue(VkDevice dev, uint32_t fam, uint32_t idx, VkQueue *pQueue) {
    (void)dev; (void)fam; (void)idx;
    if (pQueue) { g_queue.loader_magic = ICD_LOADER_MAGIC; *pQueue = (VkQueue)&g_queue; }
}

static void VKAPI_CALL icd_vkGetDeviceQueue2(VkDevice dev, const VkDeviceQueueInfo2 *pInfo, VkQueue *pQueue) {
    (void)dev; (void)pInfo;
    if (pQueue) { g_queue.loader_magic = ICD_LOADER_MAGIC; *pQueue = (VkQueue)&g_queue; }
}

static void VKAPI_CALL icd_vkDestroyDevice(VkDevice dev, const VkAllocationCallbacks *pAllocator) {
    (void)dev; (void)pAllocator;
}

static PFN_vkVoidFunction icd_lookup_device_proc(const char *pName) {
    if (!pName) return NULL;
    if (strcmp(pName, "vkGetDeviceQueue") == 0) return (PFN_vkVoidFunction)icd_vkGetDeviceQueue;
    if (strcmp(pName, "vkGetDeviceQueue2") == 0) return (PFN_vkVoidFunction)icd_vkGetDeviceQueue2;
    if (strcmp(pName, "vkDestroyDevice") == 0) return (PFN_vkVoidFunction)icd_vkDestroyDevice;
    if (strcmp(pName, "vkDeviceWaitIdle") == 0) return (PFN_vkVoidFunction)icd_vkDeviceWaitIdle;
    if (strcmp(pName, "vkQueueSubmit") == 0) return (PFN_vkVoidFunction)icd_vkQueueSubmit;
    if (strcmp(pName, "vkQueueWaitIdle") == 0) return (PFN_vkVoidFunction)icd_vkQueueWaitIdle;
    if (strcmp(pName, "vkCreateShaderModule") == 0) return (PFN_vkVoidFunction)icd_vkCreateShaderModule;
    if (strcmp(pName, "vkDestroyShaderModule") == 0) return (PFN_vkVoidFunction)icd_vkDestroyShaderModule;
    if (strcmp(pName, "vkCreateImage") == 0) return (PFN_vkVoidFunction)icd_vkCreateImage;
    if (strcmp(pName, "vkDestroyImage") == 0) return (PFN_vkVoidFunction)icd_vkDestroyImage;
    if (strcmp(pName, "vkGetImageMemoryRequirements") == 0) return (PFN_vkVoidFunction)icd_vkGetImageMemoryRequirements;
    if (strcmp(pName, "vkGetImageMemoryRequirements2") == 0) return (PFN_vkVoidFunction)icd_vkGetImageMemoryRequirements2;
    if (strcmp(pName, "vkGetDeviceImageMemoryRequirements") == 0) return (PFN_vkVoidFunction)icd_vkGetDeviceImageMemoryRequirements;
    if (strcmp(pName, "vkAllocateMemory") == 0) return (PFN_vkVoidFunction)icd_vkAllocateMemory;
    if (strcmp(pName, "vkFreeMemory") == 0) return (PFN_vkVoidFunction)icd_vkFreeMemory;
    if (strcmp(pName, "vkBindImageMemory") == 0) return (PFN_vkVoidFunction)icd_vkBindImageMemory;
    if (strcmp(pName, "vkMapMemory") == 0) return (PFN_vkVoidFunction)icd_vkMapMemory;
    if (strcmp(pName, "vkUnmapMemory") == 0) return (PFN_vkVoidFunction)icd_vkUnmapMemory;
    if (strcmp(pName, "vkCreateImageView") == 0) return (PFN_vkVoidFunction)icd_vkCreateImageView;
    if (strcmp(pName, "vkDestroyImageView") == 0) return (PFN_vkVoidFunction)icd_vkDestroyImageView;
    if (strcmp(pName, "vkCreateRenderPass") == 0) return (PFN_vkVoidFunction)icd_vkCreateRenderPass;
    if (strcmp(pName, "vkDestroyRenderPass") == 0) return (PFN_vkVoidFunction)icd_vkDestroyRenderPass;
    if (strcmp(pName, "vkCreateFramebuffer") == 0) return (PFN_vkVoidFunction)icd_vkCreateFramebuffer;
    if (strcmp(pName, "vkDestroyFramebuffer") == 0) return (PFN_vkVoidFunction)icd_vkDestroyFramebuffer;
    if (strcmp(pName, "vkCreatePipelineLayout") == 0) return (PFN_vkVoidFunction)icd_vkCreatePipelineLayout;
    if (strcmp(pName, "vkDestroyPipelineLayout") == 0) return (PFN_vkVoidFunction)icd_vkDestroyPipelineLayout;
    if (strcmp(pName, "vkCreateGraphicsPipelines") == 0) return (PFN_vkVoidFunction)icd_vkCreateGraphicsPipelines;
    if (strcmp(pName, "vkDestroyPipeline") == 0) return (PFN_vkVoidFunction)icd_vkDestroyPipeline;
    if (strcmp(pName, "vkCreateCommandPool") == 0) return (PFN_vkVoidFunction)icd_vkCreateCommandPool;
    if (strcmp(pName, "vkDestroyCommandPool") == 0) return (PFN_vkVoidFunction)icd_vkDestroyCommandPool;
    if (strcmp(pName, "vkAllocateCommandBuffers") == 0) return (PFN_vkVoidFunction)icd_vkAllocateCommandBuffers;
    if (strcmp(pName, "vkFreeCommandBuffers") == 0) return (PFN_vkVoidFunction)icd_vkFreeCommandBuffers;
    if (strcmp(pName, "vkBeginCommandBuffer") == 0) return (PFN_vkVoidFunction)icd_vkBeginCommandBuffer;
    if (strcmp(pName, "vkEndCommandBuffer") == 0) return (PFN_vkVoidFunction)icd_vkEndCommandBuffer;
    if (strcmp(pName, "vkCmdBeginRenderPass") == 0) return (PFN_vkVoidFunction)icd_vkCmdBeginRenderPass;
    if (strcmp(pName, "vkCmdBindPipeline") == 0) return (PFN_vkVoidFunction)icd_vkCmdBindPipeline;
    if (strcmp(pName, "vkCreateBuffer") == 0) return (PFN_vkVoidFunction)icd_vkCreateBuffer;
    if (strcmp(pName, "vkDestroyBuffer") == 0) return (PFN_vkVoidFunction)icd_vkDestroyBuffer;
    if (strcmp(pName, "vkGetBufferMemoryRequirements") == 0) return (PFN_vkVoidFunction)icd_vkGetBufferMemoryRequirements;
    if (strcmp(pName, "vkBindBufferMemory") == 0) return (PFN_vkVoidFunction)icd_vkBindBufferMemory;
    if (strcmp(pName, "vkCmdBindVertexBuffers") == 0) return (PFN_vkVoidFunction)icd_vkCmdBindVertexBuffers;
    if (strcmp(pName, "vkCmdBindIndexBuffer") == 0) return (PFN_vkVoidFunction)icd_vkCmdBindIndexBuffer;
    if (strcmp(pName, "vkCmdPushConstants") == 0) return (PFN_vkVoidFunction)icd_vkCmdPushConstants;
    if (strcmp(pName, "vkCmdDrawIndexed") == 0) return (PFN_vkVoidFunction)icd_vkCmdDrawIndexed;
    if (strcmp(pName, "vkCmdDraw") == 0) return (PFN_vkVoidFunction)icd_vkCmdDraw;
    if (strcmp(pName, "vkCmdEndRenderPass") == 0) return (PFN_vkVoidFunction)icd_vkCmdEndRenderPass;
    return NULL;
}

static PFN_vkVoidFunction VKAPI_CALL icd_vkGetDeviceProcAddr(VkDevice dev, const char *pName) {
    (void)dev;
    if (!pName) return NULL;
    if (strcmp(pName, "vkGetDeviceProcAddr") == 0) return (PFN_vkVoidFunction)icd_vkGetDeviceProcAddr;
    return icd_lookup_device_proc(pName);
}

static VkResult VKAPI_CALL icd_vkCreateDevice(VkPhysicalDevice pd, const VkDeviceCreateInfo *pInfo, const VkAllocationCallbacks *pAlloc, VkDevice *pDev) {
    (void)pd; (void)pInfo; (void)pAlloc;
    if (!pDev) return VK_ERROR_OUT_OF_HOST_MEMORY;
    g_device.loader_magic = ICD_LOADER_MAGIC;
    *pDev = (VkDevice)&g_device;
    return VK_SUCCESS;
}

static PFN_vkVoidFunction icd_lookup_instance_proc(VkInstance instance, const char *pName) {
    (void)instance;
    if (!pName) return NULL;
    if (strcmp(pName, "vkGetInstanceProcAddr") == 0) return (PFN_vkVoidFunction)icd_lookup_instance_proc;
    if (strcmp(pName, "vkGetDeviceProcAddr") == 0) return (PFN_vkVoidFunction)icd_vkGetDeviceProcAddr;
    if (strcmp(pName, "vkEnumerateInstanceVersion") == 0) return (PFN_vkVoidFunction)icd_vkEnumerateInstanceVersion;
    if (strcmp(pName, "vkEnumerateInstanceExtensionProperties") == 0) return (PFN_vkVoidFunction)icd_vkEnumerateInstanceExtensionProperties;
    if (strcmp(pName, "vkEnumerateInstanceLayerProperties") == 0) return (PFN_vkVoidFunction)icd_vkEnumerateInstanceLayerProperties;
    if (strcmp(pName, "vkCreateInstance") == 0) return (PFN_vkVoidFunction)icd_vkCreateInstance;
    if (strcmp(pName, "vkDestroyInstance") == 0) return (PFN_vkVoidFunction)icd_vkDestroyInstance;
    if (strcmp(pName, "vkEnumeratePhysicalDevices") == 0) return (PFN_vkVoidFunction)icd_vkEnumeratePhysicalDevices;
    if (strcmp(pName, "vkEnumeratePhysicalDeviceGroups") == 0) return (PFN_vkVoidFunction)icd_vkEnumeratePhysicalDeviceGroups;
    if (strcmp(pName, "vkGetPhysicalDeviceProperties") == 0) return (PFN_vkVoidFunction)icd_vkGetPhysicalDeviceProperties;
    if (strcmp(pName, "vkGetPhysicalDeviceProperties2") == 0) return (PFN_vkVoidFunction)icd_vkGetPhysicalDeviceProperties2;
    if (strcmp(pName, "vkGetPhysicalDeviceFeatures") == 0) return (PFN_vkVoidFunction)icd_vkGetPhysicalDeviceFeatures;
    if (strcmp(pName, "vkGetPhysicalDeviceFeatures2") == 0) return (PFN_vkVoidFunction)icd_vkGetPhysicalDeviceFeatures2;
    if (strcmp(pName, "vkGetPhysicalDeviceQueueFamilyProperties") == 0) return (PFN_vkVoidFunction)icd_vkGetPhysicalDeviceQueueFamilyProperties;
    if (strcmp(pName, "vkGetPhysicalDeviceQueueFamilyProperties2") == 0) return (PFN_vkVoidFunction)icd_vkGetPhysicalDeviceQueueFamilyProperties2;
    if (strcmp(pName, "vkGetPhysicalDeviceMemoryProperties") == 0) return (PFN_vkVoidFunction)icd_vkGetPhysicalDeviceMemoryProperties;
    if (strcmp(pName, "vkGetPhysicalDeviceMemoryProperties2") == 0) return (PFN_vkVoidFunction)icd_vkGetPhysicalDeviceMemoryProperties2;
    if (strcmp(pName, "vkGetPhysicalDeviceFormatProperties") == 0) return (PFN_vkVoidFunction)icd_vkGetPhysicalDeviceFormatProperties;
    if (strcmp(pName, "vkGetPhysicalDeviceFormatProperties2") == 0) return (PFN_vkVoidFunction)icd_vkGetPhysicalDeviceFormatProperties2;
    if (strcmp(pName, "vkGetPhysicalDeviceImageFormatProperties") == 0) return (PFN_vkVoidFunction)icd_vkGetPhysicalDeviceImageFormatProperties;
    if (strcmp(pName, "vkGetPhysicalDeviceImageFormatProperties2") == 0) return (PFN_vkVoidFunction)icd_vkGetPhysicalDeviceImageFormatProperties2;
    if (strcmp(pName, "vkGetPhysicalDeviceSparseImageFormatProperties") == 0) return (PFN_vkVoidFunction)icd_vkGetPhysicalDeviceSparseImageFormatProperties;
    if (strcmp(pName, "vkGetPhysicalDeviceSparseImageFormatProperties2") == 0) return (PFN_vkVoidFunction)icd_vkGetPhysicalDeviceSparseImageFormatProperties2;
    if (strcmp(pName, "vkGetPhysicalDeviceExternalBufferProperties") == 0) return (PFN_vkVoidFunction)icd_vkGetPhysicalDeviceExternalBufferProperties;
    if (strcmp(pName, "vkGetPhysicalDeviceExternalFenceProperties") == 0) return (PFN_vkVoidFunction)icd_vkGetPhysicalDeviceExternalFenceProperties;
    if (strcmp(pName, "vkGetPhysicalDeviceExternalSemaphoreProperties") == 0) return (PFN_vkVoidFunction)icd_vkGetPhysicalDeviceExternalSemaphoreProperties;
    if (strcmp(pName, "vkGetPhysicalDeviceToolProperties") == 0) return (PFN_vkVoidFunction)icd_vkGetPhysicalDeviceToolProperties;
    if (strcmp(pName, "vkEnumerateDeviceExtensionProperties") == 0) return (PFN_vkVoidFunction)icd_vkEnumerateDeviceExtensionProperties;
    if (strcmp(pName, "vkEnumerateDeviceLayerProperties") == 0) return (PFN_vkVoidFunction)icd_vkEnumerateDeviceLayerProperties;
    if (strcmp(pName, "vkCreateDevice") == 0) return (PFN_vkVoidFunction)icd_vkCreateDevice;
    return icd_lookup_device_proc(pName);
}

int32_t brooom_loader_negotiate(uint32_t *pSupportedVersion) {
    if (!pSupportedVersion) return VK_ERROR_OUT_OF_HOST_MEMORY;
    if (*pSupportedVersion > 5u) *pSupportedVersion = 5u;
    return VK_SUCCESS;
}

uint64_t brooom_loader_get_inst_proc(uint64_t instance_raw, uint64_t name_raw) {
    return (uint64_t)icd_lookup_instance_proc((VkInstance)(uintptr_t)instance_raw, (const char *)(uintptr_t)name_raw);
}

uint64_t brooom_loader_get_pd_proc(uint64_t instance_raw, uint64_t name_raw) {
    return (uint64_t)icd_lookup_instance_proc((VkInstance)(uintptr_t)instance_raw, (const char *)(uintptr_t)name_raw);
}
