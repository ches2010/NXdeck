# 朝向与尺寸适配（surface / display 空间）

真机上最容易翻车的一环：**swapchain 图像的空间，和用户看到的画面不是同一个坐标系**。

- **surface 空间**：swapchain 图像的像素网格，尺寸就是 `VkSurfaceCapabilitiesKHR::currentExtent`。
- **display 空间**：合成器按 `currentTransform` 旋转/镜像之后、用户实际看到的坐标系。

引擎里所有 2D 内容（HUD、视频帧、测试卡）都应该在 **display 空间**里排版，最后一步再映射到 surface 空间。
`entry/src/main/cpp/nx_orient.h` 提供这套映射（header-only，无需额外链接）。

## API

```c
#include "nx_orient.h"

uint32_t dw = nx_orient_display_w(extent.width, extent.height, caps.currentTransform);
uint32_t dh = nx_orient_display_h(extent.width, extent.height, caps.currentTransform);

NxRect r = { 100, 40, 320, 18 };                       // display 空间
NxRect s = nx_display_to_surface(r, extent.width, extent.height, caps.currentTransform);
// s 才是 vkCmdClearRect / 视口 / 裁剪要用的矩形
```

`nx_display_to_surface()` 覆盖 `IDENTITY / ROTATE_90 / 180 / 270` 与三种 mirror 组合，并对越界矩形做裁剪。

## 两个坑

1. **`GET_BUFFER_GEOMETRY` 要在 surface 建立之后读**。
   建 surface 之前它返回的是窗口默认几何（本例 `2598x1280` 横向），和 `currentExtent`（`1280x2598` 纵向）不一致，容易误判成「差 90°」。
   `vkdemo` 现在会在 swapchain 建立后再读一次并写进 `vk.log`：

   ```
   stage=caps ... extent=1280x2598 transform=1
   stage=swapchain geometry_now=... display=1280x2598
   ```

2. **不要用 `SET_BUFFER_GEOMETRY` 强行改窗口几何**。
   那是给生产端用的提示，改了会和 ArkUI 的布局打架；正确做法是接受 `currentExtent`，在绘制时做映射。

## 自检方法

`vkdemo` 现在画一张**朝向测试卡**，全部用 `vkCmdClearAttachments` 的矩形拼出来（不依赖着色器）：

```
┌──────────────────────────┐
│        ▬ 红（上）         │
│  ▮                       │
│ 绿                        │
│  （左）      █ 呼吸方块    │
│                        ▮  │
│                        黄（右）
│        ▬ 蓝（下）         │
└──────────────────────────┘
```

- 红色必须在上、绿色在左、黄色在右、蓝色在下，方框四边闭合、内层是 16:9 卡片；
- 中间方块随帧呼吸（证明渲染循环在跑）；
- 任一条错位，就是 `currentTransform` 的映射分支需要调整。

## 真实引擎接进来时

- 视频/游戏画面按源宽高比在 display 空间里做 letterbox，再一次性映射；
- 如果引擎自己出的是「源分辨率帧缓冲」，用 blit/采样到映射后的目标矩形，而不是直接把源分辨率当 swapchain extent；
- 交换链重建（尺寸变化 / `VK_ERROR_OUT_OF_DATE_KHR`）后要重新算 `currentExtent` 与 `currentTransform`，本仓库的 `vkdemo` 遇到 out-of-date 会停掉循环并写日志。
