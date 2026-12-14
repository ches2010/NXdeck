// SPDX-License-Identifier: Apache-2.0
// Reference graphics engine "vkdemo": renders an animated clear-colour test
// pattern through Vulkan on the OHNativeWindow supplied by the host. It proves
// the XComponent -> OHNativeWindow -> Vulkan surface path end to end on device.
// It is NOT a Switch compatibility engine; swap in a real engine for games.
#include "nx_engine_api.h"

#include <hilog/log.h>
#include <native_window/external_window.h>
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_ohos.h>

#include <atomic>
#include <cmath>
#include <cstring>
#include <thread>

static VkInstance g_inst = VK_NULL_HANDLE;
static VkPhysicalDevice g_phys = VK_NULL_HANDLE;
static VkDevice g_dev = VK_NULL_HANDLE;
static VkQueue g_queue = VK_NULL_HANDLE;
static uint32_t g_qfam = 0;
static VkSurfaceKHR g_surf = VK_NULL_HANDLE;
static VkSwapchainKHR g_swap = VK_NULL_HANDLE;
static VkRenderPass g_pass = VK_NULL_HANDLE;
static std::vector<VkImageView> g_views;
static std::vector<VkFramebuffer> g_fbs;
static std::vector<VkCommandBuffer> g_cmds;
static std::atomic<bool> g_run{false};
static std::thread g_thread;
static std::atomic<uint32_t> g_frame{0};
static VkCommandPool g_pool = VK_NULL_HANDLE;
static VkExtent2D g_extent = {0, 0};

static bool create_instance() {
    VkApplicationInfo app = {};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.apiVersion = VK_MAKE_VERSION(1, 2, 0);
    VkInstanceCreateInfo ci = {};
    ci.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ci.pApplicationInfo = &app;
    return vkCreateInstance(&ci, nullptr, &g_inst) == VK_SUCCESS;
}

