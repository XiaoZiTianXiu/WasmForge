/*
 * WasmForge Domestic GPU Vulkan Implicit Layer (VK_LAYER_WASMFORGE_domestic)
 * Dual-licensed MIT OR Apache-2.0.
 *
 * Three targeted workarounds for Linux Xinchuang (UOS / Kylin / openKylin / Deepin / openEuler)
 * Chromium / Dawn / WebGPU deployments without modifying signed vendor kernel drivers:
 *   1. Physical-device reordering: prioritizes Chinese domestic & discrete hardware GPUs ahead of
 *      software CPU rasterizers (llvmpipe / lavapipe / SwiftShader).
 *   2. Extension sanitization: strips problematic driver extensions configured via
 *      WASMFORGE_VK_STRIP_EXTS (comma-separated) during vkEnumerateDeviceExtensionProperties.
 *   3. Persistent VkPipelineCache: loads per-(vendorID, deviceID, driverVersion) pipeline cache
 *      from $WASMFORGE_VK_CACHE_DIR (or $XDG_CACHE_HOME/wasmforge-vk-cache) when app passes empty
 *      initialDataSize, and atomically flushes updated cache bytes on destroy.
 */

#include "vk_minimal_abi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
  #define WIN32_LEAN_AND_MEAN
  #include <windows.h>
  #include <direct.h>
  #include <io.h>
  #define wf_mkdir(p) _mkdir(p)
  #define wf_strdup _strdup
  #define wf_snprintf _snprintf
  typedef SRWLOCK wf_mutex_t;
  #define WF_MUTEX_INIT SRWLOCK_INIT
  static void wf_lock(wf_mutex_t* m) { AcquireSRWLockExclusive(m); }
  static void wf_unlock(wf_mutex_t* m) { ReleaseSRWLockExclusive(m); }
  static int wf_atomic_rename(const char* tmp_path, const char* dst_path) {
      return MoveFileExA(tmp_path, dst_path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) ? 0 : -1;
  }
#else
  #include <errno.h>
  #include <pthread.h>
  #include <sys/stat.h>
  #include <unistd.h>
  #define wf_mkdir(p) mkdir((p), 0755)
  #define wf_strdup strdup
  #define wf_snprintf snprintf
  typedef pthread_mutex_t wf_mutex_t;
  #define WF_MUTEX_INIT PTHREAD_MUTEX_INITIALIZER
  static void wf_lock(wf_mutex_t* m) { pthread_mutex_lock(m); }
  static void wf_unlock(wf_mutex_t* m) { pthread_mutex_unlock(m); }
  static int wf_atomic_rename(const char* tmp_path, const char* dst_path) {
      return rename(tmp_path, dst_path);
  }
#endif

#define WF_MAX_INSTANCES 16
#define WF_MAX_DEVICES   32
#define WF_MAX_CACHES    128
#define WF_MAX_PATH      512

typedef struct {
    VkInstance handle;
    PFN_vkGetInstanceProcAddr next_gipa;
    PFN_vkDestroyInstance destroy_instance;
    PFN_vkEnumeratePhysicalDevices enum_phys;
    PFN_vkGetPhysicalDeviceProperties get_phys_props;
    PFN_vkEnumerateDeviceExtensionProperties enum_dev_exts;
} WfInstanceState;

typedef struct {
    VkDevice handle;
    VkPhysicalDevice phys;
    uint32_t vendor_id;
    uint32_t device_id;
    uint32_t driver_version;
    char cache_path[WF_MAX_PATH];
    PFN_vkGetDeviceProcAddr next_gdpa;
    PFN_vkDestroyDevice destroy_device;
    PFN_vkCreatePipelineCache create_cache;
    PFN_vkGetPipelineCacheData get_cache_data;
    PFN_vkDestroyPipelineCache destroy_cache;
    PFN_vkCreateGraphicsPipelines create_gfx;
    PFN_vkCreateComputePipelines create_cmp;
} WfDeviceState;

