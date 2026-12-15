// SPDX-License-Identifier: Apache-2.0
// Display <-> surface rectangle mapping for OHOS Vulkan surfaces.
//
// A swapchain image lives in SURFACE space (its extent is
// VkSurfaceCapabilitiesKHR::currentExtent). What the user actually sees is
// DISPLAY space: the same image after the compositor applies
// currentTransform (rotation / mirroring). Any engine that draws 2D content
// should author rectangles in DISPLAY space and convert them here, otherwise
// the picture comes out rotated on devices whose pre-transform is not
// IDENTITY.
//
// Header-only so every engine can use it without extra link flags.
#ifndef NX_ORIENT_H
#define NX_ORIENT_H

#include <stdint.h>
#include <vulkan/vulkan.h>

typedef struct NxRect {
    int32_t  x;
    int32_t  y;
    uint32_t w;
    uint32_t h;
} NxRect;

static inline uint32_t nx_orient_display_w(uint32_t sw, uint32_t sh, VkSurfaceTransformFlagBitsKHR t) {
    return (t == VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR || t == VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR) ? sh : sw;
}

static inline uint32_t nx_orient_display_h(uint32_t sw, uint32_t sh, VkSurfaceTransformFlagBitsKHR t) {
    return (t == VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR || t == VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR) ? sw : sh;
}

static inline int32_t nx_orient_clamp(int32_t v, int32_t lo, int32_t hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

// Convert a display-space rectangle into surface (swapchain image) space.
// sw/sh are the swapchain extent; t is caps.currentTransform.
static inline NxRect nx_display_to_surface(NxRect r, uint32_t sw, uint32_t sh,
                                           VkSurfaceTransformFlagBitsKHR t) {
    int64_t u0 = r.x;
    int64_t v0 = r.y;
    int64_t u1 = u0 + (int64_t)r.w;
    int64_t v1 = v0 + (int64_t)r.h;
    int64_t x0 = u0, y0 = v0, x1 = u1, y1 = v1;

    switch (t) {
        case VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR:
            // display(u,v) = (sh - 1 - y, x)
            x0 = v0;
            x1 = v1;
            y0 = (int64_t)sh - u1;
            y1 = (int64_t)sh - u0;
            break;
        case VK_SURFACE_TRANSFORM_ROTATE_180_BIT_KHR:
            x0 = (int64_t)sw - u1;
            x1 = (int64_t)sw - u0;
            y0 = (int64_t)sh - v1;
            y1 = (int64_t)sh - v0;
            break;
        case VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR:
            // display(u,v) = (y, sw - 1 - x)
            x0 = (int64_t)sw - v1;
            x1 = (int64_t)sw - v0;
            y0 = u0;
            y1 = u1;
            break;
        case VK_SURFACE_TRANSFORM_HORIZONTAL_MIRROR_BIT_KHR:
            x0 = (int64_t)sw - u1;
            x1 = (int64_t)sw - u0;
            break;
        case VK_SURFACE_TRANSFORM_HORIZONTAL_MIRROR_ROTATE_90_BIT_KHR:
            x0 = v0;
            x1 = v1;
            y0 = u0;
            y1 = u1;
            break;
        case VK_SURFACE_TRANSFORM_HORIZONTAL_MIRROR_ROTATE_180_BIT_KHR:
            y0 = (int64_t)sh - v1;
            y1 = (int64_t)sh - v0;
            break;
        case VK_SURFACE_TRANSFORM_HORIZONTAL_MIRROR_ROTATE_270_BIT_KHR:
            x0 = v0;
            x1 = v1;
            y0 = (int64_t)sh - u1;
            y1 = (int64_t)sh - u0;
            break;
        case VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR:
        default:
            break;
    }

    int32_t cx0 = nx_orient_clamp((int32_t)x0, 0, (int32_t)sw);
    int32_t cx1 = nx_orient_clamp((int32_t)x1, 0, (int32_t)sw);
    int32_t cy0 = nx_orient_clamp((int32_t)y0, 0, (int32_t)sh);
    int32_t cy1 = nx_orient_clamp((int32_t)y1, 0, (int32_t)sh);
    NxRect out;
    out.x = cx0 < cx1 ? cx0 : cx1;
    out.y = cy0 < cy1 ? cy0 : cy1;
    out.w = (uint32_t)(cx1 > cx0 ? cx1 - cx0 : 0);
    out.h = (uint32_t)(cy1 > cy0 ? cy1 - cy0 : 0);
    return out;
}

#endif /* NX_ORIENT_H */
