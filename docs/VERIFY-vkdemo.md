# vkdemo 真机验证记录（M3-B）

- 日期：2026-12-15
- 版本：NXDeck `v0.5.1`（首帧打通）、`v0.6.0`（朝向测试卡）
- 设备：HarmonyOS 7.0.0（API 26）真机，GPU **Maleoon 920**，Vulkan **1.3.309**
- 测试包：`nxdeck-vk.nxpack`（titleId `0100DEAD00000002`，`engine=vkdemo`）

## 一、渲染链路打通（v0.5.1）

XComponent → OHNativeWindow → `vkCreateSurfaceOHOS` → swapchain → 提交 → 上屏 全链路成立，
启动返回 `code=0`，渲染循环连续出帧 **228 帧**。

```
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

## 二、朝向与尺寸（v0.6.0，真机截图确认正立）

`vkdemo` 改为纯 `vkCmdClearAttachments` 拼装的**朝向测试卡**（外框 + 红上/绿左/黄右/蓝下 + 中心呼吸方块，
16:9 letterbox，不依赖着色器）。真机结果：

- 红色贴上边、绿色贴左边、黄色贴右边、蓝色贴下边；
- 四边框闭合，16:9 卡片在竖屏中居中并留黑边；
- 中心方块呼吸，渲染循环持续出帧（该轮 189 帧）。

```
stage=caps result=OK min=3 max=64 extent=1280x2598 transform=1
stage=swapchain result=OK extent=1280x2598
stage=swapchain geometry_now=2598x1280 display=1280x2598
render first_frame ok extent=1280x2598 format=37
render loop exit frames=189
```

`transform=1` 即 `VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR`：本机合成器不做旋转，映射走直通。

## 三、纠正一个早期误判

首版日志里 `GET_BUFFER_GEOMETRY=2598x1280` 与 `currentExtent=1280x2598` 相差 90°，当时判断「画面会旋转 90°」。
真机实测证明这是**读取时机造成的错觉**：建 surface 之前该属性返回窗口默认几何，与交换链无关。
`vkdemo` 现在建链后复读一次并写日志；`nx_orient.h` 仍按 `currentTransform` 做通用映射，
供 pre-transform 非 IDENTITY 的设备使用。

## 四、横屏、性能 HUD 与前后台（v0.7.0 → v0.7.2）

- 运行页请求横屏后，`extent` 变为 `2832x1182`、`transform=2`（ROTATE_90），
  `GET_BUFFER_GEOMETRY` 变成 `1182x2832`；
- 教训：`transform=2` **不代表要自己转 90°**。首版按 90° 映射把 16:9 卡片画成竖条，
  合成器按 `preTransform` 原样输出，画面又扁又歪、不满屏；
- v0.7.1 改为「按 `currentExtent` 直接排版 + 满屏贴边绘制」，真机确认**横屏满屏正立**：
  边框贴四周，红上 / 绿左 / 黄右 / 蓝下；
- 旋转会连续触发 `onAreaChange`，每触发一次就重建会话（日志里多次 `frames=1`），现改为 600 ms 防抖；
  切换瞬间的交换链会先报 `acquire=OUT_OF_DATE` 再重建，属预期；
- 性能 HUD 实测（demo 自己按 33 ms 节流，因此约 27–30 fps 属正常）：

```
stats 26.9 fps · p50 37.4 ms · p99 41.8 ms · 113 MB
```

- 前后台：早期 `onPageHide` 会把窗口恢复竖屏，而返回时 `aboutToAppear` 不再执行，没人再请求横屏，
  于是「切出去再回来方向变了」。v0.7.2 起：`onPageHide` 只停会话不改朝向，
  `onPageShow` 重新请求横屏并重启会话，只有真正离开页面（`aboutToDisappear`）才恢复竖屏。

## 五、已知限制

1. **`nx_orient.h` 的旋转分支未参与实际显示**：本机 `preTransform = currentTransform`，内容按 `currentExtent` 直接排版即正立；
   `ROTATE_90/180/270` 与 mirror 分支只用于换 `preTransform = IDENTITY` 的场景，无真机实测。
2. **仅验证「能上屏」**：`vkdemo` 只用 clear 类命令，未覆盖纹理、着色器管线、多帧并发。
3. **帧率/内存未采样**：当前 33 ms 固定节流，不代表真实负载能力（下一步 M3-C）。
4. **控件遮挡**：已改为 3.5 秒自动隐藏、点按唤出；HUD 与返回按钮分处右上/左上。