typedef struct {
    VkDevice device;
    VkPipelineCache cache;
    char cache_path[WF_MAX_PATH];
} WfCacheEntry;

static wf_mutex_t g_lock = WF_MUTEX_INIT;
static WfInstanceState g_instances[WF_MAX_INSTANCES];
static WfDeviceState g_devices[WF_MAX_DEVICES];
static WfCacheEntry g_caches[WF_MAX_CACHES];

/* Dispatch lookup key uses pointer identity of the loader handle (standard Vulkan dispatch table layout). */
static void* wf_key(const void* h) {
    return (void*)h;
}

static int wf_is_domestic_vendor(uint32_t vendor_id) {
    switch (vendor_id) {
    case 0x1ED5u: /* Moore Threads */
    case 0x1FDEu: /* Innosilicon Fenghua */
    case 0x1F66u:
    case 0x1F0Au:
    case 0x0731u: /* Jingjia Micro */
    case 0x6766u: /* Glenfly */
    case 0x19E5u: /* Huawei Maleoon */
    case 0x1D17u: /* Zhaoxin */
    case 0x0014u: /* Loongson */
    case 0x1E3Eu: /* Iluvatar */
    case 0x1F6Cu: /* MetaX */
        return 1;
    default:
        return 0;
    }
}

static int wf_device_priority(const VkPhysicalDeviceProperties* p) {
    if (p->deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU) {
        return 0;
    }
    int score = 10;
    if (wf_is_domestic_vendor(p->vendorID)) {
        score += 100;
    }
    if (p->deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) {
        score += 20;
    } else if (p->deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) {
        score += 10;
    }
    return score;
}

static WfInstanceState* wf_find_instance(VkInstance inst) {
    for (int i = 0; i < WF_MAX_INSTANCES; ++i) {
        if (g_instances[i].handle == inst && inst != NULL) {
            return &g_instances[i];
        }
    }
    return NULL;
}

static WfInstanceState* wf_find_instance_for_phys(VkPhysicalDevice phys) {
    (void)phys;
    /* In Vulkan single-process Chromium GPU process, pick the active instance matching dispatch key if needed. */
    for (int i = 0; i < WF_MAX_INSTANCES; ++i) {
        if (g_instances[i].handle != NULL && g_instances[i].get_phys_props != NULL) {
            return &g_instances[i];
        }
    }
    return NULL;
}

static WfDeviceState* wf_find_device(VkDevice dev) {
    for (int i = 0; i < WF_MAX_DEVICES; ++i) {
        if (g_devices[i].handle == dev && dev != NULL) {
            return &g_devices[i];
        }
    }
    return NULL;
}

static void wf_ensure_dir(const char* dir) {
    char tmp[WF_MAX_PATH];
    size_t len = strlen(dir);
    if (len == 0 || len >= sizeof(tmp)) {
        return;
    }
    memcpy(tmp, dir, len + 1);
    for (char* p = tmp + 1; *p; ++p) {
        if (*p == '/' || *p == '\\') {
            char saved = *p;
            *p = '\0';
            wf_mkdir(tmp);
            *p = saved;
        }
    }
    wf_mkdir(tmp);
}

static void wf_build_cache_path(char out[WF_MAX_PATH], uint32_t vendor, uint32_t device, uint32_t drv_ver) {
    const char* base = getenv("WASMFORGE_VK_CACHE_DIR");
    char fallback[WF_MAX_PATH];
    if (!base || !base[0]) {
        const char* xdg = getenv("XDG_CACHE_HOME");
        if (xdg && xdg[0]) {
            wf_snprintf(fallback, sizeof(fallback), "%s/wasmforge-vk-cache", xdg);
            base = fallback;
        } else {
            const char* home = getenv("HOME");
#if defined(_WIN32)
            if (!home || !home[0]) {
                home = getenv("TEMP");
            }
#endif
            if (home && home[0]) {
                wf_snprintf(fallback, sizeof(fallback), "%s/.cache/wasmforge-vk-cache", home);
                base = fallback;
            } else {
                base = ".";
            }
        }
    }
    wf_ensure_dir(base);
    wf_snprintf(out, WF_MAX_PATH, "%s/vk_%04x_%04x_%u.bin", base, vendor, device, drv_ver);
    out[WF_MAX_PATH - 1] = '\0';
}

