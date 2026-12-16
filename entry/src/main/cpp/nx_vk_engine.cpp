// SPDX-License-Identifier: Apache-2.0
// Reference graphics engine "vkdemo": renders an animated clear-colour test
// pattern through Vulkan on the OHNativeWindow supplied by the host. It proves
// the XComponent -> OHNativeWindow -> Vulkan surface path end to end on device.
// It is NOT a Switch compatibility engine; swap in a real engine for games.
//
// Every stage is written to <files_root>/logs/vk.log so the in-app diagnostics
// export can show exactly where the graphics path stopped on real hardware.
#include "nx_engine_api.h"
#include "nx_orient.h"

#include <hilog/log.h>
#include <native_window/external_window.h>
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_ohos.h>

#include <algorithm>
#include <cerrno>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <vector>

static VkInstance g_inst = VK_NULL_HANDLE;
static VkPhysicalDevice g_phys = VK_NULL_HANDLE;
static VkDevice g_dev = VK_NULL_HANDLE;
static VkQueue g_queue = VK_NULL_HANDLE;
static uint32_t g_qfam = 0;
static VkSurfaceKHR g_surf = VK_NULL_HANDLE;
static VkSwapchainKHR g_swap = VK_NULL_HANDLE;
static VkRenderPass g_pass = VK_NULL_HANDLE;
static VkCommandPool g_pool = VK_NULL_HANDLE;
static VkSemaphore g_img_sem = VK_NULL_HANDLE;
static VkSemaphore g_rnd_sem = VK_NULL_HANDLE;
static std::vector<VkImageView> g_views;
static std::vector<VkFramebuffer> g_fbs;
static std::vector<VkCommandBuffer> g_cmds;
static std::atomic<bool> g_run{false};
static std::thread g_thread;
static std::atomic<uint32_t> g_frame{0};
static VkExtent2D g_extent = {0, 0};
static VkSurfaceTransformFlagBitsKHR g_transform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;

// Present-interval ring buffer for the performance HUD (microseconds).
static const int kDtSamples = 600;
static uint32_t g_dt[kDtSamples];
static int g_dt_n = 0;
static int g_dt_i = 0;
static VkFormat g_format = VK_FORMAT_B8G8R8A8_UNORM;
static std::string g_log_path;

static void vlog(const char* fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    OH_LOG_INFO(LOG_APP, "vkdemo: %{public}s", buf);
    if (g_log_path.empty()) return;
    FILE* f = fopen(g_log_path.c_str(), "a");
    if (f == nullptr) return;
    fprintf(f, "%s\n", buf);
    fclose(f);
}

static const char* vk_result_name(VkResult r) {
    switch (r) {
        case VK_SUCCESS: return "OK";
        case VK_NOT_READY: return "NOT_READY";
        case VK_TIMEOUT: return "TIMEOUT";
        case VK_ERROR_OUT_OF_HOST_MEMORY: return "OUT_OF_HOST_MEMORY";
        case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "OUT_OF_DEVICE_MEMORY";
        case VK_ERROR_INITIALIZATION_FAILED: return "INITIALIZATION_FAILED";
        case VK_ERROR_DEVICE_LOST: return "DEVICE_LOST";
        case VK_ERROR_EXTENSION_NOT_PRESENT: return "EXTENSION_NOT_PRESENT";
        case VK_ERROR_LAYER_NOT_PRESENT: return "LAYER_NOT_PRESENT";
        case VK_ERROR_INCOMPATIBLE_DRIVER: return "INCOMPATIBLE_DRIVER";
        case VK_ERROR_SURFACE_LOST_KHR: return "SURFACE_LOST";
        case VK_ERROR_OUT_OF_DATE_KHR: return "OUT_OF_DATE";
        default: return "OTHER";
    }
}

static bool has_ext(const std::vector<VkExtensionProperties>& all, const char* name) {
    for (const auto& e : all) {
        if (strcmp(e.extensionName, name) == 0) return true;
    }
    return false;
}

