/*
 * Mock-ICD unit test harness for VK_LAYER_WASMFORGE_domestic.
 * Verifies:
 *   1. Loader Layer Interface v2 negotiation
 *   2. Physical-device reordering (Moore Threads 0x1ED5 discrete ahead of CPU llvmpipe)
 *   3. Device extension sanitization (WASMFORGE_VK_STRIP_EXTS)
 *   4. Persistent VkPipelineCache save on destroy & automatic reload in a fresh session
 */

#include "vk_minimal_abi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
  #define WIN32_LEAN_AND_MEAN
  #include <windows.h>
  #include <direct.h>
  #define wf_setenv(k, v) _putenv_s((k), (v))
  #define wf_mkdir(p) _mkdir(p)
#else
  #include <sys/stat.h>
  #define wf_setenv(k, v) setenv((k), (v), 1)
  #define wf_mkdir(p) mkdir((p), 0755)
#endif

WF_VK_EXPORT VkResult VKAPI_CALL vkNegotiateLoaderLayerInterfaceVersion(VkNegotiateLayerInterface* pVersionStruct);

/* Mock physical devices & handles */
static int g_mock_inst_obj = 1;
static int g_mock_dev_obj = 2;
static int g_phys_cpu_obj = 10;
static int g_phys_mtt_obj = 11;

static uint8_t g_saved_blob[] = { 'W', 'F', 'P', 'C', 0x01, 0x02, 0x03, 0x04, 0xDE, 0xAD, 0xBE, 0xEF };
static uint8_t g_last_initial_data[128];
static size_t  g_last_initial_size = 0;

static VkResult VKAPI_CALL mock_CreateInstance(const VkInstanceCreateInfo* ci, const VkAllocationCallbacks* a, VkInstance* out) {
    (void)ci; (void)a;
    *out = (VkInstance)&g_mock_inst_obj;
    return VK_SUCCESS;
}

static void VKAPI_CALL mock_DestroyInstance(VkInstance i, const VkAllocationCallbacks* a) {
    (void)i; (void)a;
}

static VkResult VKAPI_CALL mock_EnumeratePhysicalDevices(VkInstance i, uint32_t* cnt, VkPhysicalDevice* devs) {
    (void)i;
    if (!devs) {
        *cnt = 2;
        return VK_SUCCESS;
    }
    /* Deliberately put CPU llvmpipe FIRST and Moore Threads MTT S80 SECOND. */
    if (*cnt >= 1) devs[0] = (VkPhysicalDevice)&g_phys_cpu_obj;
    if (*cnt >= 2) devs[1] = (VkPhysicalDevice)&g_phys_mtt_obj;
    *cnt = (*cnt < 2) ? *cnt : 2;
    return VK_SUCCESS;
}

static void VKAPI_CALL mock_GetPhysicalDeviceProperties(VkPhysicalDevice phys, VkPhysicalDeviceProperties* props) {
    memset(props, 0, sizeof(*props));
    if (phys == (VkPhysicalDevice)&g_phys_mtt_obj) {
        props->apiVersion = VK_MAKE_VERSION(1, 3, 0);
        props->driverVersion = 42;
        props->vendorID = 0x1ED5u; /* Moore Threads */
        props->deviceID = 0x0221u;
        props->deviceType = VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
        strncpy(props->deviceName, "Moore Threads MTT S80 (Mock)", VK_MAX_PHYSICAL_DEVICE_NAME_SIZE - 1);
    } else {
        props->apiVersion = VK_MAKE_VERSION(1, 3, 0);
        props->driverVersion = 1;
        props->vendorID = 0x10005u;
        props->deviceID = 0x0000u;
        props->deviceType = VK_PHYSICAL_DEVICE_TYPE_CPU;
        strncpy(props->deviceName, "llvmpipe (Mock CPU)", VK_MAX_PHYSICAL_DEVICE_NAME_SIZE - 1);
    }
}