static uint8_t* wf_load_cache_file(const char* path, size_t* out_size) {
    *out_size = 0;
    FILE* f = fopen(path, "rb");
    if (!f) {
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    long len = ftell(f);
    if (len <= 0 || len > 128L * 1024L * 1024L) {
        fclose(f);
        return NULL;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    uint8_t* buf = (uint8_t*)malloc((size_t)len);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    size_t got = fread(buf, 1, (size_t)len, f);
    fclose(f);
    if (got != (size_t)len) {
        free(buf);
        return NULL;
    }
    *out_size = got;
    return buf;
}

static void wf_save_cache_file(const char* path, const uint8_t* data, size_t size) {
    if (!path || !path[0] || !data || size == 0) {
        return;
    }
    char tmp_path[WF_MAX_PATH + 16];
    wf_snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path);
    FILE* f = fopen(tmp_path, "wb");
    if (!f) {
        return;
    }
    size_t written = fwrite(data, 1, size, f);
    int close_rc = fclose(f);
    if (written == size && close_rc == 0) {
        wf_atomic_rename(tmp_path, path);
    } else {
        remove(tmp_path);
    }
}

static int wf_ext_should_strip(const char* ext_name) {
    const char* list = getenv("WASMFORGE_VK_STRIP_EXTS");
    if (!list || !list[0]) {
        return 0;
    }
    size_t elen = strlen(ext_name);
    const char* p = list;
    while (*p) {
        while (*p == ' ' || *p == ',' || *p == '\t') {
            ++p;
        }
        const char* start = p;
        while (*p && *p != ',' && *p != ' ' && *p != '\t') {
            ++p;
        }
        size_t tlen = (size_t)(p - start);
        if (tlen == elen && strncmp(start, ext_name, elen) == 0) {
            return 1;
        }
    }
    return 0;
}

static VkLayerInstanceCreateInfo* wf_find_instance_link(const VkInstanceCreateInfo* ci) {
    const VkBaseInStructure* cur = (const VkBaseInStructure*)ci->pNext;
    while (cur) {
        if (cur->sType == VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO) {
            const VkLayerInstanceCreateInfo* lci = (const VkLayerInstanceCreateInfo*)cur;
            if (lci->function == VK_LAYER_LINK_INFO) {
                return (VkLayerInstanceCreateInfo*)lci;
            }
        }
        cur = cur->pNext;
    }
    return NULL;
}

static VkLayerDeviceCreateInfo* wf_find_device_link(const VkDeviceCreateInfo* ci) {
    const VkBaseInStructure* cur = (const VkBaseInStructure*)ci->pNext;
    while (cur) {
        if (cur->sType == VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO) {
            const VkLayerDeviceCreateInfo* lci = (const VkLayerDeviceCreateInfo*)cur;
            if (lci->function == VK_LAYER_LINK_INFO) {
                return (VkLayerDeviceCreateInfo*)lci;
            }
        }
        cur = cur->pNext;
    }
    return NULL;
}

static VkResult VKAPI_CALL wf_CreateInstance(
    const VkInstanceCreateInfo* pCreateInfo,
    const VkAllocationCallbacks* pAllocator,
    VkInstance* pInstance)
{
    VkLayerInstanceCreateInfo* link = wf_find_instance_link(pCreateInfo);
    if (!link || !link->u.pLayerInfo || !link->u.pLayerInfo->pfnNextGetInstanceProcAddr) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    PFN_vkGetInstanceProcAddr next_gipa = link->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    link->u.pLayerInfo = link->u.pLayerInfo->pNext;

    PFN_vkCreateInstance next_create = (PFN_vkCreateInstance)next_gipa(NULL, "vkCreateInstance");
    if (!next_create) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    VkResult res = next_create(pCreateInfo, pAllocator, pInstance);
    if (res != VK_SUCCESS) {
        return res;
    }

    wf_lock(&g_lock);
    for (int i = 0; i < WF_MAX_INSTANCES; ++i) {
        if (g_instances[i].handle == NULL) {
            WfInstanceState* st = &g_instances[i];
            memset(st, 0, sizeof(*st));
            st->handle = *pInstance;
            st->next_gipa = next_gipa;
            st->destroy_instance = (PFN_vkDestroyInstance)next_gipa(*pInstance, "vkDestroyInstance");
            st->enum_phys = (PFN_vkEnumeratePhysicalDevices)next_gipa(*pInstance, "vkEnumeratePhysicalDevices");
            st->get_phys_props = (PFN_vkGetPhysicalDeviceProperties)next_gipa(*pInstance, "vkGetPhysicalDeviceProperties");
            st->enum_dev_exts = (PFN_vkEnumerateDeviceExtensionProperties)next_gipa(*pInstance, "vkEnumerateDeviceExtensionProperties");
            break;
        }
    }
    wf_unlock(&g_lock);
    return VK_SUCCESS;
}

static void VKAPI_CALL wf_DestroyInstance(VkInstance instance, const VkAllocationCallbacks* pAllocator) {
    PFN_vkDestroyInstance fn = NULL;
    wf_lock(&g_lock);
    WfInstanceState* st = wf_find_instance(instance);
    if (st) {
        fn = st->destroy_instance;
        memset(st, 0, sizeof(*st));
    }
    wf_unlock(&g_lock);
    if (fn) {
        fn(instance, pAllocator);
    }
}

static VkResult VKAPI_CALL wf_EnumeratePhysicalDevices(
    VkInstance instance,
    uint32_t* pPhysicalDeviceCount,
    VkPhysicalDevice* pPhysicalDevices)
{
    wf_lock(&g_lock);
    WfInstanceState* st = wf_find_instance(instance);
    PFN_vkEnumeratePhysicalDevices enum_fn = st ? st->enum_phys : NULL;
    PFN_vkGetPhysicalDeviceProperties props_fn = st ? st->get_phys_props : NULL;
    wf_unlock(&g_lock);

    if (!enum_fn) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    VkResult res = enum_fn(instance, pPhysicalDeviceCount, pPhysicalDevices);
    if ((res != VK_SUCCESS && res != VK_INCOMPLETE) || !pPhysicalDevices || !props_fn || *pPhysicalDeviceCount <= 1) {
        return res;
    }
    /* Stable insertion sort: highest priority (domestic discrete > other discrete > integrated > CPU) first. */
    uint32_t count = *pPhysicalDeviceCount;
    for (uint32_t i = 1; i < count; ++i) {
        VkPhysicalDevice cur_dev = pPhysicalDevices[i];
        VkPhysicalDeviceProperties cur_props;
        memset(&cur_props, 0, sizeof(cur_props));
        props_fn(cur_dev, &cur_props);
        int cur_score = wf_device_priority(&cur_props);

        uint32_t j = i;
        while (j > 0) {
            VkPhysicalDeviceProperties prev_props;
            memset(&prev_props, 0, sizeof(prev_props));
            props_fn(pPhysicalDevices[j - 1], &prev_props);
            if (wf_device_priority(&prev_props) >= cur_score) {
                break;
            }
            pPhysicalDevices[j] = pPhysicalDevices[j - 1];
            --j;
        }
        pPhysicalDevices[j] = cur_dev;
    }
    return res;
}

static VkResult VKAPI_CALL wf_EnumerateDeviceExtensionProperties(
    VkPhysicalDevice physicalDevice,
    const char* pLayerName,
    uint32_t* pPropertyCount,
    VkExtensionProperties* pProperties)
{
    wf_lock(&g_lock);
    WfInstanceState* st = wf_find_instance_for_phys(physicalDevice);
    PFN_vkEnumerateDeviceExtensionProperties fn = st ? st->enum_dev_exts : NULL;
    wf_unlock(&g_lock);

    if (!fn) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    if (pLayerName != NULL) {
        return fn(physicalDevice, pLayerName, pPropertyCount, pProperties);
    }

    uint32_t raw_count = 0;
    VkResult res = fn(physicalDevice, NULL, &raw_count, NULL);
    if (res != VK_SUCCESS || raw_count == 0) {
        if (pPropertyCount) *pPropertyCount = 0;
        return res;
    }
    VkExtensionProperties* tmp = (VkExtensionProperties*)malloc(raw_count * sizeof(VkExtensionProperties));
    if (!tmp) {
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    }
    res = fn(physicalDevice, NULL, &raw_count, tmp);
    if (res != VK_SUCCESS && res != VK_INCOMPLETE) {
        free(tmp);
        return res;
    }

    uint32_t kept = 0;
    for (uint32_t i = 0; i < raw_count; ++i) {
        if (!wf_ext_should_strip(tmp[i].extensionName)) {
            if (kept != i) {
                tmp[kept] = tmp[i];
            }
            ++kept;
        }
    }

    if (!pProperties) {
        *pPropertyCount = kept;
        free(tmp);
        return VK_SUCCESS;
    }
    uint32_t to_copy = (*pPropertyCount < kept) ? *pPropertyCount : kept;
    memcpy(pProperties, tmp, to_copy * sizeof(VkExtensionProperties));
    *pPropertyCount = to_copy;
    free(tmp);
    return (to_copy < kept) ? VK_INCOMPLETE : VK_SUCCESS;
}

static VkResult VKAPI_CALL wf_CreateDevice(
    VkPhysicalDevice physicalDevice,
    const VkDeviceCreateInfo* pCreateInfo,
    const VkAllocationCallbacks* pAllocator,
    VkDevice* pDevice)
{
    VkLayerDeviceCreateInfo* link = wf_find_device_link(pCreateInfo);
    if (!link || !link->u.pLayerInfo || !link->u.pLayerInfo->pfnNextGetInstanceProcAddr || !link->u.pLayerInfo->pfnNextGetDeviceProcAddr) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    PFN_vkGetInstanceProcAddr next_gipa = link->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    PFN_vkGetDeviceProcAddr next_gdpa = link->u.pLayerInfo->pfnNextGetDeviceProcAddr;
    link->u.pLayerInfo = link->u.pLayerInfo->pNext;

    wf_lock(&g_lock);
    WfInstanceState* ist = wf_find_instance_for_phys(physicalDevice);
    VkInstance inst = ist ? ist->handle : NULL;
    PFN_vkGetPhysicalDeviceProperties props_fn = ist ? ist->get_phys_props : NULL;
    wf_unlock(&g_lock);

    PFN_vkCreateDevice next_create = (PFN_vkCreateDevice)next_gipa(inst, "vkCreateDevice");
    if (!next_create) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    VkResult res = next_create(physicalDevice, pCreateInfo, pAllocator, pDevice);
    if (res != VK_SUCCESS) {
        return res;
    }

    VkPhysicalDeviceProperties props;
    memset(&props, 0, sizeof(props));
    if (props_fn) {
        props_fn(physicalDevice, &props);
    }

    wf_lock(&g_lock);
    for (int i = 0; i < WF_MAX_DEVICES; ++i) {
        if (g_devices[i].handle == NULL) {
            WfDeviceState* d = &g_devices[i];
            memset(d, 0, sizeof(*d));
            d->handle = *pDevice;
            d->phys = physicalDevice;
            d->vendor_id = props.vendorID;
            d->device_id = props.deviceID;
            d->driver_version = props.driverVersion;
            wf_build_cache_path(d->cache_path, props.vendorID, props.deviceID, props.driverVersion);
            d->next_gdpa = next_gdpa;
            d->destroy_device = (PFN_vkDestroyDevice)next_gdpa(*pDevice, "vkDestroyDevice");
            d->create_cache = (PFN_vkCreatePipelineCache)next_gdpa(*pDevice, "vkCreatePipelineCache");
            d->get_cache_data = (PFN_vkGetPipelineCacheData)next_gdpa(*pDevice, "vkGetPipelineCacheData");
            d->destroy_cache = (PFN_vkDestroyPipelineCache)next_gdpa(*pDevice, "vkDestroyPipelineCache");
            d->create_gfx = (PFN_vkCreateGraphicsPipelines)next_gdpa(*pDevice, "vkCreateGraphicsPipelines");
            d->create_cmp = (PFN_vkCreateComputePipelines)next_gdpa(*pDevice, "vkCreateComputePipelines");
            break;
        }
    }
    wf_unlock(&g_lock);
    return VK_SUCCESS;
}

static void wf_flush_cache(WfDeviceState* d, VkPipelineCache cache, const char* path) {
    if (!d || !d->get_cache_data || cache == 0) {
        return;
    }
    size_t sz = 0;
    if (d->get_cache_data(d->handle, cache, &sz, NULL) != VK_SUCCESS || sz == 0 || sz > 128U * 1024U * 1024U) {
        return;
    }
    uint8_t* buf = (uint8_t*)malloc(sz);
    if (!buf) {
        return;
    }
    if (d->get_cache_data(d->handle, cache, &sz, buf) == VK_SUCCESS && sz > 0) {
        wf_save_cache_file(path, buf, sz);
    }
    free(buf);
}

static void VKAPI_CALL wf_DestroyDevice(VkDevice device, const VkAllocationCallbacks* pAllocator) {
    WfDeviceState copy;
    memset(&copy, 0, sizeof(copy));
    int found = 0;
    VkPipelineCache pending[WF_MAX_CACHES];
    char pending_paths[WF_MAX_CACHES][WF_MAX_PATH];
    int pending_n = 0;

    wf_lock(&g_lock);
    WfDeviceState* d = wf_find_device(device);
    if (d) {
        copy = *d;
        found = 1;
        for (int i = 0; i < WF_MAX_CACHES; ++i) {
            if (g_caches[i].device == device && g_caches[i].cache != 0) {
                pending[pending_n] = g_caches[i].cache;
                memcpy(pending_paths[pending_n], g_caches[i].cache_path, WF_MAX_PATH);
                ++pending_n;
                memset(&g_caches[i], 0, sizeof(g_caches[i]));
            }
        }
        memset(d, 0, sizeof(*d));
    }
    wf_unlock(&g_lock);

    if (found) {
        for (int i = 0; i < pending_n; ++i) {
            wf_flush_cache(&copy, pending[i], pending_paths[i]);
        }
        if (copy.destroy_device) {
            copy.destroy_device(device, pAllocator);
        }
    }
}

static VkResult VKAPI_CALL wf_CreatePipelineCache(
    VkDevice device,
    const VkPipelineCacheCreateInfo* pCreateInfo,
    const VkAllocationCallbacks* pAllocator,
    VkPipelineCache* pPipelineCache)
{
    WfDeviceState copy;
    memset(&copy, 0, sizeof(copy));
    int found = 0;
    wf_lock(&g_lock);
    WfDeviceState* d = wf_find_device(device);
    if (d) {
        copy = *d;
        found = 1;
    }
    wf_unlock(&g_lock);

    if (!found || !copy.create_cache) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }

    VkPipelineCacheCreateInfo local_ci = *pCreateInfo;
    uint8_t* loaded = NULL;
    size_t loaded_sz = 0;
    if (local_ci.initialDataSize == 0 && copy.cache_path[0]) {
        loaded = wf_load_cache_file(copy.cache_path, &loaded_sz);
        if (loaded && loaded_sz > 0) {
            local_ci.initialDataSize = loaded_sz;
            local_ci.pInitialData = loaded;
        }
    }
    VkResult res = copy.create_cache(device, &local_ci, pAllocator, pPipelineCache);
    if (res != VK_SUCCESS && loaded != NULL) {
        /* Fallback cleanly if cached blob is stale/corrupt. */
        res = copy.create_cache(device, pCreateInfo, pAllocator, pPipelineCache);
    }
    free(loaded);

    if (res == VK_SUCCESS && *pPipelineCache != 0) {
        wf_lock(&g_lock);
        for (int i = 0; i < WF_MAX_CACHES; ++i) {
            if (g_caches[i].cache == 0) {
                g_caches[i].device = device;
                g_caches[i].cache = *pPipelineCache;
                memcpy(g_caches[i].cache_path, copy.cache_path, WF_MAX_PATH);
                break;
            }
        }
        wf_unlock(&g_lock);
    }
    return res;
}

