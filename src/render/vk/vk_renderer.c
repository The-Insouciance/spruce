/* Spruce - Vulkan 2D renderer: swapchain, SDF shape and glyph pipelines */
#if defined(__APPLE__)
/* MoltenVK implements Vulkan on top of Metal; VK_KHR_macos_surface takes a
 * CAMetalLayer. Rendering goes through Metal with identical pipeline state. */
#define VK_USE_PLATFORM_MACOS_MVK 1
#elif defined(_WIN32)
/* VK_KHR_win32_surface takes the HINSTANCE/HWND from sp_window_native_surface() */
#define VK_USE_PLATFORM_WIN32_KHR 1
#else
#define VK_USE_PLATFORM_WAYLAND_KHR 1
#endif
#include <vulkan/vulkan.h>

#include "spruce/spruce_vk.h"

#include "spv_ui_shape_frag.h"
#include "spv_ui_shape_vert.h"
#include "spv_ui_text_frag.h"
#include "spv_ui_text_vert.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef VK_USE_PLATFORM_WIN32_KHR
#define VK_USE_PLATFORM_WIN32_KHR 0
#endif

typedef struct VkBuf {
    VkBuffer buf;
    VkDeviceMemory mem;
    VkDeviceSize cap;
    VkDeviceSize size;
    void *mapped;
} VkBuf;

struct SpVkRenderer {
    VkInstance instance;
#if defined(VK_EXT_debug_utils)
    VkDebugUtilsMessengerEXT debug_messenger;
    PFN_vkDestroyDebugUtilsMessengerEXT vkDestroyDebugUtilsMessengerEXT;
#endif
    VkSurfaceKHR surface;
    VkPhysicalDevice phys;
    VkDevice device;
    uint32_t queue_family;
    VkQueue queue;

    VkFormat swap_format;
    VkRenderPass render_pass;
    VkSwapchainKHR swapchain;
    VkExtent2D extent;
    uint32_t image_count;
    VkImage *images;
    VkImageView *views;
    VkFramebuffer *fbs;
    VkSemaphore *render_finished;
    bool swapchain_dirty;

    /* offscreen render target (SP_VK_SURFACE_OFFSCREEN) */
    bool offscreen;
    VkRenderPass render_pass_off;
    VkImage off_image;
    VkDeviceMemory off_mem;
    VkImageView off_view;
    VkFramebuffer off_fb;
    VkBuf readback;

    VkCommandPool cmd_pool;
    VkCommandBuffer cmd;
    VkFence fence;
    VkSemaphore image_available;
    bool submitted;
    bool broken;

    VkDescriptorSetLayout set_layout;
    VkDescriptorPool desc_pool;
    VkDescriptorSet desc_set;
    VkPipelineLayout pipe_layout;
    VkPipeline pipe_shape;
    VkPipeline pipe_text;

    /* glyph atlas texture */
    VkImage atlas_image;
    VkDeviceMemory atlas_mem;
    VkImageView atlas_view;
    VkSampler sampler;
    uint32_t atlas_w, atlas_h;
    uint64_t atlas_gen;
    uint64_t atlas_pending_gen;
    bool atlas_ready;
    bool atlas_pending;
    VkBuf upload;

    /* per-frame geometry buffers (host visible) */
    VkBuf shape_vb, shape_ib, text_vb, text_ib;
};

/* ---- small helpers -------------------------------------------------------- */

static void set_err(char *err, size_t n, const char *fmt, ...) {
    if (!err || n == 0) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, n, fmt, ap);
    va_end(ap);
}

static uint32_t find_mem_type(SpVkRenderer *r, uint32_t type_bits, VkMemoryPropertyFlags props) {
    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(r->phys, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++) {
        if ((type_bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & props) == props)
            return i;
    }
    return UINT32_MAX;
}

static bool buf_alloc(SpVkRenderer *r, VkDeviceSize size, VkBufferUsageFlags usage,
                      VkMemoryPropertyFlags props, VkBuf *out, bool map) {
    memset(out, 0, sizeof(*out));
    out->size = size;
    out->cap = size;
    VkBufferCreateInfo bci;
    memset(&bci, 0, sizeof(bci));
    bci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bci.size = size;
    bci.usage = usage;
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(r->device, &bci, NULL, &out->buf) != VK_SUCCESS) return false;

    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(r->device, out->buf, &req);
    uint32_t ti = find_mem_type(r, req.memoryTypeBits, props);
    if (ti == UINT32_MAX) {
        vkDestroyBuffer(r->device, out->buf, NULL);
        memset(out, 0, sizeof(*out));
        return false;
    }
    VkMemoryAllocateInfo mai;
    memset(&mai, 0, sizeof(mai));
    mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = ti;
    if (vkAllocateMemory(r->device, &mai, NULL, &out->mem) != VK_SUCCESS) {
        vkDestroyBuffer(r->device, out->buf, NULL);
        memset(out, 0, sizeof(*out));
        return false;
    }
    if (vkBindBufferMemory(r->device, out->buf, out->mem, 0) != VK_SUCCESS) {
        vkFreeMemory(r->device, out->mem, NULL);
        vkDestroyBuffer(r->device, out->buf, NULL);
        memset(out, 0, sizeof(*out));
        return false;
    }
    if (map && vkMapMemory(r->device, out->mem, 0, VK_WHOLE_SIZE, 0, &out->mapped) != VK_SUCCESS) {
        vkFreeMemory(r->device, out->mem, NULL);
        vkDestroyBuffer(r->device, out->buf, NULL);
        memset(out, 0, sizeof(*out));
        return false;
    }
    return true;
}

static void buf_free(SpVkRenderer *r, VkBuf *b) {
    if (!r || !r->device) {
        memset(b, 0, sizeof(*b));
        return;
    }
    if (b->mapped) vkUnmapMemory(r->device, b->mem);
    if (b->buf) vkDestroyBuffer(r->device, b->buf, NULL);
    if (b->mem) vkFreeMemory(r->device, b->mem, NULL);
    memset(b, 0, sizeof(*b));
}

static bool ensure_buf(SpVkRenderer *r, VkBuf *b, VkDeviceSize need, VkBufferUsageFlags usage,
                       bool map) {
    if (b->buf != VK_NULL_HANDLE && b->cap >= need) return true;
    VkDeviceSize ncap = b->cap ? b->cap : 4096;
    while (ncap < need) ncap *= 2;
    VkBuf nb;
    if (!buf_alloc(r, ncap, usage,
                   VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &nb,
                   map)) {
        fprintf(stderr, "[spruce.vk] failed to allocate buffer (%llu bytes)\n",
                (unsigned long long)ncap);
        return false;
    }
    buf_free(r, b);
    *b = nb;
    return true;
}

static bool make_shader_module(SpVkRenderer *r, const uint32_t *code, size_t size,
                               VkShaderModule *out) {
    VkShaderModuleCreateInfo ci;
    memset(&ci, 0, sizeof(ci));
    ci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    ci.codeSize = size;
    ci.pCode = code;
    if (vkCreateShaderModule(r->device, &ci, NULL, out) != VK_SUCCESS) return false;
    return true;
}

#if defined(VK_EXT_debug_utils) || \
    (defined(__APPLE__) && defined(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME))
static bool instance_extension_available(const char *name) {
    uint32_t n = 0;
    if (vkEnumerateInstanceExtensionProperties(NULL, &n, NULL) != VK_SUCCESS || n == 0)
        return false;
    VkExtensionProperties *props =
        (VkExtensionProperties *)calloc(n, sizeof(VkExtensionProperties));
    if (!props) return false;
    bool found = false;
    if (vkEnumerateInstanceExtensionProperties(NULL, &n, props) == VK_SUCCESS) {
        for (uint32_t i = 0; i < n; i++) {
            if (strcmp(props[i].extensionName, name) == 0) {
                found = true;
                break;
            }
        }
    }
    free(props);
    return found;
}
#endif

#if defined(VK_EXT_debug_utils)
static bool instance_layer_available(const char *name) {
    uint32_t n = 0;
    if (vkEnumerateInstanceLayerProperties(&n, NULL) != VK_SUCCESS || n == 0) return false;
    VkLayerProperties *props = (VkLayerProperties *)calloc(n, sizeof(VkLayerProperties));
    if (!props) return false;
    bool found = false;
    if (vkEnumerateInstanceLayerProperties(&n, props) == VK_SUCCESS) {
        for (uint32_t i = 0; i < n; i++) {
            if (strcmp(props[i].layerName, name) == 0) {
                found = true;
                break;
            }
        }
    }
    free(props);
    return found;
}