static VkResult VKAPI_CALL mock_EnumerateDeviceExtensionProperties(
    VkPhysicalDevice phys, const char* layer, uint32_t* cnt, VkExtensionProperties* props)
{
    (void)phys; (void)layer;
    static const char* exts[3] = {
        "VK_KHR_swapchain",
        "VK_EXT_buggy_test_ext",
        "VK_KHR_maintenance1"
    };
    if (!props) {
        *cnt = 3;
        return VK_SUCCESS;
    }
    uint32_t n = (*cnt < 3) ? *cnt : 3;
    for (uint32_t i = 0; i < n; ++i) {
        memset(&props[i], 0, sizeof(props[i]));
        strncpy(props[i].extensionName, exts[i], VK_MAX_EXTENSION_NAME_SIZE - 1);
        props[i].specVersion = 1;
    }
    *cnt = n;
    return (n < 3) ? VK_INCOMPLETE : VK_SUCCESS;
}

static VkResult VKAPI_CALL mock_CreateDevice(
    VkPhysicalDevice phys, const VkDeviceCreateInfo* ci, const VkAllocationCallbacks* a, VkDevice* out)
{
    (void)phys; (void)ci; (void)a;
    *out = (VkDevice)&g_mock_dev_obj;
    return VK_SUCCESS;
}

static void VKAPI_CALL mock_DestroyDevice(VkDevice d, const VkAllocationCallbacks* a) {
    (void)d; (void)a;
}

static VkResult VKAPI_CALL mock_CreatePipelineCache(
    VkDevice d, const VkPipelineCacheCreateInfo* ci, const VkAllocationCallbacks* a, VkPipelineCache* out)
{
    (void)d; (void)a;
    g_last_initial_size = ci->initialDataSize;
    if (ci->initialDataSize > 0 && ci->pInitialData && ci->initialDataSize <= sizeof(g_last_initial_data)) {
        memcpy(g_last_initial_data, ci->pInitialData, ci->initialDataSize);
    } else {
        memset(g_last_initial_data, 0, sizeof(g_last_initial_data));
    }
    *out = 0x12345ULL;
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL mock_GetPipelineCacheData(
    VkDevice d, VkPipelineCache c, size_t* sz, void* data)
{
    (void)d; (void)c;
    if (!data) {
        *sz = sizeof(g_saved_blob);
        return VK_SUCCESS;
    }
    size_t n = (*sz < sizeof(g_saved_blob)) ? *sz : sizeof(g_saved_blob);
    memcpy(data, g_saved_blob, n);
    *sz = n;
    return VK_SUCCESS;
}

static void VKAPI_CALL mock_DestroyPipelineCache(VkDevice d, VkPipelineCache c, const VkAllocationCallbacks* a) {
    (void)d; (void)c; (void)a;
}

static PFN_vkVoidFunction VKAPI_CALL mock_gdpa(VkDevice d, const char* name) {
    (void)d;
    if (strcmp(name, "vkDestroyDevice") == 0) return (PFN_vkVoidFunction)mock_DestroyDevice;
    if (strcmp(name, "vkCreatePipelineCache") == 0) return (PFN_vkVoidFunction)mock_CreatePipelineCache;
    if (strcmp(name, "vkGetPipelineCacheData") == 0) return (PFN_vkVoidFunction)mock_GetPipelineCacheData;
    if (strcmp(name, "vkDestroyPipelineCache") == 0) return (PFN_vkVoidFunction)mock_DestroyPipelineCache;
    return NULL;
}

static PFN_vkVoidFunction VKAPI_CALL mock_gipa(VkInstance i, const char* name) {
    (void)i;
    if (strcmp(name, "vkCreateInstance") == 0) return (PFN_vkVoidFunction)mock_CreateInstance;
    if (strcmp(name, "vkDestroyInstance") == 0) return (PFN_vkVoidFunction)mock_DestroyInstance;
    if (strcmp(name, "vkEnumeratePhysicalDevices") == 0) return (PFN_vkVoidFunction)mock_EnumeratePhysicalDevices;
    if (strcmp(name, "vkGetPhysicalDeviceProperties") == 0) return (PFN_vkVoidFunction)mock_GetPhysicalDeviceProperties;
    if (strcmp(name, "vkEnumerateDeviceExtensionProperties") == 0) return (PFN_vkVoidFunction)mock_EnumerateDeviceExtensionProperties;
    if (strcmp(name, "vkCreateDevice") == 0) return (PFN_vkVoidFunction)mock_CreateDevice;
    return NULL;
}

#define ASSERT_TRUE(cond, msg) do { \
    if (!(cond)) { fprintf(stderr, "FAIL: %s (line %d)\n", (msg), __LINE__); return 1; } \
} while (0)