static bool create_device_and_queue() {
    uint32_t count = 0;
    vkEnumeratePhysicalDevices(g_inst, &count, nullptr);
    if (count == 0) return false;
    std::vector<VkPhysicalDevice> devs(count);
    vkEnumeratePhysicalDevices(g_inst, &count, devs.data());
    for (auto d : devs) {
        uint32_t qcount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(d, &qcount, nullptr);
        if (qcount == 0) continue;
        std::vector<VkQueueFamilyProperties> qprops(qcount);
        vkGetPhysicalDeviceQueueFamilyProperties(d, &qcount, qprops.data());
        for (uint32_t i = 0; i < qcount; ++i) {
            if ((qprops[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0) {
                g_phys = d;
                g_qfam = i;
                break;
            }
        }
        if (g_phys != VK_NULL_HANDLE) break;
    }
    if (g_phys == VK_NULL_HANDLE) return false;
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
    return vkCreateDevice(g_phys, &dci, nullptr, &g_dev) == VK_SUCCESS;
}

static void destroy_session() {
    g_run = false;
    if (g_thread.joinable()) g_thread.join();
    if (g_dev == VK_NULL_HANDLE) return;
    if (g_pool != VK_NULL_HANDLE) { vkDestroyCommandPool(g_dev, g_pool, nullptr); g_pool = VK_NULL_HANDLE; }
    for (auto fb : g_fbs) vkDestroyFramebuffer(g_dev, fb, nullptr);
    for (auto v : g_views) vkDestroyImageView(g_dev, v, nullptr);
    if (g_pass != VK_NULL_HANDLE) vkDestroyRenderPass(g_dev, g_pass, nullptr);
    if (g_swap != VK_NULL_HANDLE) vkDestroySwapchainKHR(g_dev, g_swap, nullptr);
    g_fbs.clear(); g_views.clear(); g_cmds.clear();
    g_pass = VK_NULL_HANDLE; g_swap = VK_NULL_HANDLE;
}

static int vk_start(void* native_window) {
    OHNativeWindow* win = (OHNativeWindow*)native_window;
    if (win == nullptr) return NX_ERR_SURFACE;
    uint32_t w = (uint32_t)OH_NativeWindow_GetNativeWindowWidth(win);
    uint32_t h = (uint32_t)OH_NativeWindow_GetNativeWindowHeight(win);
    if (w == 0 || h == 0) { w = 1280; h = 720; }

    VkSurfaceCreateInfoOHOS sci = {};
    sci.sType = VK_STRUCTURE_TYPE_SURFACE_CREATE_INFO_OHOS;
    sci.window = win;
    if (vkCreateSurfaceOHOS(g_inst, &sci, nullptr, &g_surf) != VK_SUCCESS) {
        OH_LOG_ERROR(LOG_APP, "vkdemo: create surface failed");
        return NX_ERR_SURFACE;
    }

    VkBool32 present = VK_FALSE;
    vkGetPhysicalDeviceSurfaceSupportKHR(g_phys, g_qfam, g_surf, &present);
    if (present != VK_TRUE) {
        OH_LOG_ERROR(LOG_APP, "vkdemo: no present support");
        return NX_ERR_ENGINE;
    }
    VkSurfaceCapabilitiesKHR caps = {};
    vkGetPhysicalDeviceSurfaceCapabilitiesKHR(g_phys, g_surf, &caps);
    uint32_t fmtCount = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(g_phys, g_surf, &fmtCount, nullptr);
    if (fmtCount == 0) return NX_ERR_ENGINE;
    std::vector<VkSurfaceFormatKHR> fmts(fmtCount);
    vkGetPhysicalDeviceSurfaceFormatsKHR(g_phys, g_surf, &fmtCount, fmts.data());

    VkExtent2D extent = caps.currentExtent;
    if (extent.width == 0xFFFFFFFFu) { extent.width = w; extent.height = h; }
    g_extent = extent;

    VkSwapchainCreateInfoKHR swci = {};
    swci.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    swci.surface = g_surf;
    swci.minImageCount = 2;
    swci.imageFormat = fmts[0].format;
    swci.imageColorSpace = fmts[0].colorSpace;
    swci.imageExtent = extent;
    swci.imageArrayLayers = 1;
    swci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    swci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    swci.queueFamilyIndexCount = 1;
    swci.pQueueFamilyIndices = &g_qfam;
    swci.preTransform = caps.currentTransform;
    swci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    swci.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    swci.clipped = VK_TRUE;
    if (vkCreateSwapchainKHR(g_dev, &swci, nullptr, &g_swap) != VK_SUCCESS) {
        OH_LOG_ERROR(LOG_APP, "vkdemo: create swapchain failed");
        return NX_ERR_ENGINE;
    }
    uint32_t imgCount = 0;
    vkGetSwapchainImagesKHR(g_dev, g_swap, &imgCount, nullptr);
    std::vector<VkImage> imgs(imgCount);
    vkGetSwapchainImagesKHR(g_dev, g_swap, &imgCount, imgs.data());
    g_views.resize(imgCount);
    for (uint32_t i = 0; i < imgCount; ++i) {
        VkImageViewCreateInfo vci = {};
        vci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        vci.image = imgs[i];
        vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vci.format = fmts[0].format;
        vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        if (vkCreateImageView(g_dev, &vci, nullptr, &g_views[i]) != VK_SUCCESS) return NX_ERR_ENGINE;
    }
    VkAttachmentDescription ad = {};
    ad.format = fmts[0].format;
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
    dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    VkRenderPassCreateInfo rpci = {};
    rpci.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    rpci.attachmentCount = 1;
    rpci.pAttachments = &ad;
    rpci.subpassCount = 1;
    rpci.pSubpasses = &sub;
    rpci.dependencyCount = 1;
    rpci.pDependencies = &dep;
    if (vkCreateRenderPass(g_dev, &rpci, nullptr, &g_pass) != VK_SUCCESS) return NX_ERR_ENGINE;

    g_fbs.resize(imgCount);
    for (uint32_t i = 0; i < imgCount; ++i) {
        VkFramebufferCreateInfo fci = {};
        fci.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        fci.renderPass = g_pass;
        fci.attachmentCount = 1;
        fci.pAttachments = &g_views[i];
        fci.width = extent.width;
        fci.height = extent.height;
        fci.layers = 1;
        if (vkCreateFramebuffer(g_dev, &fci, nullptr, &g_fbs[i]) != VK_SUCCESS) return NX_ERR_ENGINE;
    }
    VkCommandPoolCreateInfo cpci = {};
    cpci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    cpci.queueFamilyIndex = g_qfam;
    cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    if (vkCreateCommandPool(g_dev, &cpci, nullptr, &g_pool) != VK_SUCCESS) {
        return NX_ERR_ENGINE;
    }
    g_cmds.resize(imgCount);
    for (uint32_t i = 0; i < imgCount; ++i) {
        VkCommandBufferAllocateInfo ai = {};
        ai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        ai.commandPool = g_pool;
        ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ai.commandBufferCount = 1;
        if (vkAllocateCommandBuffers(g_dev, &ai, &g_cmds[i]) != VK_SUCCESS) {
            return NX_ERR_ENGINE;
        }
    }
    return 0;
}

static void render_loop() {
    while (g_run.load()) {
        uint32_t idx = 0;
        if (vkAcquireNextImageKHR(g_dev, g_swap, 1000000000ull, VK_NULL_HANDLE, VK_NULL_HANDLE, &idx) != VK_SUCCESS) {
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
            continue;
        }
        float t = (float)(g_frame.load() % 240) / 240.0f;
        float r = 0.5f + 0.5f * sinf(t * 6.28318f);
        float g = 0.5f + 0.5f * sinf(t * 6.28318f + 2.0944f);
        float b = 0.5f + 0.5f * sinf(t * 6.28318f + 4.18879f);
        VkClearValue cv = {};
        cv.color.float32[0] = r; cv.color.float32[1] = g; cv.color.float32[2] = b; cv.color.float32[3] = 1.0f;
        VkCommandBufferBeginInfo bbi = {};
        bbi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        vkBeginCommandBuffer(g_cmds[idx], &bbi);
        VkRenderPassBeginInfo rpb = {};
        rpb.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        rpb.renderPass = g_pass;
        rpb.framebuffer = g_fbs[idx];
        rpb.renderArea = { {0, 0}, {g_extent.width, g_extent.height} };
        rpb.clearValueCount = 1;
        rpb.pClearValues = &cv;
        vkCmdBeginRenderPass(g_cmds[idx], &rpb, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdEndRenderPass(g_cmds[idx]);
        vkEndCommandBuffer(g_cmds[idx]);
        VkSubmitInfo si = {};
        si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        si.commandBufferCount = 1;
        si.pCommandBuffers = &g_cmds[idx];
        vkQueueSubmit(g_queue, 1, &si, VK_NULL_HANDLE);
        VkPresentInfoKHR pi = {};
        pi.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
        pi.swapchainCount = 1;
        pi.pSwapchains = &g_swap;
        pi.pImageIndices = &idx;
        vkQueuePresentKHR(g_queue, &pi);
        vkQueueWaitIdle(g_queue);
        g_frame.fetch_add(1);
        std::this_thread::sleep_for(std::chrono::milliseconds(33));
    }
}

static int vk_init(const NxEngineConfig* config) {
    (void)config;
    if (!create_instance()) return NX_ERR_ENGINE;
    if (!create_device_and_queue()) return NX_ERR_ENGINE;
    vkGetDeviceQueue(g_dev, g_qfam, 0, &g_queue);
    return 0;
}

static int vk_session_start(const NxSessionConfig* session, void* native_window) {
    (void)session;
    int rc = vk_start(native_window);
    if (rc != 0) return rc;
    g_run = true;
    g_thread = std::thread(render_loop);
    return 0;
}

static int vk_session_stop(void) {
    destroy_session();
    return 0;
}

static void vk_shutdown(void) {
    destroy_session();
    if (g_dev != VK_NULL_HANDLE) { vkDestroyDevice(g_dev, nullptr); g_dev = VK_NULL_HANDLE; }
    if (g_inst != VK_NULL_HANDLE) { vkDestroyInstance(g_inst, nullptr); g_inst = VK_NULL_HANDLE; }
}

static const char* vk_version(void) {
    return "vkdemo 0.5.0";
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