static bool create_instance() {
    uint32_t ec = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &ec, nullptr);
    std::vector<VkExtensionProperties> exts(ec);
    if (ec > 0) {
        vkEnumerateInstanceExtensionProperties(nullptr, &ec, exts.data());
    }
    std::vector<const char*> want;
    if (has_ext(exts, VK_KHR_SURFACE_EXTENSION_NAME)) want.push_back(VK_KHR_SURFACE_EXTENSION_NAME);
    if (has_ext(exts, VK_OHOS_SURFACE_EXTENSION_NAME)) want.push_back(VK_OHOS_SURFACE_EXTENSION_NAME);

    VkApplicationInfo app = {};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "NXDeck vkdemo";
    app.apiVersion = VK_API_VERSION_1_0;
    VkInstanceCreateInfo ci = {};
    ci.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ci.pApplicationInfo = &app;
    ci.enabledExtensionCount = (uint32_t)want.size();
    ci.ppEnabledExtensionNames = want.empty() ? nullptr : want.data();

    VkResult r = vkCreateInstance(&ci, nullptr, &g_inst);
    vlog("stage=instance result=%s exts=%u khr_surface=%d ohos_surface=%d",
         vk_result_name(r), (unsigned)want.size(),
         has_ext(exts, VK_KHR_SURFACE_EXTENSION_NAME) ? 1 : 0,
         has_ext(exts, VK_OHOS_SURFACE_EXTENSION_NAME) ? 1 : 0);
    return r == VK_SUCCESS;
}