int main(void) {
    char cache_dir[256];
#if defined(_WIN32)
    const char* tmp = getenv("TEMP");
    snprintf(cache_dir, sizeof(cache_dir), "%s\\wf_vk_layer_test_cache", tmp ? tmp : ".");
#else
    snprintf(cache_dir, sizeof(cache_dir), "/tmp/wf_vk_layer_test_cache");
#endif
    wf_mkdir(cache_dir);
    char cache_file[320];
    snprintf(cache_file, sizeof(cache_file), "%s/vk_1ed5_0221_42.bin", cache_dir);
    remove(cache_file);

    wf_setenv("WASMFORGE_VK_CACHE_DIR", cache_dir);
    wf_setenv("WASMFORGE_VK_STRIP_EXTS", "VK_EXT_buggy_test_ext");

    /* Test 1: Loader negotiation v2 */
    VkNegotiateLayerInterface neg;
    memset(&neg, 0, sizeof(neg));
    neg.sType = LAYER_NEGOTIATE_INTERFACE_STRUCT;
    neg.loaderLayerInterfaceVersion = 2;
    ASSERT_TRUE(vkNegotiateLoaderLayerInterfaceVersion(&neg) == VK_SUCCESS, "negotiate v2");
    ASSERT_TRUE(neg.pfnGetInstanceProcAddr != NULL, "instance proc addr exported");
    ASSERT_TRUE(neg.pfnGetDeviceProcAddr != NULL, "device proc addr exported");
    printf("PASS 1. Loader interface v2 negotiation\n");

    PFN_vkCreateInstance create_inst = (PFN_vkCreateInstance)neg.pfnGetInstanceProcAddr(NULL, "vkCreateInstance");
    VkLayerInstanceLink inst_link = { NULL, mock_gipa, NULL };
    VkLayerInstanceCreateInfo lci;
    memset(&lci, 0, sizeof(lci));
    lci.sType = VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO;
    lci.function = VK_LAYER_LINK_INFO;
    lci.u.pLayerInfo = &inst_link;
    VkInstanceCreateInfo ici;
    memset(&ici, 0, sizeof(ici));
    ici.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ici.pNext = &lci;
    VkInstance inst = NULL;
    ASSERT_TRUE(create_inst(&ici, NULL, &inst) == VK_SUCCESS, "vkCreateInstance");

    /* Test 2: Domestic discrete GPU reordered ahead of llvmpipe CPU */
    PFN_vkEnumeratePhysicalDevices enum_phys = (PFN_vkEnumeratePhysicalDevices)neg.pfnGetInstanceProcAddr(inst, "vkEnumeratePhysicalDevices");
    uint32_t phys_cnt = 2;
    VkPhysicalDevice devs[2] = { NULL, NULL };
    ASSERT_TRUE(enum_phys(inst, &phys_cnt, devs) == VK_SUCCESS, "enum phys");
    ASSERT_TRUE(phys_cnt == 2 && devs[0] == (VkPhysicalDevice)&g_phys_mtt_obj, "MTT S80 must precede CPU llvmpipe");
    ASSERT_TRUE(devs[1] == (VkPhysicalDevice)&g_phys_cpu_obj, "CPU llvmpipe must be last");
    printf("PASS 2. Physical-device reordering (Moore Threads 0x1ED5 before llvmpipe)\n");

    /* Test 3: Extension sanitization */
    PFN_vkEnumerateDeviceExtensionProperties enum_exts = (PFN_vkEnumerateDeviceExtensionProperties)neg.pfnGetInstanceProcAddr(inst, "vkEnumerateDeviceExtensionProperties");
    uint32_t ext_cnt = 0;
    ASSERT_TRUE(enum_exts(devs[0], NULL, &ext_cnt, NULL) == VK_SUCCESS, "enum ext count");
    ASSERT_TRUE(ext_cnt == 2, "buggy extension must be stripped (3 -> 2)");
    VkExtensionProperties ext_list[4];
    ASSERT_TRUE(enum_exts(devs[0], NULL, &ext_cnt, ext_list) == VK_SUCCESS, "enum ext list");
    for (uint32_t i = 0; i < ext_cnt; ++i) {
        ASSERT_TRUE(strcmp(ext_list[i].extensionName, "VK_EXT_buggy_test_ext") != 0, "stripped ext must not appear");
    }
    printf("PASS 3. Extension sanitizer (stripped VK_EXT_buggy_test_ext)\n");

    /* Test 4: Persistent VkPipelineCache save + reload across sessions */
    PFN_vkCreateDevice create_dev = (PFN_vkCreateDevice)neg.pfnGetInstanceProcAddr(inst, "vkCreateDevice");
    VkLayerDeviceLink dev_link = { NULL, mock_gipa, mock_gdpa };
    VkLayerDeviceCreateInfo ldci;
    memset(&ldci, 0, sizeof(ldci));
    ldci.sType = VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO;
    ldci.function = VK_LAYER_LINK_INFO;
    ldci.u.pLayerInfo = &dev_link;
    VkDeviceCreateInfo dci;
    memset(&dci, 0, sizeof(dci));
    dci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    dci.pNext = &ldci;
    VkDevice dev = NULL;
    ASSERT_TRUE(create_dev(devs[0], &dci, NULL, &dev) == VK_SUCCESS, "vkCreateDevice");

    PFN_vkCreatePipelineCache create_cache = (PFN_vkCreatePipelineCache)neg.pfnGetDeviceProcAddr(dev, "vkCreatePipelineCache");
    PFN_vkDestroyPipelineCache destroy_cache = (PFN_vkDestroyPipelineCache)neg.pfnGetDeviceProcAddr(dev, "vkDestroyPipelineCache");
    PFN_vkDestroyDevice destroy_dev = (PFN_vkDestroyDevice)neg.pfnGetDeviceProcAddr(dev, "vkDestroyDevice");
    PFN_vkDestroyInstance destroy_inst = (PFN_vkDestroyInstance)neg.pfnGetInstanceProcAddr(inst, "vkDestroyInstance");

    /* Session 1: empty initialData -> destroy persists g_saved_blob */
    VkPipelineCacheCreateInfo pci;
    memset(&pci, 0, sizeof(pci));
    pci.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
    VkPipelineCache cache1 = 0;
    ASSERT_TRUE(create_cache(dev, &pci, NULL, &cache1) == VK_SUCCESS, "create cache1");
    ASSERT_TRUE(g_last_initial_size == 0, "cold session initialDataSize == 0");
    destroy_cache(dev, cache1, NULL);

    /* Session 2: empty initialData from app -> layer auto-injects persisted blob! */
    VkPipelineCache cache2 = 0;
    ASSERT_TRUE(create_cache(dev, &pci, NULL, &cache2) == VK_SUCCESS, "create cache2");
    ASSERT_TRUE(g_last_initial_size == sizeof(g_saved_blob), "warm session reloaded blob size");
    ASSERT_TRUE(memcmp(g_last_initial_data, g_saved_blob, sizeof(g_saved_blob)) == 0, "warm session reloaded exact bytes");
    destroy_cache(dev, cache2, NULL);
    destroy_dev(dev, NULL);
    destroy_inst(inst, NULL);
    remove(cache_file);
    printf("PASS 4. Persistent VkPipelineCache save & warm reload verified\n");
    return 0;
}