static VkResult VKAPI_CALL wf_GetPipelineCacheData(
    VkDevice device,
    VkPipelineCache pipelineCache,
    size_t* pDataSize,
    void* pData)
{
    wf_lock(&g_lock);
    WfDeviceState* d = wf_find_device(device);
    PFN_vkGetPipelineCacheData fn = d ? d->get_cache_data : NULL;
    wf_unlock(&g_lock);
    return fn ? fn(device, pipelineCache, pDataSize, pData) : VK_ERROR_INITIALIZATION_FAILED;
}

static void VKAPI_CALL wf_DestroyPipelineCache(
    VkDevice device,
    VkPipelineCache pipelineCache,
    const VkAllocationCallbacks* pAllocator)
{
    WfDeviceState copy;
    memset(&copy, 0, sizeof(copy));
    int found = 0;
    char path[WF_MAX_PATH];
    path[0] = '\0';

    wf_lock(&g_lock);
    WfDeviceState* d = wf_find_device(device);
    if (d) {
        copy = *d;
        found = 1;
        memcpy(path, d->cache_path, WF_MAX_PATH);
    }
    for (int i = 0; i < WF_MAX_CACHES; ++i) {
        if (g_caches[i].device == device && g_caches[i].cache == pipelineCache) {
            memcpy(path, g_caches[i].cache_path, WF_MAX_PATH);
            memset(&g_caches[i], 0, sizeof(g_caches[i]));
            break;
        }
    }
    wf_unlock(&g_lock);

    if (found) {
        if (path[0]) {
            wf_flush_cache(&copy, pipelineCache, path);
        }
        if (copy.destroy_cache) {
            copy.destroy_cache(device, pipelineCache, pAllocator);
        }
    }
}

