# vkdemo 真机验证记录（M3-B）

- 日期：2026-12-15
- 版本：NXDeck `v0.5.1`（`nxhost 0.5.1`，引擎 `vkdemo 0.6.0`）
- 设备：HarmonyOS 7.0.0（API 26）真机，GPU **Maleoon 920**，Vulkan **1.3.309**
- 测试包：`nxdeck-vk.nxpack`（titleId `0100DEAD00000002`，`engine=vkdemo`）

## 结论

XComponent → OHNativeWindow → `vkCreateSurfaceOHOS` → swapchain → 提交 → 上屏 全链路在真机成立，
启动返回 `code=0`，渲染循环连续出帧 **228 帧**后由用户退出。

## 证据（应用内诊断导出 `vk.log` 摘录）

```
init abi=1
stage=instance result=OK exts=2 khr_surface=1 ohos_surface=1
device="Maleoon 920" api=1.3.309 queues=1 graphics=1
stage=surface result=OK geometry=2598x1280 (rc=0)
queue_family=0 graphics=1 present=1 result=OK
device_exts=98 swapchain=1
stage=device result=OK
stage=caps result=OK min=3 max=64 extent=1280x2598
stage=formats count=9 format=37 colorspace=0
stage=swapchain result=OK extent=1280x2598
stage=swapchain_images count=4
stage=render_pass result=OK
stage=command_pool result=OK
stage=command_buffers count=4 result=OK
stage=semaphores result=OK
session started
render first_frame ok extent=1280x2598 format=37
render loop exit frames=228
```

配合 `nxdeck.log`：`launch 0100DEAD00000002 engine=vkdemo code=0`。

## 已知限制 / 后续

1. **旋转 90°**：`GET_BUFFER_GEOMETRY` 给的是横向缓冲区 `2598x1280`，交换链 `currentExtent` 是纵向 `1280x2598`。
   全屏清屏不受影响，但真实引擎出画面时必须按 `caps.currentTransform` 做旋转/缩放，否则画面会歪。
2. 仅验证「能上屏」，未验证复杂管线（纹理、着色器、多帧并发）：`vkdemo` 只做 `CLEAR`。
3. 帧率未测：当前 33 ms 节流的固定节奏，不代表真实负载能力。