static VKAPI_ATTR VkBool32 VKAPI_CALL vk_debug_callback(
    VkDebugUtilsMessageSeverityFlagBitsEXT severity, VkDebugUtilsMessageTypeFlagsEXT types,
    const VkDebugUtilsMessengerCallbackDataEXT *data, void *user_data) {
    (void)types;
    (void)user_data;
    const char *level =
        (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) ? "error" :
        (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) ? "warn" : "info";
    fprintf(stderr, "[spruce.vk][validation %s] %s\n", level,
            data && data->pMessage ? data->pMessage : "(no message)");
    return VK_FALSE;
}
#endif

static bool device_extension_available(VkPhysicalDevice phys, const char *name) {
    uint32_t n = 0;
    if (vkEnumerateDeviceExtensionProperties(phys, NULL, &n, NULL) != VK_SUCCESS || n == 0)
        return false;
    VkExtensionProperties *props =
        (VkExtensionProperties *)calloc(n, sizeof(VkExtensionProperties));
    if (!props) return false;
    bool found = false;
    if (vkEnumerateDeviceExtensionProperties(phys, NULL, &n, props) == VK_SUCCESS) {
        for (uint32_t i = 0; i < n; i++) {
            if (strcmp(props[i].extensionName, name) == 0) {
                found = true;
                break;
            }
        }
    }
    free(props);
    return found;
}

/* ---- instance / device / surface ------------------------------------------ */

static const char *platform_surface_extension(SpVkSurfaceType type) {
    if (type == SP_VK_SURFACE_OFFSCREEN) return NULL; /* no surface, no extensions */
#if defined(VK_USE_PLATFORM_MACOS_MVK)
    if (type == SP_VK_SURFACE_MACOS) return VK_KHR_MACOS_SURFACE_EXTENSION_NAME;
#endif
#if VK_USE_PLATFORM_WIN32_KHR
    if (type == SP_VK_SURFACE_WIN32) return VK_KHR_WIN32_SURFACE_EXTENSION_NAME;
#endif
#if defined(VK_USE_PLATFORM_WAYLAND_KHR)
    (void)type;
    return VK_KHR_WAYLAND_SURFACE_EXTENSION_NAME;
#else
    (void)type;
    return NULL; /* surface type not supported by this build */
#endif
}