static bool pick_physical_device() {
    uint32_t count = 0;
    VkResult r = vkEnumeratePhysicalDevices(g_inst, &count, nullptr);
    if (r != VK_SUCCESS || count == 0) {
        vlog("stage=enum_physical result=%s count=%u", vk_result_name(r), (unsigned)count);
        return false;
    }
    std::vector<VkPhysicalDevice> devs(count);
    vkEnumeratePhysicalDevices(g_inst, &count, devs.data());
    for (auto d : devs) {
        VkPhysicalDeviceProperties props = {};
        vkGetPhysicalDeviceProperties(d, &props);
        uint32_t qc = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(d, &qc, nullptr);
        if (qc == 0) continue;
        std::vector<VkQueueFamilyProperties> qp(qc);
        vkGetPhysicalDeviceQueueFamilyProperties(d, &qc, qp.data());
        bool hasGfx = false;
        for (uint32_t i = 0; i < qc; ++i) {
            if ((qp[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0) { hasGfx = true; break; }
        }
        vlog("device=\"%s\" api=%u.%u.%u queues=%u graphics=%d",
             props.deviceName, VK_VERSION_MAJOR(props.apiVersion),
             VK_VERSION_MINOR(props.apiVersion), VK_VERSION_PATCH(props.apiVersion),
             (unsigned)qc, hasGfx ? 1 : 0);
        if (hasGfx) {
            g_phys = d;
            return true;
        }
    }
    vlog("stage=pick_device none with graphics queue");
    return false;
}

static int create_device_with_surface() {
    uint32_t qc = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(g_phys, &qc, nullptr);
    std::vector<VkQueueFamilyProperties> qp(qc);
    vkGetPhysicalDeviceQueueFamilyProperties(g_phys, &qc, qp.data());
    int chosen = -1;
    for (uint32_t i = 0; i < qc; ++i) {
        if ((qp[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) == 0) continue;
        VkBool32 present = VK_FALSE;
        VkResult pr = vkGetPhysicalDeviceSurfaceSupportKHR(g_phys, i, g_surf, &present);
        vlog("queue_family=%u graphics=1 present=%d result=%s", i,
             present == VK_TRUE ? 1 : 0, vk_result_name(pr));
        if (pr == VK_SUCCESS && present == VK_TRUE) { chosen = (int)i; break; }
    }
    if (chosen < 0) {
        vlog("stage=queue_family no present-capable graphics family");
        return NX_ERR_ENGINE;
    }
    g_qfam = (uint32_t)chosen;

    uint32_t ec = 0;
    vkEnumerateDeviceExtensionProperties(g_phys, nullptr, &ec, nullptr);
    std::vector<VkExtensionProperties> exts(ec);
    if (ec > 0) vkEnumerateDeviceExtensionProperties(g_phys, nullptr, &ec, exts.data());
    std::vector<const char*> want;
    if (has_ext(exts, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) {
        want.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
    }
    vlog("device_exts=%u swapchain=%d", (unsigned)ec,
         want.empty() ? 0 : 1);

    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = {};
    qci.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    qci.queueFamilyIndex = g_qfam;
    qci.queueCount = 1;
    qci.pQueuePriorities = &prio;
    VkDeviceCreateInfo dci = {};
    dci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    dci.enabledExtensionCount = (uint32_t)want.size();
    dci.ppEnabledExtensionNames = want.empty() ? nullptr : want.data();
    VkResult r = vkCreateDevice(g_phys, &dci, nullptr, &g_dev);
    vlog("stage=device result=%s", vk_result_name(r));
    if (r != VK_SUCCESS) return NX_ERR_ENGINE;
    vkGetDeviceQueue(g_dev, g_qfam, 0, &g_queue);
    return NX_OK;
}

static int vk_init(const NxEngineConfig* config) {
    if (config != nullptr && config->files_root != nullptr) {
        std::string dir = std::string(config->files_root) + "/logs";
        ::mkdir(dir.c_str(), 0755);
        g_log_path = dir + "/vk.log";
    }
    vlog("init abi=%u", config != nullptr ? config->abi_version : 0u);
    if (g_inst != VK_NULL_HANDLE) {
        vlog("init reuse instance");
        return NX_OK;
    }
    if (!create_instance()) return NX_ERR_ENGINE;
    if (!pick_physical_device()) return NX_ERR_ENGINE;
    return NX_OK;
}

static int build_swapchain(OHNativeWindow* win) {
    int32_t winW = 0;
    int32_t winH = 0;
    int gb = OH_NativeWindow_NativeWindowHandleOpt(win, GET_BUFFER_GEOMETRY, &winW, &winH);

    VkSurfaceCreateInfoOHOS sci = {};
    sci.sType = VK_STRUCTURE_TYPE_SURFACE_CREATE_INFO_OHOS;
    sci.window = win;
    VkResult r = vkCreateSurfaceOHOS(g_inst, &sci, nullptr, &g_surf);
    vlog("stage=surface result=%s geometry=%dx%d (rc=%d)", vk_result_name(r),
         (int)winW, (int)winH, gb);
    if (r != VK_SUCCESS) return NX_ERR_SURFACE;

    int rc = create_device_with_surface();
    if (rc != NX_OK) return rc;

    VkSurfaceCapabilitiesKHR caps = {};
    r = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(g_phys, g_surf, &caps);
    g_transform = caps.currentTransform;
    vlog("stage=caps result=%s min=%u max=%u extent=%ux%u transform=%d", vk_result_name(r),
         (unsigned)caps.minImageCount, (unsigned)caps.maxImageCount,
         (unsigned)caps.currentExtent.width, (unsigned)caps.currentExtent.height,
         (int)caps.currentTransform);
    if (r != VK_SUCCESS) return NX_ERR_ENGINE;

    uint32_t fmtCount = 0;
    r = vkGetPhysicalDeviceSurfaceFormatsKHR(g_phys, g_surf, &fmtCount, nullptr);
    if (r != VK_SUCCESS || fmtCount == 0) {
        vlog("stage=formats result=%s count=%u", vk_result_name(r), (unsigned)fmtCount);
        return NX_ERR_ENGINE;
    }
    std::vector<VkSurfaceFormatKHR> fmts(fmtCount);
    vkGetPhysicalDeviceSurfaceFormatsKHR(g_phys, g_surf, &fmtCount, fmts.data());
    g_format = fmts[0].format == VK_FORMAT_UNDEFINED ? VK_FORMAT_B8G8R8A8_UNORM : fmts[0].format;
    VkColorSpaceKHR space = fmts[0].format == VK_FORMAT_UNDEFINED
                                ? VK_COLOR_SPACE_SRGB_NONLINEAR_KHR
                                : fmts[0].colorSpace;
    vlog("stage=formats count=%u format=%d colorspace=%d", (unsigned)fmtCount,
         (int)g_format, (int)space);

    VkExtent2D extent = caps.currentExtent;
    if (extent.width == 0xFFFFFFFFu || extent.width == 0 || extent.height == 0) {
        extent.width = winW > 0 ? (uint32_t)winW : 720u;
        extent.height = winH > 0 ? (uint32_t)winH : 1280u;
    }
    g_extent = extent;

    uint32_t imgCountWanted = caps.minImageCount + 1;
    if (caps.maxImageCount > 0 && imgCountWanted > caps.maxImageCount) {
        imgCountWanted = caps.maxImageCount;
    }
    VkCompositeAlphaFlagBitsKHR alpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    if ((caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) == 0) {
        alpha = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    }
    VkSwapchainCreateInfoKHR swci = {};
    swci.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    swci.surface = g_surf;
    swci.minImageCount = imgCountWanted;
    swci.imageFormat = g_format;
    swci.imageColorSpace = space;
    swci.imageExtent = extent;
    swci.imageArrayLayers = 1;
    swci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    swci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    swci.preTransform = caps.currentTransform;
    swci.compositeAlpha = alpha;
    swci.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    swci.clipped = VK_TRUE;
    swci.oldSwapchain = VK_NULL_HANDLE;
    r = vkCreateSwapchainKHR(g_dev, &swci, nullptr, &g_swap);
    vlog("stage=swapchain result=%s extent=%ux%u", vk_result_name(r),
         (unsigned)extent.width, (unsigned)extent.height);
    if (r != VK_SUCCESS) return NX_ERR_ENGINE;

    uint32_t imgCount = 0;
    vkGetSwapchainImagesKHR(g_dev, g_swap, &imgCount, nullptr);
    std::vector<VkImage> imgs(imgCount);
    vkGetSwapchainImagesKHR(g_dev, g_swap, &imgCount, imgs.data());
    {
        int32_t gw = 0, gh = 0;
        OH_NativeWindow_NativeWindowHandleOpt(win, GET_BUFFER_GEOMETRY, &gw, &gh);
        vlog("stage=swapchain geometry_now=%dx%d display=%ux%u", (int)gw, (int)gh,
             (unsigned)nx_orient_display_w(extent.width, extent.height, g_transform),
             (unsigned)nx_orient_display_h(extent.width, extent.height, g_transform));
    }
    vlog("stage=swapchain_images count=%u", (unsigned)imgCount);
    if (imgCount == 0) return NX_ERR_ENGINE;

    g_views.resize(imgCount, VK_NULL_HANDLE);
    for (uint32_t i = 0; i < imgCount; ++i) {
        VkImageViewCreateInfo vci = {};
        vci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        vci.image = imgs[i];
        vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vci.format = g_format;
        vci.components = {VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY,
                          VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY};
        vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        r = vkCreateImageView(g_dev, &vci, nullptr, &g_views[i]);
        if (r != VK_SUCCESS) {
            vlog("stage=image_view i=%u result=%s", i, vk_result_name(r));
            return NX_ERR_ENGINE;
        }
    }
    return NX_OK;
}

static int build_render_targets() {
    VkAttachmentDescription ad = {};
    ad.format = g_format;
    ad.samples = VK_SAMPLE_COUNT_1_BIT;
    ad.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    ad.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    ad.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    ad.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    ad.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    ad.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    VkAttachmentReference ref = {};
    ref.attachment = 0;
    ref.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    VkSubpassDescription sub = {};
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1;
    sub.pColorAttachments = &ref;
    VkSubpassDependency dep = {};
    dep.srcSubpass = VK_SUBPASS_EXTERNAL;
    dep.dstSubpass = 0;
    dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep.srcAccessMask = 0;
    dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    VkRenderPassCreateInfo rpci = {};
    rpci.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    rpci.attachmentCount = 1;
    rpci.pAttachments = &ad;
    rpci.subpassCount = 1;
    rpci.pSubpasses = &sub;
    rpci.dependencyCount = 1;
    rpci.pDependencies = &dep;
    VkResult r = vkCreateRenderPass(g_dev, &rpci, nullptr, &g_pass);
    vlog("stage=render_pass result=%s", vk_result_name(r));
    if (r != VK_SUCCESS) return NX_ERR_ENGINE;

    g_fbs.assign(g_views.size(), VK_NULL_HANDLE);
    for (size_t i = 0; i < g_views.size(); ++i) {
        VkFramebufferCreateInfo fci = {};
        fci.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        fci.renderPass = g_pass;
        fci.attachmentCount = 1;
        fci.pAttachments = &g_views[i];
        fci.width = g_extent.width;
        fci.height = g_extent.height;
        fci.layers = 1;
        r = vkCreateFramebuffer(g_dev, &fci, nullptr, &g_fbs[i]);
        if (r != VK_SUCCESS) {
            vlog("stage=framebuffer i=%u result=%s", (unsigned)i, vk_result_name(r));
            return NX_ERR_ENGINE;
        }
    }

    VkCommandPoolCreateInfo cpci = {};
    cpci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    cpci.queueFamilyIndex = g_qfam;
    cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    r = vkCreateCommandPool(g_dev, &cpci, nullptr, &g_pool);
    vlog("stage=command_pool result=%s", vk_result_name(r));
    if (r != VK_SUCCESS) return NX_ERR_ENGINE;

    g_cmds.assign(g_views.size(), VK_NULL_HANDLE);
    VkCommandBufferAllocateInfo ai = {};
    ai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    ai.commandPool = g_pool;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = (uint32_t)g_cmds.size();
    r = vkAllocateCommandBuffers(g_dev, &ai, g_cmds.data());
    vlog("stage=command_buffers count=%u result=%s", (unsigned)g_cmds.size(), vk_result_name(r));
    if (r != VK_SUCCESS) return NX_ERR_ENGINE;

    VkSemaphoreCreateInfo semci = {};
    semci.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    r = vkCreateSemaphore(g_dev, &semci, nullptr, &g_img_sem);
    if (r == VK_SUCCESS) r = vkCreateSemaphore(g_dev, &semci, nullptr, &g_rnd_sem);
    vlog("stage=semaphores result=%s", vk_result_name(r));
    if (r != VK_SUCCESS) return NX_ERR_ENGINE;
    return NX_OK;
}

struct NxPatch {
    NxRect r;
    VkClearColorValue c;
};

static void add_patch(std::vector<NxPatch>& out, int32_t x, int32_t y, uint32_t w, uint32_t h,
                      float r, float g, float b) {
    NxPatch p;
    p.r.x = x; p.r.y = y; p.r.w = w; p.r.h = h;
    p.c.float32[0] = r; p.c.float32[1] = g; p.c.float32[2] = b; p.c.float32[3] = 1.0f;
    out.push_back(p);
}

// Full-bleed test card. The swapchain extent is already the display-oriented
// size (portrait 1280x2598 / landscape 2832x1182 on this device) and we hand
// the compositor preTransform = currentTransform, so content must be authored
// directly in extent space -- no self-rotation. Red = top, green = left,
// yellow = right, blue = bottom.
static void scene_patches(std::vector<NxPatch>& out, float phase) {
    uint32_t dw = g_extent.width;
    uint32_t dh = g_extent.height;
    if (dw < 64 || dh < 64) return;
    uint32_t margin = (dw < dh ? dw : dh) / 16;
    if (margin < 8) margin = 8;
    uint32_t cw = dw - margin * 2;
    uint32_t ch = dh - margin * 2;
    int32_t cx = (int32_t)margin;
    int32_t cy = (int32_t)margin;

    const uint32_t bar = (dw < dh ? dw : dh) / 120;
    const uint32_t edge = bar < 3 ? 3 : bar;
    add_patch(out, cx, cy, cw, edge, 0.15f, 0.60f, 0.70f);
    add_patch(out, cx, cy + (int32_t)ch - (int32_t)edge, cw, edge, 0.15f, 0.60f, 0.70f);
    add_patch(out, cx, cy, edge, ch, 0.15f, 0.60f, 0.70f);
    add_patch(out, cx + (int32_t)cw - (int32_t)edge, cy, edge, ch, 0.15f, 0.60f, 0.70f);

    uint32_t len = (dw < dh ? dw : dh) / 5;
    if (len < 24) len = 24;
    uint32_t thick = edge * 3;
    if (thick < 8) thick = 8;
    add_patch(out, cx + (int32_t)(cw / 2 - len / 2), cy + 12, len, thick, 0.92f, 0.22f, 0.22f);
    add_patch(out, cx + 12, cy + (int32_t)(ch / 2 - len / 2), thick, len, 0.20f, 0.90f, 0.32f);
    add_patch(out, cx + (int32_t)cw - 12 - (int32_t)thick, cy + (int32_t)(ch / 2 - len / 2), thick, len,
              0.96f, 0.86f, 0.20f);
    add_patch(out, cx + (int32_t)(cw / 2 - len / 2), cy + (int32_t)ch - 12 - (int32_t)thick, len, thick,
              0.28f, 0.48f, 1.00f);

    float pulse = 0.5f + 0.5f * sinf(phase * 6.28318f);
    uint32_t side = (dw < dh ? dw : dh) / 4;
    if (side < 40) side = 40;
    add_patch(out, cx + (int32_t)(cw / 2 - side / 2), cy + (int32_t)(ch / 2 - side / 2), side, side,
              0.20f + 0.70f * pulse, 0.20f, 0.65f - 0.45f * pulse);
}

static void clear_patch(VkCommandBuffer cmd, const NxPatch& p) {
    NxRect s = nx_display_to_surface(p.r, g_extent.width, g_extent.height,
                                    VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR);
    if (s.w == 0 || s.h == 0) return;
    VkClearAttachment ca = {};
    ca.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    ca.colorAttachment = 0;
    ca.clearValue.color = p.c;
    VkClearRect cr = {};
    cr.rect.offset.x = s.x;
    cr.rect.offset.y = s.y;
    cr.rect.extent.width = s.w;
    cr.rect.extent.height = s.h;
    cr.baseArrayLayer = 0;
    cr.layerCount = 1;
    vkCmdClearAttachments(cmd, 1, &ca, 1, &cr);
}

static void render_loop() {
    uint32_t frames = 0;
    auto last = std::chrono::steady_clock::now();
    while (g_run.load()) {
        uint32_t idx = 0;
        VkResult ar = vkAcquireNextImageKHR(g_dev, g_swap, 200000000ull, g_img_sem,
                                            VK_NULL_HANDLE, &idx);
        if (ar == VK_ERROR_OUT_OF_DATE_KHR || ar == VK_ERROR_SURFACE_LOST_KHR) {
            vlog("render acquire=%s stop", vk_result_name(ar));
            break;
        }
        if (ar != VK_SUCCESS || idx >= g_cmds.size()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
            continue;
        }
        float t = (float)(g_frame.load() % 480) / 480.0f;
        VkClearValue cv = {};
        cv.color.float32[0] = 0.04f;
        cv.color.float32[1] = 0.05f;
        cv.color.float32[2] = 0.08f;
        cv.color.float32[3] = 1.0f;
        std::vector<NxPatch> patches;
        scene_patches(patches, t);

        vkResetCommandBuffer(g_cmds[idx], 0);
        VkCommandBufferBeginInfo bbi = {};
        bbi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        vkBeginCommandBuffer(g_cmds[idx], &bbi);
        VkRenderPassBeginInfo rpb = {};
        rpb.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        rpb.renderPass = g_pass;
        rpb.framebuffer = g_fbs[idx];
        rpb.renderArea.offset = {0, 0};
        rpb.renderArea.extent = g_extent;
        rpb.clearValueCount = 1;
        rpb.pClearValues = &cv;
        vkCmdBeginRenderPass(g_cmds[idx], &rpb, VK_SUBPASS_CONTENTS_INLINE);
        for (const auto& patch : patches) {
            clear_patch(g_cmds[idx], patch);
        }
        vkCmdEndRenderPass(g_cmds[idx]);
        vkEndCommandBuffer(g_cmds[idx]);

        VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo si = {};
        si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        si.waitSemaphoreCount = 1;
        si.pWaitSemaphores = &g_img_sem;
        si.pWaitDstStageMask = &waitStage;
        si.commandBufferCount = 1;
        si.pCommandBuffers = &g_cmds[idx];
        si.signalSemaphoreCount = 1;
        si.pSignalSemaphores = &g_rnd_sem;
        VkResult sr = vkQueueSubmit(g_queue, 1, &si, VK_NULL_HANDLE);
        if (sr != VK_SUCCESS) {
            vlog("render submit=%s stop", vk_result_name(sr));
            break;
        }
        VkPresentInfoKHR pi = {};
        pi.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
        pi.waitSemaphoreCount = 1;
        pi.pWaitSemaphores = &g_rnd_sem;
        pi.swapchainCount = 1;
        pi.pSwapchains = &g_swap;
        pi.pImageIndices = &idx;
        VkResult pr = vkQueuePresentKHR(g_queue, &pi);
        if (pr == VK_ERROR_OUT_OF_DATE_KHR || pr == VK_ERROR_SURFACE_LOST_KHR) {
            vlog("render present=%s stop", vk_result_name(pr));
            break;
        }
        vkQueueWaitIdle(g_queue);
        auto now = std::chrono::steady_clock::now();
        uint32_t dtUs = (uint32_t)std::chrono::duration_cast<std::chrono::microseconds>(now - last).count();
        last = now;
        if (dtUs > 0) {
            g_dt[g_dt_i] = dtUs;
            g_dt_i = (g_dt_i + 1) % kDtSamples;
            if (g_dt_n < kDtSamples) {
                g_dt_n++;
            }
        }
        g_frame.fetch_add(1);
        frames++;
        if (frames == 1) {
            vlog("render first_frame ok extent=%ux%u format=%d",
                 (unsigned)g_extent.width, (unsigned)g_extent.height, (int)g_format);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(33));
    }
    vlog("render loop exit frames=%u", frames);
}

static void destroy_session() {
    bool running = g_run.exchange(false);
    if (g_thread.joinable()) g_thread.join();
    if (g_dev == VK_NULL_HANDLE) return;
    vkDeviceWaitIdle(g_dev);
    if (g_pool != VK_NULL_HANDLE) {
        vkDestroyCommandPool(g_dev, g_pool, nullptr);
        g_pool = VK_NULL_HANDLE;
    }
    for (auto fb : g_fbs) {
        if (fb != VK_NULL_HANDLE) vkDestroyFramebuffer(g_dev, fb, nullptr);
    }
    for (auto v : g_views) {
        if (v != VK_NULL_HANDLE) vkDestroyImageView(g_dev, v, nullptr);
    }
    if (g_pass != VK_NULL_HANDLE) { vkDestroyRenderPass(g_dev, g_pass, nullptr); g_pass = VK_NULL_HANDLE; }
    if (g_rnd_sem != VK_NULL_HANDLE) { vkDestroySemaphore(g_dev, g_rnd_sem, nullptr); g_rnd_sem = VK_NULL_HANDLE; }
    if (g_img_sem != VK_NULL_HANDLE) { vkDestroySemaphore(g_dev, g_img_sem, nullptr); g_img_sem = VK_NULL_HANDLE; }
    if (g_swap != VK_NULL_HANDLE) { vkDestroySwapchainKHR(g_dev, g_swap, nullptr); g_swap = VK_NULL_HANDLE; }
    g_fbs.clear();
    g_views.clear();
    g_cmds.clear();
    if (g_surf != VK_NULL_HANDLE) { vkDestroySurfaceKHR(g_inst, g_surf, nullptr); g_surf = VK_NULL_HANDLE; }
    if (running) vlog("session stopped");
}

static void destroy_device() {
    if (g_dev != VK_NULL_HANDLE) {
        vkDestroyDevice(g_dev, nullptr);
        g_dev = VK_NULL_HANDLE;
        g_queue = VK_NULL_HANDLE;
    }
}


// The demo engine writes one small canary under the save convention
// (docs/SAVES.md) so the platform snapshot flow can be exercised end to end
// without a real compatibility engine. No game data is involved.
static void write_demo_save(const NxSessionConfig* session) {
    if (session == nullptr || session->game_root == nullptr || session->game_root[0] == '\0') {
        vlog("save demo skipped: no game_root");
        return;
    }
    std::string dir = std::string(session->game_root) + "/saves";
    if (::mkdir(dir.c_str(), 0755) != 0 && errno != EEXIST) {
        vlog("save demo mkdir failed %s", dir.c_str());
        return;
    }
    std::string path = dir + "/demo-session.txt";
    FILE* f = fopen(path.c_str(), "a");
    if (f == nullptr) {
        vlog("save demo open failed %s", path.c_str());
        return;
    }
    fprintf(f, "vkdemo session title=%s extent=%ux%u transform=%d\n",
             session->title_id != nullptr ? session->title_id : "?",
             (unsigned)g_extent.width, (unsigned)g_extent.height, (int)g_transform);
    fclose(f);
    vlog("save demo written %s", path.c_str());
}

static int vk_session_start(const NxSessionConfig* session, void* native_window) {
    OHNativeWindow* win = (OHNativeWindow*)native_window;
    vlog("session start title=%s window=%p",
         session != nullptr && session->title_id != nullptr ? session->title_id : "?", win);
    if (win == nullptr) return NX_ERR_SURFACE;
    destroy_session();
    destroy_device();

    int rc = build_swapchain(win);
    if (rc == NX_OK) rc = build_render_targets();
    if (rc != NX_OK) {
        vlog("session start failed rc=%d", rc);
        destroy_session();
        destroy_device();
        return rc;
    }
    write_demo_save(session);
    g_run = true;
    g_frame = 0;
    g_dt_n = 0;
    g_dt_i = 0;
    g_thread = std::thread(render_loop);
    vlog("session started");
    return NX_OK;
}

static int vk_session_stop(void) {
    destroy_session();
    destroy_device();
    return NX_OK;
}

static void vk_shutdown(void) {
    destroy_session();
    destroy_device();
    if (g_inst != VK_NULL_HANDLE) {
        vkDestroyInstance(g_inst, nullptr);
        g_inst = VK_NULL_HANDLE;
    }
    g_phys = VK_NULL_HANDLE;
    vlog("shutdown");
}

static const char* vk_version(void) {
    return "vkdemo 0.10.0";
}

/* Optional engine export consumed by the host (nxhost resolves it with dlsym).
 * Returns a JSON object; the host adds its own process RSS. */
extern "C" const char* nx_engine_stats(void) {
    static char buf[512];
    double fps = 0.0;
    double p50 = 0.0;
    double p99 = 0.0;
    if (g_dt_n > 0) {
        std::vector<uint32_t> v(g_dt, g_dt + g_dt_n);
        std::sort(v.begin(), v.end());
        double sum = 0.0;
        for (uint32_t x : v) {
            sum += (double)x;
        }
        double mean = sum / (double)g_dt_n;
        fps = mean > 0.0 ? 1000000.0 / mean : 0.0;
        p50 = (double)v[g_dt_n / 2] / 1000.0;
        int p99i = (int)((double)g_dt_n * 0.99);
        if (p99i >= g_dt_n) {
            p99i = g_dt_n - 1;
        }
        if (p99i < 0) {
            p99i = 0;
        }
        p99 = (double)v[p99i] / 1000.0;
    }
    snprintf(buf, sizeof(buf),
             "{\"engine\":\"vkdemo\",\"frames\":%u,\"fps\":%.1f,\"p50\":%.1f,\"p99\":%.1f,"
             "\"extent\":\"%ux%u\",\"transform\":%d}",
             g_frame.load(), fps, p50, p99, (unsigned)g_extent.width,
             (unsigned)g_extent.height, (int)g_transform);
    return buf;
}

static const NxEngineApi g_vk_api = {
    NX_ENGINE_ABI_VERSION,
    vk_init,
    vk_session_start,
    vk_session_stop,
    vk_shutdown,
    vk_version
};

extern "C" const NxEngineApi* nx_engine_get_api(void) {
    return &g_vk_api;
}

extern "C" const char* nx_engine_ids(void) {
    return "vkdemo";
}