static VkResult VKAPI_CALL wf_CreateGraphicsPipelines(
    VkDevice device,
    VkPipelineCache pipelineCache,
    uint32_t createInfoCount,
    const void* pCreateInfos,
    const VkAllocationCallbacks* pAllocator,
    VkPipeline* pPipelines)
{
    wf_lock(&g_lock);
    WfDeviceState* d = wf_find_device(device);
    PFN_vkCreateGraphicsPipelines fn = d ? d->create_gfx : NULL;
    wf_unlock(&g_lock);
    return fn ? fn(device, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines) : VK_ERROR_INITIALIZATION_FAILED;
}

static VkResult VKAPI_CALL wf_CreateComputePipelines(
    VkDevice device,
    VkPipelineCache pipelineCache,
    uint32_t createInfoCount,
    const void* pCreateInfos,
    const VkAllocationCallbacks* pAllocator,
    VkPipeline* pPipelines)
{
    wf_lock(&g_lock);
    WfDeviceState* d = wf_find_device(device);
    PFN_vkCreateComputePipelines fn = d ? d->create_cmp : NULL;
    wf_unlock(&g_lock);
    return fn ? fn(device, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines) : VK_ERROR_INITIALIZATION_FAILED;
}

WF_VK_EXPORT PFN_vkVoidFunction VKAPI_CALL vkGetDeviceProcAddr(VkDevice device, const char* pName) {
    if (!pName) return NULL;
    if (strcmp(pName, "vkGetDeviceProcAddr") == 0) return (PFN_vkVoidFunction)vkGetDeviceProcAddr;
    if (strcmp(pName, "vkDestroyDevice") == 0) return (PFN_vkVoidFunction)wf_DestroyDevice;
    if (strcmp(pName, "vkCreatePipelineCache") == 0) return (PFN_vkVoidFunction)wf_CreatePipelineCache;
    if (strcmp(pName, "vkGetPipelineCacheData") == 0) return (PFN_vkVoidFunction)wf_GetPipelineCacheData;
    if (strcmp(pName, "vkDestroyPipelineCache") == 0) return (PFN_vkVoidFunction)wf_DestroyPipelineCache;
    if (strcmp(pName, "vkCreateGraphicsPipelines") == 0) return (PFN_vkVoidFunction)wf_CreateGraphicsPipelines;
    if (strcmp(pName, "vkCreateComputePipelines") == 0) return (PFN_vkVoidFunction)wf_CreateComputePipelines;

    wf_lock(&g_lock);
    WfDeviceState* d = wf_find_device(device);
    PFN_vkGetDeviceProcAddr next = d ? d->next_gdpa : NULL;
    wf_unlock(&g_lock);
    (void)wf_key;
    return next ? next(device, pName) : NULL;
}