static bool create_instance(SpVkRenderer *r, const SpVkSurfaceDesc *desc, char *err,
                            size_t err_size) {
    const char *exts[4];
    uint32_t ext_count = 0;
    if (desc->type != SP_VK_SURFACE_OFFSCREEN) {
        exts[ext_count++] = VK_KHR_SURFACE_EXTENSION_NAME;
        const char *plat = platform_surface_extension(desc->type);
        if (!plat) {
            set_err(err, err_size, "unsupported Vulkan surface type (%d)", (int)desc->type);
            return false;
        }
        exts[ext_count++] = plat;
    }

    VkApplicationInfo ai;
    memset(&ai, 0, sizeof(ai));
    ai.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    ai.pApplicationName = "Spruce";
    ai.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
    ai.pEngineName = "Spruce";
    ai.engineVersion = VK_MAKE_VERSION(0, 1, 0);
    ai.apiVersion = VK_API_VERSION_1_0;

    VkInstanceCreateInfo ci;
    memset(&ci, 0, sizeof(ci));
    ci.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ci.pApplicationInfo = &ai;
#if defined(__APPLE__) && defined(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME)
    /* MoltenVK is a portability driver: newer loaders only enumerate it when
     * portability enumeration is requested. */
    if (instance_extension_available(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME)) {
        exts[ext_count++] = VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME;
        ci.flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
    }
#endif
    const char *layers[1];
    bool enable_validation = false;
#if defined(VK_EXT_debug_utils)
    const char *venv = getenv("SPRUCE_VK_VALIDATION");
    if (venv && venv[0] && venv[0] != '0') {
        static const char *const validation_layer = "VK_LAYER_KHRONOS_validation";
        if (instance_layer_available(validation_layer) &&
            instance_extension_available(VK_EXT_DEBUG_UTILS_EXTENSION_NAME)) {
            layers[0] = validation_layer;
            ci.enabledLayerCount = 1;
            ci.ppEnabledLayerNames = layers;
            exts[ext_count++] = VK_EXT_DEBUG_UTILS_EXTENSION_NAME;
            enable_validation = true;
        } else {
            fprintf(stderr,
                    "[spruce.vk] SPRUCE_VK_VALIDATION set, but %s / %s is unavailable\n",
                    validation_layer, VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        }
    }
#endif
    (void)layers;
    (void)enable_validation;
    ci.enabledExtensionCount = ext_count;
    ci.ppEnabledExtensionNames = ext_count ? exts : NULL;

    VkResult res = vkCreateInstance(&ci, NULL, &r->instance);
    if (res != VK_SUCCESS) {
        set_err(err, err_size, "vkCreateInstance failed (VkResult %d)", (int)res);
        return false;
    }
#if defined(VK_EXT_debug_utils)
    if (enable_validation) {
        PFN_vkCreateDebugUtilsMessengerEXT create_messenger =
            (PFN_vkCreateDebugUtilsMessengerEXT)vkGetInstanceProcAddr(
                r->instance, "vkCreateDebugUtilsMessengerEXT");
        r->vkDestroyDebugUtilsMessengerEXT =
            (PFN_vkDestroyDebugUtilsMessengerEXT)vkGetInstanceProcAddr(
                r->instance, "vkDestroyDebugUtilsMessengerEXT");
        if (create_messenger && r->vkDestroyDebugUtilsMessengerEXT) {
            VkDebugUtilsMessengerCreateInfoEXT dmci;
            memset(&dmci, 0, sizeof(dmci));
            dmci.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
            dmci.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                                   VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
            dmci.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                               VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                               VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
            dmci.pfnUserCallback = vk_debug_callback;
            if (create_messenger(r->instance, &dmci, NULL, &r->debug_messenger) !=
                VK_SUCCESS) {
                r->debug_messenger = VK_NULL_HANDLE;
            }
        }
    }
#endif
    return true;
}

static bool create_surface(SpVkRenderer *r, const SpVkSurfaceDesc *desc, char *err,
                           size_t err_size) {
    if (desc->type == SP_VK_SURFACE_OFFSCREEN) {
        r->offscreen = true;
        return true;
    }
    VkResult res = VK_ERROR_INITIALIZATION_FAILED;
#if defined(VK_USE_PLATFORM_WAYLAND_KHR)
    if (desc->type == SP_VK_SURFACE_WAYLAND) {
        VkWaylandSurfaceCreateInfoKHR ci;
        memset(&ci, 0, sizeof(ci));
        ci.sType = VK_STRUCTURE_TYPE_WAYLAND_SURFACE_CREATE_INFO_KHR;
        ci.display = (struct wl_display *)desc->display;
        ci.surface = (struct wl_surface *)desc->window;
        res = vkCreateWaylandSurfaceKHR(r->instance, &ci, NULL, &r->surface);
    } else
#endif
#if defined(VK_USE_PLATFORM_MACOS_MVK)
    if (desc->type == SP_VK_SURFACE_MACOS) {
        VkMacOSSurfaceCreateInfoMVK ci;
        memset(&ci, 0, sizeof(ci));
        ci.sType = VK_STRUCTURE_TYPE_MACOS_SURFACE_CREATE_INFO_MVK;
        ci.pLayer = desc->window; /* CAMetalLayer* from sp_window_native_surface() */
        res = vkCreateMacOSSurfaceMVK(r->instance, &ci, NULL, &r->surface);
    } else
#endif
#if VK_USE_PLATFORM_WIN32_KHR
    if (desc->type == SP_VK_SURFACE_WIN32) {
        VkWin32SurfaceCreateInfoKHR ci;
        memset(&ci, 0, sizeof(ci));
        ci.sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
        ci.hinstance = (HINSTANCE)desc->display;
        ci.hwnd = (HWND)desc->window;
        res = vkCreateWin32SurfaceKHR(r->instance, &ci, NULL, &r->surface);
    } else
#endif
    {
        /* surface type not supported by this build */
    }
    if (res != VK_SUCCESS) {
        set_err(err, err_size, "failed to create Vulkan window surface (VkResult %d)", (int)res);
        return false;
    }
    return true;
}

static int device_type_rank(VkPhysicalDeviceType type) {
    switch (type) {
    case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: return 4;
    case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: return 3;
    case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU: return 2;
    case VK_PHYSICAL_DEVICE_TYPE_CPU: return 1;
    default: return 0;
    }
}

static bool pick_physical_device(SpVkRenderer *r, char *err, size_t err_size) {
    uint32_t count = 0;
    vkEnumeratePhysicalDevices(r->instance, &count, NULL);
    if (count == 0) {
        set_err(err, err_size, "no Vulkan-capable physical devices found");
        return false;
    }
    VkPhysicalDevice *devs = (VkPhysicalDevice *)calloc(count, sizeof(VkPhysicalDevice));
    if (!devs) return false;
    VkResult eres = vkEnumeratePhysicalDevices(r->instance, &count, devs);
    if (eres != VK_SUCCESS && eres != VK_INCOMPLETE) {
        free(devs);
        set_err(err, err_size, "vkEnumeratePhysicalDevices failed (%d)", (int)eres);
        return false;
    }

    VkPhysicalDevice best_phys = VK_NULL_HANDLE;
    uint32_t best_family = 0;
    int best_rank = -1;
    for (uint32_t d = 0; d < count; d++) {
        VkPhysicalDevice pd = devs[d];
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(pd, &props);
        int rank = device_type_rank(props.deviceType);
        if (rank <= best_rank) continue;
        uint32_t qcount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(pd, &qcount, NULL);
        VkQueueFamilyProperties *qs =
            (VkQueueFamilyProperties *)calloc(qcount, sizeof(VkQueueFamilyProperties));
        if (!qs) continue;
        vkGetPhysicalDeviceQueueFamilyProperties(pd, &qcount, qs);
        for (uint32_t q = 0; q < qcount; q++) {
            if (!(qs[q].queueFlags & VK_QUEUE_GRAPHICS_BIT)) continue;
            if (!r->offscreen) {
                /* Present support and swapchain capabilities only matter for
                 * window surfaces; offscreen targets skip them. */
                VkBool32 present = VK_FALSE;
                if (vkGetPhysicalDeviceSurfaceSupportKHR(pd, q, r->surface, &present) != VK_SUCCESS)
                    continue;
                if (!present) continue;
                uint32_t fcount = 0, mcount = 0;
                vkGetPhysicalDeviceSurfaceFormatsKHR(pd, r->surface, &fcount, NULL);
                vkGetPhysicalDeviceSurfacePresentModesKHR(pd, r->surface, &mcount, NULL);
                if (fcount == 0 || mcount == 0) continue;
            }
            best_phys = pd;
            best_family = q;
            best_rank = rank;
            break;
        }
        free(qs);
    }
    free(devs);
    if (best_phys == VK_NULL_HANDLE) {
        set_err(err, err_size,
                "no Vulkan device with a suitable graphics/present queue and swapchain support");
        return false;
    }
    r->phys = best_phys;
    r->queue_family = best_family;
    return true;
}

static bool create_device(SpVkRenderer *r, char *err, size_t err_size) {
    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci;
    memset(&qci, 0, sizeof(qci));
    qci.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    qci.queueFamilyIndex = r->queue_family;
    qci.queueCount = 1;
    qci.pQueuePriorities = &prio;

    const char *exts[2];
    uint32_t ext_count = 0;
    if (!r->offscreen) {
        if (!device_extension_available(r->phys, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) {
            set_err(err, err_size, "Vulkan device lacks %s", VK_KHR_SWAPCHAIN_EXTENSION_NAME);
            return false;
        }
        exts[ext_count++] = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    }
#if defined(VK_KHR_PORTABILITY_SUBSET_EXTENSION_NAME)
    /* Portability drivers (e.g. MoltenVK) require this extension to be enabled
     * when they advertise it. */
    if (device_extension_available(r->phys, VK_KHR_PORTABILITY_SUBSET_EXTENSION_NAME))
        exts[ext_count++] = VK_KHR_PORTABILITY_SUBSET_EXTENSION_NAME;
#endif

    VkDeviceCreateInfo ci;
    memset(&ci, 0, sizeof(ci));
    ci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    ci.queueCreateInfoCount = 1;
    ci.pQueueCreateInfos = &qci;
    ci.enabledExtensionCount = ext_count;
    ci.ppEnabledExtensionNames = ext_count ? exts : NULL;
    if (vkCreateDevice(r->phys, &ci, NULL, &r->device) != VK_SUCCESS) {
        set_err(err, err_size, "vkCreateDevice failed");
        return false;
    }
    vkGetDeviceQueue(r->device, r->queue_family, 0, &r->queue);
    return true;
}

static bool pick_surface_format(SpVkRenderer *r) {
    if (r->offscreen) {
        /* Same preference order as the swapchain path below: straight
         * 8-bit BGRA UNORM, blending in UNORM space. */
        r->swap_format = VK_FORMAT_B8G8R8A8_UNORM;
        return true;
    }
    uint32_t count = 0;
    if (vkGetPhysicalDeviceSurfaceFormatsKHR(r->phys, r->surface, &count, NULL) != VK_SUCCESS ||
        count == 0)
        return false;
    VkSurfaceFormatKHR *fmts = (VkSurfaceFormatKHR *)calloc(count, sizeof(VkSurfaceFormatKHR));
    if (!fmts) return false;
    VkResult fres = vkGetPhysicalDeviceSurfaceFormatsKHR(r->phys, r->surface, &count, fmts);
    if (fres != VK_SUCCESS && fres != VK_INCOMPLETE) {
        free(fmts);
        return false;
    }
    /* Vulkan 1.0: a single VK_FORMAT_UNDEFINED entry means the surface has no
     * preferred format and any supported format may be used. */
    if (count == 1 && fmts[0].format == VK_FORMAT_UNDEFINED &&
        fmts[0].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
        fmts[0].format = VK_FORMAT_B8G8R8A8_UNORM;
    }
    /* Only accept straight 8-bit UNORM formats with the sRGB nonlinear color
     * space: blending happens in UNORM space because the UI colors are already
     * display-referred, and the Metal backend uses the same math. An SRGB
     * swapchain format would blend in linear space and diverge. */
    static const VkFormat prefs[] = {
        VK_FORMAT_B8G8R8A8_UNORM,
        VK_FORMAT_R8G8B8A8_UNORM,
    };
    bool ok = false;
    for (size_t p = 0; p < sizeof(prefs) / sizeof(prefs[0]) && !ok; p++) {
        for (uint32_t i = 0; i < count; i++) {
            if (fmts[i].format == prefs[p] &&
                fmts[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
                r->swap_format = fmts[i].format;
                ok = true;
                break;
            }
        }
    }
    free(fmts);
    return ok;
}

/* ---- render pass / pipelines ---------------------------------------------- */

static bool create_render_pass_with_final(SpVkRenderer *r, VkImageLayout final_layout,
                                          VkRenderPass *out) {
    VkAttachmentDescription att;
    memset(&att, 0, sizeof(att));
    att.format = r->swap_format;
    att.samples = VK_SAMPLE_COUNT_1_BIT;
    att.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    att.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    att.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    att.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    att.finalLayout = final_layout;

    VkAttachmentReference ref;
    ref.attachment = 0;
    ref.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    VkSubpassDescription sub;
    memset(&sub, 0, sizeof(sub));
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1;
    sub.pColorAttachments = &ref;

    VkSubpassDependency dep;
    memset(&dep, 0, sizeof(dep));
    dep.srcSubpass = VK_SUBPASS_EXTERNAL;
    dep.dstSubpass = 0;
    dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep.srcAccessMask = 0;
    dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

    VkRenderPassCreateInfo ci;
    memset(&ci, 0, sizeof(ci));
    ci.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    ci.attachmentCount = 1;
    ci.pAttachments = &att;
    ci.subpassCount = 1;
    ci.pSubpasses = &sub;
    ci.dependencyCount = 1;
    ci.pDependencies = &dep;
    return vkCreateRenderPass(r->device, &ci, NULL, out) == VK_SUCCESS;
}

/* Attachment descriptions are identical, so pipelines are compatible with
 * both passes (finalLayout is excluded from render-pass compatibility). */
static bool create_render_pass(SpVkRenderer *r) {
    if (!create_render_pass_with_final(r, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, &r->render_pass))
        return false;
    if (!create_render_pass_with_final(r, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                       &r->render_pass_off)) {
        vkDestroyRenderPass(r->device, r->render_pass, NULL);
        r->render_pass = VK_NULL_HANDLE;
        return false;
    }
    return true;
}

static bool create_pipeline_layout(SpVkRenderer *r) {
    if (!r->set_layout) {
        VkDescriptorSetLayoutBinding b;
        memset(&b, 0, sizeof(b));
        b.binding = 0;
        b.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        b.descriptorCount = 1;
        b.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        VkDescriptorSetLayoutCreateInfo ci;
        memset(&ci, 0, sizeof(ci));
        ci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        ci.bindingCount = 1;
        ci.pBindings = &b;
        if (vkCreateDescriptorSetLayout(r->device, &ci, NULL, &r->set_layout) != VK_SUCCESS)
            return false;

        VkDescriptorPoolSize psz;
        psz.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        psz.descriptorCount = 1;
        VkDescriptorPoolCreateInfo pci;
        memset(&pci, 0, sizeof(pci));
        pci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        pci.maxSets = 1;
        pci.poolSizeCount = 1;
        pci.pPoolSizes = &psz;
        if (vkCreateDescriptorPool(r->device, &pci, NULL, &r->desc_pool) != VK_SUCCESS)
            return false;

        VkDescriptorSetAllocateInfo ai;
        memset(&ai, 0, sizeof(ai));
        ai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        ai.descriptorPool = r->desc_pool;
        ai.descriptorSetCount = 1;
        ai.pSetLayouts = &r->set_layout;
        if (vkAllocateDescriptorSets(r->device, &ai, &r->desc_set) != VK_SUCCESS) return false;
    }

    VkPushConstantRange pcr;
    pcr.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    pcr.offset = 0;
    pcr.size = 4 * sizeof(float);

    VkPipelineLayoutCreateInfo ci;
    memset(&ci, 0, sizeof(ci));
    ci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    ci.setLayoutCount = 1;
    ci.pSetLayouts = &r->set_layout;
    ci.pushConstantRangeCount = 1;
    ci.pPushConstantRanges = &pcr;
    return vkCreatePipelineLayout(r->device, &ci, NULL, &r->pipe_layout) == VK_SUCCESS;
}

static bool create_graphics_pipeline(SpVkRenderer *r, VkPipeline *out, const uint32_t *vcode,
                                     size_t vsize, const uint32_t *fcode, size_t fsize,
                                     uint32_t stride, const VkVertexInputAttributeDescription *attrs,
                                     uint32_t attr_count) {
    VkShaderModule vs = VK_NULL_HANDLE, fs = VK_NULL_HANDLE;
    if (!make_shader_module(r, vcode, vsize, &vs)) return false;
    if (!make_shader_module(r, fcode, fsize, &fs)) {
        vkDestroyShaderModule(r->device, vs, NULL);
        return false;
    }

    VkPipelineShaderStageCreateInfo stages[2];
    memset(stages, 0, sizeof(stages));
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vs;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fs;
    stages[1].pName = "main";

    VkVertexInputBindingDescription bind;
    bind.binding = 0;
    bind.stride = stride;
    bind.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

    VkPipelineVertexInputStateCreateInfo vin;
    memset(&vin, 0, sizeof(vin));
    vin.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vin.vertexBindingDescriptionCount = 1;
    vin.pVertexBindingDescriptions = &bind;
    vin.vertexAttributeDescriptionCount = attr_count;
    vin.pVertexAttributeDescriptions = attrs;

    VkPipelineInputAssemblyStateCreateInfo ia;
    memset(&ia, 0, sizeof(ia));
    ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo vp;
    memset(&vp, 0, sizeof(vp));
    vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    vp.viewportCount = 1;
    vp.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rs;
    memset(&rs, 0, sizeof(rs));
    rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo ms;
    memset(&ms, 0, sizeof(ms));
    ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineColorBlendAttachmentState ba;
    memset(&ba, 0, sizeof(ba));
    ba.blendEnable = VK_TRUE;
    ba.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    ba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    ba.colorBlendOp = VK_BLEND_OP_ADD;
    ba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    ba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    ba.alphaBlendOp = VK_BLEND_OP_ADD;
    ba.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

    VkPipelineColorBlendStateCreateInfo cb;
    memset(&cb, 0, sizeof(cb));
    cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    cb.attachmentCount = 1;
    cb.pAttachments = &ba;

    VkDynamicState dyn_states[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo ds;
    memset(&ds, 0, sizeof(ds));
    ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    ds.dynamicStateCount = 2;
    ds.pDynamicStates = dyn_states;

    VkGraphicsPipelineCreateInfo ci;
    memset(&ci, 0, sizeof(ci));
    ci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    ci.stageCount = 2;
    ci.pStages = stages;
    ci.pVertexInputState = &vin;
    ci.pInputAssemblyState = &ia;
    ci.pViewportState = &vp;
    ci.pRasterizationState = &rs;
    ci.pMultisampleState = &ms;
    ci.pColorBlendState = &cb;
    ci.pDynamicState = &ds;
    ci.layout = r->pipe_layout;
    ci.renderPass = r->render_pass;
    ci.subpass = 0;

    VkResult res = vkCreateGraphicsPipelines(r->device, VK_NULL_HANDLE, 1, &ci, NULL, out);
    vkDestroyShaderModule(r->device, vs, NULL);
    vkDestroyShaderModule(r->device, fs, NULL);
    return res == VK_SUCCESS;
}

static bool create_pipelines(SpVkRenderer *r) {
    if (!create_pipeline_layout(r)) return false;

    VkVertexInputAttributeDescription shape_attrs[12];
    memset(shape_attrs, 0, sizeof(shape_attrs));
    const VkFormat f2 = VK_FORMAT_R32G32_SFLOAT;
    const VkFormat f1 = VK_FORMAT_R32_SFLOAT;
    const VkFormat f4 = VK_FORMAT_R8G8B8A8_UNORM;
    shape_attrs[0] = (VkVertexInputAttributeDescription){ 0, 0, f2, (uint32_t)offsetof(SpShapeVertex, x) };
    shape_attrs[1] = (VkVertexInputAttributeDescription){ 1, 0, f2, (uint32_t)offsetof(SpShapeVertex, lx) };
    shape_attrs[2] = (VkVertexInputAttributeDescription){ 2, 0, f2, (uint32_t)offsetof(SpShapeVertex, hx) };
    shape_attrs[3] = (VkVertexInputAttributeDescription){ 3, 0, f4, (uint32_t)offsetof(SpShapeVertex, color) };
    shape_attrs[4] = (VkVertexInputAttributeDescription){ 4, 0, f4, (uint32_t)offsetof(SpShapeVertex, color2) };
    shape_attrs[5] = (VkVertexInputAttributeDescription){ 5, 0, f4, (uint32_t)offsetof(SpShapeVertex, border_color) };
    shape_attrs[6] = (VkVertexInputAttributeDescription){ 6, 0, f1, (uint32_t)offsetof(SpShapeVertex, radius) };
    shape_attrs[7] = (VkVertexInputAttributeDescription){ 7, 0, f1, (uint32_t)offsetof(SpShapeVertex, softness) };
    shape_attrs[8] = (VkVertexInputAttributeDescription){ 8, 0, f1, (uint32_t)offsetof(SpShapeVertex, border) };
    shape_attrs[9] = (VkVertexInputAttributeDescription){ 9, 0, f1, (uint32_t)offsetof(SpShapeVertex, kind) };
    shape_attrs[10] = (VkVertexInputAttributeDescription){ 10, 0, f1, (uint32_t)offsetof(SpShapeVertex, start_angle) };
    shape_attrs[11] = (VkVertexInputAttributeDescription){ 11, 0, f1, (uint32_t)offsetof(SpShapeVertex, sweep_angle) };
    if (!create_graphics_pipeline(r, &r->pipe_shape, spv_ui_shape_vert,
                                  sizeof(spv_ui_shape_vert), spv_ui_shape_frag,
                                  sizeof(spv_ui_shape_frag), (uint32_t)sizeof(SpShapeVertex),
                                  shape_attrs, 12))
        return false;

    VkVertexInputAttributeDescription text_attrs[3];
    memset(text_attrs, 0, sizeof(text_attrs));
    text_attrs[0] = (VkVertexInputAttributeDescription){ 0, 0, f2, (uint32_t)offsetof(SpTextVertex, x) };
    text_attrs[1] = (VkVertexInputAttributeDescription){ 1, 0, f2, (uint32_t)offsetof(SpTextVertex, u) };
    text_attrs[2] = (VkVertexInputAttributeDescription){ 2, 0, f4, (uint32_t)offsetof(SpTextVertex, color) };
    if (!create_graphics_pipeline(r, &r->pipe_text, spv_ui_text_vert, sizeof(spv_ui_text_vert),
                                  spv_ui_text_frag, sizeof(spv_ui_text_frag),
                                  (uint32_t)sizeof(SpTextVertex), text_attrs, 3))
        return false;
    return true;
}

/* ---- swapchain ------------------------------------------------------------ */

static void destroy_swapchain_resources(SpVkRenderer *r) {
    if (r->device) {
        for (uint32_t i = 0; i < r->image_count; i++) {
            if (r->fbs && r->fbs[i]) vkDestroyFramebuffer(r->device, r->fbs[i], NULL);
            if (r->views && r->views[i]) vkDestroyImageView(r->device, r->views[i], NULL);
            if (r->render_finished && r->render_finished[i])
                vkDestroySemaphore(r->device, r->render_finished[i], NULL);
        }
        if (r->swapchain) vkDestroySwapchainKHR(r->device, r->swapchain, NULL);
    }
    free(r->images);
    free(r->views);
    free(r->fbs);
    free(r->render_finished);
    r->images = NULL;
    r->views = NULL;
    r->fbs = NULL;
    r->render_finished = NULL;
    r->image_count = 0;
    r->swapchain = VK_NULL_HANDLE;
    r->extent.width = 0;
    r->extent.height = 0;
}

static bool create_swapchain_resources(SpVkRenderer *r, uint32_t want_w, uint32_t want_h) {
    VkSurfaceCapabilitiesKHR caps;
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(r->phys, r->surface, &caps) != VK_SUCCESS)
        return false;

    VkExtent2D ext;
    if (caps.currentExtent.width != UINT32_MAX) {
        ext = caps.currentExtent;
    } else {
        ext.width = want_w;
        ext.height = want_h;
        if (ext.width < caps.minImageExtent.width) ext.width = caps.minImageExtent.width;
        if (ext.width > caps.maxImageExtent.width) ext.width = caps.maxImageExtent.width;
        if (ext.height < caps.minImageExtent.height) ext.height = caps.minImageExtent.height;
        if (ext.height > caps.maxImageExtent.height) ext.height = caps.maxImageExtent.height;
    }
    if (ext.width == 0 || ext.height == 0) return false;

    uint32_t count = caps.minImageCount + 1;
    if (caps.maxImageCount > 0 && count > caps.maxImageCount) count = caps.maxImageCount;

    VkCompositeAlphaFlagBitsKHR ca = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    if (!(caps.supportedCompositeAlpha & ca)) {
        static const VkCompositeAlphaFlagBitsKHR alts[] = {
            VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR,
            VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
            VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
        };
        ca = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
        for (size_t i = 0; i < sizeof(alts) / sizeof(alts[0]); i++) {
            if (caps.supportedCompositeAlpha & alts[i]) {
                ca = alts[i];
                break;
            }
        }
    }

    VkSwapchainCreateInfoKHR ci;
    memset(&ci, 0, sizeof(ci));
    ci.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    ci.surface = r->surface;
    ci.minImageCount = count;
    ci.imageFormat = r->swap_format;
    ci.imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    ci.imageExtent = ext;
    ci.imageArrayLayers = 1;
    ci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ci.preTransform = caps.currentTransform;
    ci.compositeAlpha = ca;
    ci.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    ci.clipped = VK_TRUE;
    ci.oldSwapchain = VK_NULL_HANDLE;

    if (vkCreateSwapchainKHR(r->device, &ci, NULL, &r->swapchain) != VK_SUCCESS) return false;

    uint32_t n = 0;
    VkResult ires = vkGetSwapchainImagesKHR(r->device, r->swapchain, &n, NULL);
    if ((ires != VK_SUCCESS && ires != VK_INCOMPLETE) || n == 0) {
        vkDestroySwapchainKHR(r->device, r->swapchain, NULL);
        r->swapchain = VK_NULL_HANDLE;
        return false;
    }
    r->images = (VkImage *)calloc(n, sizeof(VkImage));
    r->views = (VkImageView *)calloc(n, sizeof(VkImageView));
    r->fbs = (VkFramebuffer *)calloc(n, sizeof(VkFramebuffer));
    r->render_finished = (VkSemaphore *)calloc(n, sizeof(VkSemaphore));
    if (!r->images || !r->views || !r->fbs || !r->render_finished) {
        free(r->images);
        free(r->views);
        free(r->fbs);
        free(r->render_finished);
        r->images = NULL;
        r->views = NULL;
        r->fbs = NULL;
        r->render_finished = NULL;
        vkDestroySwapchainKHR(r->device, r->swapchain, NULL);
        r->swapchain = VK_NULL_HANDLE;
        return false;
    }
    r->image_count = n;
    uint32_t got = n;
    VkResult ires2 = vkGetSwapchainImagesKHR(r->device, r->swapchain, &got, r->images);
    if ((ires2 != VK_SUCCESS && ires2 != VK_INCOMPLETE) || got != n) goto fail;

    VkSemaphoreCreateInfo sci;
    memset(&sci, 0, sizeof(sci));
    sci.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

    for (uint32_t i = 0; i < r->image_count; i++) {
        VkImageViewCreateInfo vci;
        memset(&vci, 0, sizeof(vci));
        vci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        vci.image = r->images[i];
        vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vci.format = r->swap_format;
        vci.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        vci.subresourceRange.levelCount = 1;
        vci.subresourceRange.layerCount = 1;
        if (vkCreateImageView(r->device, &vci, NULL, &r->views[i]) != VK_SUCCESS) goto fail;

        VkFramebufferCreateInfo fbi;
        memset(&fbi, 0, sizeof(fbi));
        fbi.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        fbi.renderPass = r->render_pass;
        fbi.attachmentCount = 1;
        fbi.pAttachments = &r->views[i];
        fbi.width = ext.width;
        fbi.height = ext.height;
        fbi.layers = 1;
        if (vkCreateFramebuffer(r->device, &fbi, NULL, &r->fbs[i]) != VK_SUCCESS) goto fail;

        if (vkCreateSemaphore(r->device, &sci, NULL, &r->render_finished[i]) != VK_SUCCESS)
            goto fail;
    }

    r->extent = ext;
    return true;

fail:
    destroy_swapchain_resources(r);
    return false;
}

static bool recreate_swapchain(SpVkRenderer *r, uint32_t want_w, uint32_t want_h) {
    vkDeviceWaitIdle(r->device);
    r->submitted = false;
    destroy_swapchain_resources(r);
    r->swapchain_dirty = false;
    if (!create_swapchain_resources(r, want_w, want_h)) {
        fprintf(stderr, "[spruce.vk] failed to create swapchain (%ux%u)\n", want_w, want_h);
        return false;
    }
    return true;
}

/* ---- offscreen render target (parity/golden rendering) --------------------- */

static void destroy_offscreen(SpVkRenderer *r) {
    if (!r->device) return;
    if (r->off_fb) vkDestroyFramebuffer(r->device, r->off_fb, NULL);
    if (r->off_view) vkDestroyImageView(r->device, r->off_view, NULL);
    if (r->off_image) vkDestroyImage(r->device, r->off_image, NULL);
    if (r->off_mem) vkFreeMemory(r->device, r->off_mem, NULL);
    r->off_fb = VK_NULL_HANDLE;
    r->off_view = VK_NULL_HANDLE;
    r->off_image = VK_NULL_HANDLE;
    r->off_mem = VK_NULL_HANDLE;
}

static bool recreate_offscreen(SpVkRenderer *r, uint32_t w, uint32_t h) {
    if (w == 0 || h == 0) return false;
    vkDeviceWaitIdle(r->device);
    r->submitted = false;
    buf_free(r, &r->readback);
    destroy_offscreen(r);
    r->swapchain_dirty = false;

    VkImageCreateInfo ici;
    memset(&ici, 0, sizeof(ici));
    ici.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    ici.imageType = VK_IMAGE_TYPE_2D;
    ici.format = r->swap_format;
    ici.extent.width = w;
    ici.extent.height = h;
    ici.extent.depth = 1;
    ici.mipLevels = 1;
    ici.arrayLayers = 1;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(r->device, &ici, NULL, &r->off_image) != VK_SUCCESS) goto fail;

    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(r->device, r->off_image, &req);
    uint32_t ti = find_mem_type(r, req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (ti == UINT32_MAX) ti = find_mem_type(r, req.memoryTypeBits, 0);
    if (ti == UINT32_MAX) goto fail;
    VkMemoryAllocateInfo mai;
    memset(&mai, 0, sizeof(mai));
    mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = ti;
    if (vkAllocateMemory(r->device, &mai, NULL, &r->off_mem) != VK_SUCCESS) goto fail;
    if (vkBindImageMemory(r->device, r->off_image, r->off_mem, 0) != VK_SUCCESS) goto fail;

    VkImageViewCreateInfo vci;
    memset(&vci, 0, sizeof(vci));
    vci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    vci.image = r->off_image;
    vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vci.format = r->swap_format;
    vci.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    vci.subresourceRange.levelCount = 1;
    vci.subresourceRange.layerCount = 1;
    if (vkCreateImageView(r->device, &vci, NULL, &r->off_view) != VK_SUCCESS) goto fail;

    VkFramebufferCreateInfo fbi;
    memset(&fbi, 0, sizeof(fbi));
    fbi.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    fbi.renderPass = r->render_pass_off;
    fbi.attachmentCount = 1;
    fbi.pAttachments = &r->off_view;
    fbi.width = w;
    fbi.height = h;
    fbi.layers = 1;
    if (vkCreateFramebuffer(r->device, &fbi, NULL, &r->off_fb) != VK_SUCCESS) goto fail;

    r->extent.width = w;
    r->extent.height = h;
    return true;

fail:
    destroy_offscreen(r);
    return false;
}

/* ---- atlas texture -------------------------------------------------------- */

static void destroy_atlas_texture(SpVkRenderer *r) {
    if (!r->device) return;
    if (r->atlas_view) vkDestroyImageView(r->device, r->atlas_view, NULL);
    if (r->atlas_image) vkDestroyImage(r->device, r->atlas_image, NULL);
    if (r->atlas_mem) vkFreeMemory(r->device, r->atlas_mem, NULL);
    if (r->sampler) vkDestroySampler(r->device, r->sampler, NULL);
    r->atlas_view = VK_NULL_HANDLE;
    r->atlas_image = VK_NULL_HANDLE;
    r->atlas_mem = VK_NULL_HANDLE;
    r->sampler = VK_NULL_HANDLE;
    r->atlas_w = r->atlas_h = 0;
    r->atlas_ready = false;
    r->atlas_pending = false;
    r->atlas_gen = 0;
    r->atlas_pending_gen = 0;
}

static bool create_atlas_texture(SpVkRenderer *r, uint32_t w, uint32_t h) {
    destroy_atlas_texture(r);

    VkImageCreateInfo ici;
    memset(&ici, 0, sizeof(ici));
    ici.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    ici.imageType = VK_IMAGE_TYPE_2D;
    ici.format = VK_FORMAT_R8_UNORM;
    ici.extent.width = w;
    ici.extent.height = h;
    ici.extent.depth = 1;
    ici.mipLevels = 1;
    ici.arrayLayers = 1;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(r->device, &ici, NULL, &r->atlas_image) != VK_SUCCESS) return false;

    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(r->device, r->atlas_image, &req);
    uint32_t ti = find_mem_type(r, req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (ti == UINT32_MAX) ti = find_mem_type(r, req.memoryTypeBits, 0);
    if (ti == UINT32_MAX) goto fail;
    VkMemoryAllocateInfo mai;
    memset(&mai, 0, sizeof(mai));
    mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = ti;
    if (vkAllocateMemory(r->device, &mai, NULL, &r->atlas_mem) != VK_SUCCESS) goto fail;
    if (vkBindImageMemory(r->device, r->atlas_image, r->atlas_mem, 0) != VK_SUCCESS) goto fail;

    VkImageViewCreateInfo vci;
    memset(&vci, 0, sizeof(vci));
    vci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    vci.image = r->atlas_image;
    vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vci.format = VK_FORMAT_R8_UNORM;
    vci.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    vci.subresourceRange.levelCount = 1;
    vci.subresourceRange.layerCount = 1;
    if (vkCreateImageView(r->device, &vci, NULL, &r->atlas_view) != VK_SUCCESS) goto fail;

    VkSamplerCreateInfo sci;
    memset(&sci, 0, sizeof(sci));
    sci.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sci.magFilter = VK_FILTER_LINEAR;
    sci.minFilter = VK_FILTER_LINEAR;
    sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sci.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sci.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (vkCreateSampler(r->device, &sci, NULL, &r->sampler) != VK_SUCCESS) goto fail;

    VkDescriptorImageInfo ii;
    ii.sampler = r->sampler;
    ii.imageView = r->atlas_view;
    ii.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkWriteDescriptorSet wd;
    memset(&wd, 0, sizeof(wd));
    wd.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    wd.dstSet = r->desc_set;
    wd.dstBinding = 0;
    wd.descriptorCount = 1;
    wd.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    wd.pImageInfo = &ii;
    vkUpdateDescriptorSets(r->device, 1, &wd, 0, NULL);

    r->atlas_w = w;
    r->atlas_h = h;
    r->atlas_ready = false;
    r->atlas_pending = false;
    return true;

fail:
    destroy_atlas_texture(r);
    return false;
}

/* Stage the atlas in host-visible memory and record the transfer into this
 * frame's command buffer, avoiding a separate submit + vkQueueWaitIdle. */
static bool stage_atlas(SpVkRenderer *r, const SpAtlas *atlas) {
    if (!atlas || !atlas->pixels || atlas->width == 0 || atlas->height == 0) return false;
    if (r->atlas_ready && r->atlas_gen == atlas->generation && r->atlas_w == atlas->width &&
        r->atlas_h == atlas->height && !r->atlas_pending)
        return true;
    if (!r->atlas_image || r->atlas_w != atlas->width || r->atlas_h != atlas->height) {
        if (!create_atlas_texture(r, atlas->width, atlas->height)) return false;
    }
    VkDeviceSize bytes = (VkDeviceSize)atlas->width * atlas->height;
    if (!ensure_buf(r, &r->upload, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true)) return false;
    memcpy(r->upload.mapped, atlas->pixels, (size_t)bytes);
    r->atlas_pending = true;
    r->atlas_pending_gen = atlas->generation;
    return true;
}

static void record_atlas_upload(SpVkRenderer *r, VkCommandBuffer cmd) {
    VkImageMemoryBarrier b;
    memset(&b, 0, sizeof(b));
    b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    b.oldLayout = r->atlas_ready ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
                                 : VK_IMAGE_LAYOUT_UNDEFINED;
    b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = r->atlas_image;
    b.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    b.subresourceRange.levelCount = 1;
    b.subresourceRange.layerCount = 1;
    b.srcAccessMask = r->atlas_ready ? VK_ACCESS_SHADER_READ_BIT : 0;
    b.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier(cmd,
                         r->atlas_ready ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT
                                        : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b);

    VkBufferImageCopy region;
    memset(&region, 0, sizeof(region));
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.layerCount = 1;
    region.imageExtent.width = r->atlas_w;
    region.imageExtent.height = r->atlas_h;
    region.imageExtent.depth = 1;
    vkCmdCopyBufferToImage(cmd, r->upload.buf, r->atlas_image,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

    b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    b.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, NULL, 0, NULL, 1, &b);
}

static void commit_atlas_upload(SpVkRenderer *r) {
    if (!r->atlas_pending) return;
    r->atlas_ready = true;
    r->atlas_gen = r->atlas_pending_gen;
    r->atlas_pending = false;
}

/* ---- public API ----------------------------------------------------------- */

SpVkRenderer *sp_vk_create(const SpVkSurfaceDesc *surface, char *err, size_t err_size) {
    if (err && err_size) err[0] = '\0';
    if (!surface || (surface->type != SP_VK_SURFACE_OFFSCREEN &&
                     (!surface->display || !surface->window))) {
        set_err(err, err_size, "invalid surface descriptor");
        return NULL;
    }
    SpVkRenderer *r = (SpVkRenderer *)calloc(1, sizeof(SpVkRenderer));
    if (!r) return NULL;
    r->offscreen = (surface->type == SP_VK_SURFACE_OFFSCREEN);

    char msg[256] = { 0 };
    if (!create_instance(r, surface, msg, sizeof(msg)) ||
        !create_surface(r, surface, msg, sizeof(msg)) ||
        !pick_physical_device(r, msg, sizeof(msg))) {
        set_err(err, err_size, "%s", msg);
        sp_vk_destroy(r);
        return NULL;
    }
    if (!pick_surface_format(r)) {
        set_err(err, err_size,
                "no supported surface format (need 8-bit UNORM with sRGB color space)");
        sp_vk_destroy(r);
        return NULL;
    }
    if (!create_device(r, msg, sizeof(msg))) {
        set_err(err, err_size, "%s", msg);
        sp_vk_destroy(r);
        return NULL;
    }
    if (!create_render_pass(r) || !create_pipelines(r)) {
        set_err(err, err_size, "failed to create render pass/pipelines");
        sp_vk_destroy(r);
        return NULL;
    }

    VkCommandPoolCreateInfo cpci;
    memset(&cpci, 0, sizeof(cpci));
    cpci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    cpci.queueFamilyIndex = r->queue_family;
    if (vkCreateCommandPool(r->device, &cpci, NULL, &r->cmd_pool) != VK_SUCCESS) {
        set_err(err, err_size, "vkCreateCommandPool failed");
        sp_vk_destroy(r);
        return NULL;
    }
    VkCommandBufferAllocateInfo cbai;
    memset(&cbai, 0, sizeof(cbai));
    cbai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    cbai.commandPool = r->cmd_pool;
    cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cbai.commandBufferCount = 1;
    if (vkAllocateCommandBuffers(r->device, &cbai, &r->cmd) != VK_SUCCESS) {
        set_err(err, err_size, "vkAllocateCommandBuffers failed");
        sp_vk_destroy(r);
        return NULL;
    }
    VkFenceCreateInfo fci;
    memset(&fci, 0, sizeof(fci));
    fci.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    if (vkCreateFence(r->device, &fci, NULL, &r->fence) != VK_SUCCESS) {
        set_err(err, err_size, "vkCreateFence failed");
        sp_vk_destroy(r);
        return NULL;
    }
    VkSemaphoreCreateInfo sci;
    memset(&sci, 0, sizeof(sci));
    sci.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    if (vkCreateSemaphore(r->device, &sci, NULL, &r->image_available) != VK_SUCCESS) {
        set_err(err, err_size, "vkCreateSemaphore failed");
        sp_vk_destroy(r);
        return NULL;
    }
    return r;
}

void sp_vk_destroy(SpVkRenderer *r) {
    if (!r) return;
    if (r->device) {
        vkDeviceWaitIdle(r->device);
        buf_free(r, &r->shape_vb);
        buf_free(r, &r->shape_ib);
        buf_free(r, &r->text_vb);
        buf_free(r, &r->text_ib);
        buf_free(r, &r->upload);
        destroy_atlas_texture(r);
        destroy_swapchain_resources(r);
        destroy_offscreen(r);
        buf_free(r, &r->readback);
        if (r->pipe_shape) vkDestroyPipeline(r->device, r->pipe_shape, NULL);
        if (r->pipe_text) vkDestroyPipeline(r->device, r->pipe_text, NULL);
        if (r->pipe_layout) vkDestroyPipelineLayout(r->device, r->pipe_layout, NULL);
        if (r->desc_pool) vkDestroyDescriptorPool(r->device, r->desc_pool, NULL);
        if (r->set_layout) vkDestroyDescriptorSetLayout(r->device, r->set_layout, NULL);
        if (r->render_pass) vkDestroyRenderPass(r->device, r->render_pass, NULL);
        if (r->render_pass_off) vkDestroyRenderPass(r->device, r->render_pass_off, NULL);
        if (r->cmd_pool) vkDestroyCommandPool(r->device, r->cmd_pool, NULL);
        if (r->fence) vkDestroyFence(r->device, r->fence, NULL);
        if (r->image_available) vkDestroySemaphore(r->device, r->image_available, NULL);
        vkDestroyDevice(r->device, NULL);
    }
    if (r->instance) {
#if defined(VK_EXT_debug_utils)
        if (r->debug_messenger && r->vkDestroyDebugUtilsMessengerEXT)
            r->vkDestroyDebugUtilsMessengerEXT(r->instance, r->debug_messenger, NULL);
#endif
        if (r->surface) vkDestroySurfaceKHR(r->instance, r->surface, NULL);
        vkDestroyInstance(r->instance, NULL);
    }
    free(r);
}

void sp_vk_wait_idle(SpVkRenderer *r) {
    if (!r || !r->device) return;
    vkDeviceWaitIdle(r->device);
    r->submitted = false;
}

bool sp_vk_readback_pixels(SpVkRenderer *r, uint8_t *out_bgra, size_t cap) {
    if (!r || !r->offscreen || r->off_image == VK_NULL_HANDLE) return false;
    VkDeviceSize bytes = (VkDeviceSize)r->extent.width * r->extent.height * 4;
    if (!out_bgra || (size_t)bytes > cap) return false;
    if (r->submitted) {
        /* The frame must complete before the target image can be copied. */
        vkWaitForFences(r->device, 1, &r->fence, VK_TRUE, UINT64_MAX);
        r->submitted = false;
    }
    if (!ensure_buf(r, &r->readback, bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true)) return false;

    vkResetCommandBuffer(r->cmd, 0);
    VkCommandBufferBeginInfo bi;
    memset(&bi, 0, sizeof(bi));
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (vkBeginCommandBuffer(r->cmd, &bi) != VK_SUCCESS) return false;

    /* The render pass leaves the target in TRANSFER_SRC_OPTIMAL. */
    VkBufferImageCopy region;
    memset(&region, 0, sizeof(region));
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.layerCount = 1;
    region.imageExtent.width = r->extent.width;
    region.imageExtent.height = r->extent.height;
    region.imageExtent.depth = 1;
    vkCmdCopyImageToBuffer(r->cmd, r->off_image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           r->readback.buf, 1, &region);
    if (vkEndCommandBuffer(r->cmd) != VK_SUCCESS) return false;

    VkSubmitInfo si;
    memset(&si, 0, sizeof(si));
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &r->cmd;
    if (vkQueueSubmit(r->queue, 1, &si, VK_NULL_HANDLE) != VK_SUCCESS) return false;
    vkQueueWaitIdle(r->queue);
    memcpy(out_bgra, r->readback.mapped, (size_t)bytes);
    return true;
}

/* After vkAcquireNextImageKHR succeeds, image_available stays signaled until a
 * submission waits on it. If rendering fails before that submission, consume
 * the semaphore with an empty submission and mark the swapchain dirty so the
 * acquired image is released when the swapchain is recreated next frame. */
static void consume_image_available(SpVkRenderer *r) {
    VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    VkSubmitInfo si;
    memset(&si, 0, sizeof(si));
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.waitSemaphoreCount = 1;
    si.pWaitSemaphores = &r->image_available;
    si.pWaitDstStageMask = &wait_stage;
    if (vkQueueSubmit(r->queue, 1, &si, VK_NULL_HANDLE) == VK_SUCCESS) {
        vkQueueWaitIdle(r->queue);
        r->swapchain_dirty = true;
        return;
    }
    /* Extremely unlikely: could not submit a consumer. Replace the semaphore
     * after idling so it starts unsignaled again. */
    vkDeviceWaitIdle(r->device);
    if (r->image_available) vkDestroySemaphore(r->device, r->image_available, NULL);
    r->image_available = VK_NULL_HANDLE;
    VkSemaphoreCreateInfo sci;
    memset(&sci, 0, sizeof(sci));
    sci.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    if (vkCreateSemaphore(r->device, &sci, NULL, &r->image_available) != VK_SUCCESS) {
        r->image_available = VK_NULL_HANDLE;
        r->broken = true;
    }
    r->swapchain_dirty = true;
}

bool sp_vk_render(SpVkRenderer *r, const SpFrame *frame) {
    if (!r || !frame || !frame->draw_list || r->broken) return false;
    if (frame->width <= 0.0f || frame->height <= 0.0f) return false;
    float scale = frame->scale > 0.0f ? frame->scale : 1.0f;
    uint32_t px_w = (uint32_t)lroundf(frame->width * scale);
    uint32_t px_h = (uint32_t)lroundf(frame->height * scale);
    if (px_w == 0 || px_h == 0) return false;

    if (r->submitted) {
        vkWaitForFences(r->device, 1, &r->fence, VK_TRUE, UINT64_MAX);
        r->submitted = false;
    }

    if (frame->atlas && !stage_atlas(r, frame->atlas)) return false;

    if (r->offscreen) {
        /* recreate_swapchain analog: rebuild the target when the pixel size
         * changes (vkDeviceWaitIdle inside, same teardown/recreate). */
        if (!r->off_image || r->extent.width != px_w || r->extent.height != px_h) {
            if (!recreate_offscreen(r, px_w, px_h)) return false;
        }
    } else if (!r->swapchain || r->swapchain_dirty || r->extent.width != px_w ||
               r->extent.height != px_h) {
        if (!recreate_swapchain(r, px_w, px_h)) return false;
    }

    const SpDrawList *dl = frame->draw_list;
    VkDeviceSize svb = (VkDeviceSize)dl->shape_vertex_count * sizeof(SpShapeVertex);
    VkDeviceSize sib = (VkDeviceSize)dl->shape_index_count * sizeof(uint32_t);
    VkDeviceSize tvb = (VkDeviceSize)dl->text_vertex_count * sizeof(SpTextVertex);
    VkDeviceSize tib = (VkDeviceSize)dl->text_index_count * sizeof(uint32_t);
    const VkBufferUsageFlags vb_usage =
        VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    const VkBufferUsageFlags ib_usage =
        VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;

    if (svb) {
        if (!ensure_buf(r, &r->shape_vb, svb, vb_usage, true)) return false;
        memcpy(r->shape_vb.mapped, dl->shape_vertices, (size_t)svb);
    }
    if (sib) {
        if (!ensure_buf(r, &r->shape_ib, sib, ib_usage, true)) return false;
        memcpy(r->shape_ib.mapped, dl->shape_indices, (size_t)sib);
    }
    if (tvb) {
        if (!ensure_buf(r, &r->text_vb, tvb, vb_usage, true)) return false;
        memcpy(r->text_vb.mapped, dl->text_vertices, (size_t)tvb);
    }
    if (tib) {
        if (!ensure_buf(r, &r->text_ib, tib, ib_usage, true)) return false;
        memcpy(r->text_ib.mapped, dl->text_indices, (size_t)tib);
    }

    VkCommandBuffer cmd = r->cmd;
    vkResetCommandBuffer(cmd, 0);
    VkCommandBufferBeginInfo bi;
    memset(&bi, 0, sizeof(bi));
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (vkBeginCommandBuffer(cmd, &bi) != VK_SUCCESS) return false;

    if (r->atlas_pending) record_atlas_upload(r, cmd);

    /* Acquire only after all allocations and command buffer setup succeeded,
     * so the only failure paths after this point are recording/submission. */
    uint32_t img = 0;
    bool need_recreate = false;
    bool acquired = false;
    if (!r->offscreen) {
        VkResult ar = VK_ERROR_OUT_OF_DATE_KHR;
        for (int attempt = 0; attempt < 3; attempt++) {
            ar = vkAcquireNextImageKHR(r->device, r->swapchain, UINT64_MAX, r->image_available,
                                       VK_NULL_HANDLE, &img);
            if (ar == VK_ERROR_OUT_OF_DATE_KHR) {
                if (!recreate_swapchain(r, px_w, px_h)) return false;
                continue;
            }
            break;
        }
        if (ar != VK_SUCCESS && ar != VK_SUBOPTIMAL_KHR) return false;
        acquired = true;
        need_recreate = (ar == VK_SUBOPTIMAL_KHR);
    }

    VkClearValue clear;
    memset(&clear, 0, sizeof(clear));
    SpColor cc = frame->clear_color;
    clear.color.float32[0] = cc.r < 0.0f ? 0.0f : (cc.r > 1.0f ? 1.0f : cc.r);
    clear.color.float32[1] = cc.g < 0.0f ? 0.0f : (cc.g > 1.0f ? 1.0f : cc.g);
    clear.color.float32[2] = cc.b < 0.0f ? 0.0f : (cc.b > 1.0f ? 1.0f : cc.b);
    clear.color.float32[3] = cc.a < 0.0f ? 0.0f : (cc.a > 1.0f ? 1.0f : cc.a);

    VkRenderPassBeginInfo rpbi;
    memset(&rpbi, 0, sizeof(rpbi));
    rpbi.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    rpbi.renderPass = r->offscreen ? r->render_pass_off : r->render_pass;
    rpbi.framebuffer = r->offscreen ? r->off_fb : r->fbs[img];
    rpbi.renderArea.offset.x = 0;
    rpbi.renderArea.offset.y = 0;
    rpbi.renderArea.extent = r->extent;
    rpbi.clearValueCount = 1;
    rpbi.pClearValues = &clear;
    vkCmdBeginRenderPass(cmd, &rpbi, VK_SUBPASS_CONTENTS_INLINE);

    VkViewport vp;
    vp.x = 0.0f;
    vp.y = 0.0f;
    vp.width = (float)r->extent.width;
    vp.height = (float)r->extent.height;
    vp.minDepth = 0.0f;
    vp.maxDepth = 1.0f;
    vkCmdSetViewport(cmd, 0, 1, &vp);

    float sx = (float)r->extent.width / frame->width;
    float sy = (float)r->extent.height / frame->height;
    /* logical_size, device pixels per logical unit, padding */
    float pc[4] = { frame->width, frame->height, sx, 0.0f };
    vkCmdPushConstants(cmd, r->pipe_layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(pc), pc);
    bool atlas_avail = (r->atlas_ready || r->atlas_pending) && r->atlas_view != VK_NULL_HANDLE;
    if (atlas_avail)
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, r->pipe_layout, 0, 1,
                                &r->desc_set, 0, NULL);

    int cur_pipeline = -1;
    for (uint32_t i = 0; i < dl->cmd_count; i++) {
        const SpDrawCmd *dc = &dl->cmds[i];
        if (dc->index_count == 0) continue;
        if (dc->pipeline != SP_PIPELINE_SHAPE && dc->pipeline != SP_PIPELINE_TEXT) continue;
        if (dc->pipeline == SP_PIPELINE_TEXT && !atlas_avail) continue;

        int x0 = (int)floorf(dc->clip.x * sx);
        int y0 = (int)floorf(dc->clip.y * sy);
        int x1 = (int)ceilf((dc->clip.x + dc->clip.w) * sx);
        int y1 = (int)ceilf((dc->clip.y + dc->clip.h) * sy);
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 > (int)r->extent.width) x1 = (int)r->extent.width;
        if (y1 > (int)r->extent.height) y1 = (int)r->extent.height;
        if (x1 <= x0 || y1 <= y0) continue;

        VkRect2D sc;
        sc.offset.x = x0;
        sc.offset.y = y0;
        sc.extent.width = (uint32_t)(x1 - x0);
        sc.extent.height = (uint32_t)(y1 - y0);
        vkCmdSetScissor(cmd, 0, 1, &sc);

        if ((int)dc->pipeline != cur_pipeline) {
            /* Vertex/index buffer bindings are command-buffer state; rebind
             * them whenever the pipeline changes (shape <-> text). */
            VkDeviceSize off = 0;
            if (dc->pipeline == SP_PIPELINE_SHAPE) {
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, r->pipe_shape);
                vkCmdBindVertexBuffers(cmd, 0, 1, &r->shape_vb.buf, &off);
                vkCmdBindIndexBuffer(cmd, r->shape_ib.buf, 0, VK_INDEX_TYPE_UINT32);
            } else {
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, r->pipe_text);
                vkCmdBindVertexBuffers(cmd, 0, 1, &r->text_vb.buf, &off);
                vkCmdBindIndexBuffer(cmd, r->text_ib.buf, 0, VK_INDEX_TYPE_UINT32);
            }
            cur_pipeline = (int)dc->pipeline;
        }
        vkCmdDrawIndexed(cmd, dc->index_count, 1, dc->index_offset, 0, 0);
    }

    vkCmdEndRenderPass(cmd);
    if (vkEndCommandBuffer(cmd) != VK_SUCCESS) {
        if (acquired) consume_image_available(r);
        return false;
    }

    if (r->offscreen) {
        /* No acquire/present: submit under the same single-fence discipline. */
        VkSubmitInfo si;
        memset(&si, 0, sizeof(si));
        si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cmd;
        if (vkResetFences(r->device, 1, &r->fence) != VK_SUCCESS) return false;
        if (vkQueueSubmit(r->queue, 1, &si, r->fence) != VK_SUCCESS) return false;
        r->submitted = true;
        commit_atlas_upload(r);
        return true;
    }

    VkSemaphore wait_sem = r->image_available;
    VkSemaphore signal_sem = r->render_finished[img];
    VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo si;
    memset(&si, 0, sizeof(si));
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.waitSemaphoreCount = 1;
    si.pWaitSemaphores = &wait_sem;
    si.pWaitDstStageMask = &wait_stage;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    si.signalSemaphoreCount = 1;
    si.pSignalSemaphores = &signal_sem;
    if (vkResetFences(r->device, 1, &r->fence) != VK_SUCCESS) {
        consume_image_available(r);
        return false;
    }
    if (vkQueueSubmit(r->queue, 1, &si, r->fence) != VK_SUCCESS) {
        consume_image_available(r);
        return false;
    }
    r->submitted = true;
    commit_atlas_upload(r);

    VkPresentInfoKHR pi;
    memset(&pi, 0, sizeof(pi));
    pi.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    pi.waitSemaphoreCount = 1;
    pi.pWaitSemaphores = &signal_sem;
    pi.swapchainCount = 1;
    pi.pSwapchains = &r->swapchain;
    pi.pImageIndices = &img;
    VkResult pr = vkQueuePresentKHR(r->queue, &pi);
    if (pr == VK_ERROR_OUT_OF_DATE_KHR || pr == VK_SUBOPTIMAL_KHR) {
        need_recreate = true;
    } else if (pr != VK_SUCCESS) {
        fprintf(stderr, "[spruce.vk] vkQueuePresentKHR failed (%d)\n", (int)pr);
        r->swapchain_dirty = true;
        return false;
    }
    if (need_recreate) r->swapchain_dirty = true;
    return true;
}
