# 朝向与尺寸适配（surface / display 空间）

真机结论先说：**在 HarmonyOS 上 `VkSurfaceCapabilitiesKHR::currentExtent` 已经是「屏幕方向」的尺寸，
而 `preTransform = currentTransform` 表示「内容已按该变换准备好」，合成器不再旋转。**
所以引擎应当**直接按 `currentExtent` 排版，不要自己转**。

`entry/src/main/cpp/nx_orient.h` 仍然保留，用于换 `preTransform = IDENTITY`（让合成器代劳旋转）
或移植到别的平台时做 display → surface 映射；默认路径走恒等映射。

## 真机实测数据（Maleoon 920 / HarmonyOS 7）

| 场景 | `extent` | `transform` | `GET_BUFFER_GEOMETRY`（建链后） |
|---|---|---|---|
| 竖屏 | 1280×2598 | 1（IDENTITY） | 2598×1280 |
| 横屏 | 2832×1182 | 2（ROTATE_90） | 1182×2832 |

两次 `extent` 都等于**用户看到的画面尺寸**，内容按它排版即正立。
早期把 `transform=2` 当成「需要自己转 90°」，结果是把 16:9 卡片画成竖条，再被合成器原样输出，
表现为「又扁又歪、不满屏」——这条弯路写在 `docs/VERIFY-vkdemo.md` 里。

## 用法

默认（推荐，preTransform = currentTransform）：

```c
NxRect r = { 24, 24, extent.width - 48, extent.height - 48 };   // 直接在 extent 空间排版
```

需要自己控制旋转时（preTransform = IDENTITY）：

```c
#include "nx_orient.h"
uint32_t dw = nx_orient_display_w(extent.width, extent.height, caps.currentTransform);
uint32_t dh = nx_orient_display_h(extent.width, extent.height, caps.currentTransform);
NxRect s = nx_display_to_surface(r, extent.width, extent.height, caps.currentTransform);
```

`nx_display_to_surface()` 覆盖 `IDENTITY / ROTATE_90 / 180 / 270` 与三种 mirror 组合，并对越界矩形裁剪。

## 两个坑

1. **`GET_BUFFER_GEOMETRY` 读的时机**：建 surface 之前返回窗口默认几何，和 `currentExtent` 不一致，容易误判成差 90°。
   `vkdemo` 现在建链后复读一次并写进 `vk.log`（`geometry_now=...`），只作参考，不参与排版。
2. **不要用 `SET_BUFFER_GEOMETRY` 强行改窗口几何**：那是给生产端用的提示，改了会和 ArkUI 布局打架；
   正确做法是接受 `currentExtent`，旋转交给合成器。

## 尺寸变化（旋转）

- 旋转过程中的交换链会 out-of-date：引擎遇到 `VK_ERROR_OUT_OF_DATE_KHR` 停循环并写日志；
- 运行页在 `onAreaChange` 里 **350 ms 防抖**后 stop → start 重建会话，只用最终几何；
- `vkdemo` 的 `init` 复用已建 `VkInstance`，旋转不会反复初始化驱动。

## 真实引擎接进来时

- 视频/游戏帧按 `currentExtent` 做 letterbox，不要假设 16:9；
- 交换链重建后重新读 `currentExtent` 与 `currentTransform`；
- 若真实引擎内部有固定渲染分辨率，最后一步做 blit/采样到 `currentExtent` 的目标矩形。