WF_VK_EXPORT PFN_vkVoidFunction VKAPI_CALL vkGetInstanceProcAddr(VkInstance instance, const char* pName) {
    if (!pName) return NULL;
    if (strcmp(pName, "vkGetInstanceProcAddr") == 0) return (PFN_vkVoidFunction)vkGetInstanceProcAddr;
    if (strcmp(pName, "vkCreateInstance") == 0) return (PFN_vkVoidFunction)wf_CreateInstance;
    if (strcmp(pName, "vkDestroyInstance") == 0) return (PFN_vkVoidFunction)wf_DestroyInstance;
    if (strcmp(pName, "vkEnumeratePhysicalDevices") == 0) return (PFN_vkVoidFunction)wf_EnumeratePhysicalDevices;
    if (strcmp(pName, "vkEnumerateDeviceExtensionProperties") == 0) return (PFN_vkVoidFunction)wf_EnumerateDeviceExtensionProperties;
    if (strcmp(pName, "vkCreateDevice") == 0) return (PFN_vkVoidFunction)wf_CreateDevice;
    if (strcmp(pName, "vkGetDeviceProcAddr") == 0) return (PFN_vkVoidFunction)vkGetDeviceProcAddr;

    wf_lock(&g_lock);
    WfInstanceState* st = wf_find_instance(instance);
    PFN_vkGetInstanceProcAddr next = st ? st->next_gipa : NULL;
    wf_unlock(&g_lock);
    return next ? next(instance, pName) : NULL;
}

WF_VK_EXPORT VkResult VKAPI_CALL vkNegotiateLoaderLayerInterfaceVersion(VkNegotiateLayerInterface* pVersionStruct) {
    if (!pVersionStruct || pVersionStruct->sType != LAYER_NEGOTIATE_INTERFACE_STRUCT) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    if (pVersionStruct->loaderLayerInterfaceVersion >= 2) {
        pVersionStruct->loaderLayerInterfaceVersion = CURRENT_LOADER_LAYER_INTERFACE_VERSION;
        pVersionStruct->pfnGetInstanceProcAddr = vkGetInstanceProcAddr;
        pVersionStruct->pfnGetDeviceProcAddr = vkGetDeviceProcAddr;
        pVersionStruct->pfnGetPhysicalDeviceProcAddr = NULL;
    }
    return VK_SUCCESS;
}
