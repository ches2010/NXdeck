# 生态检索：Switch 原生执行 / 鸿蒙 HLE 已有工作（2026-12-16）

> 目的：在自研引擎开工前，确认「NSO 静态重写 + Horizon HLE + NVN→GPU」这条路线是否已有可用实现。
> 结论：**有，而且不止一个**；其中一条已在鸿蒙真机（Maleoon 910/920）跑通，许可为 MIT。
> 本文所有数字与状态均来自 GitHub API 与仓库原文，检索时间 2026-12-16；「项目自述」与「我方核实」分开标注。

## 0. 结论

1. `seedds/nxnative`（MIT，**17,769★**，2026-12-16 仍在更新）已经把「NSO 重写器 + Horizon HLE + NVN→Metal/Vulkan」完整实现，代码量在 5,000+ 文件量级；
2. 它的鸿蒙分支 `hashiqi12138/nxnative` 已有 `dm/ohos/` 平台层（NAPI、XComponent→`VkSurfaceOHOS`、OHAudio、HAP 工程、交叉编译脚本），并把上游改动收敛成 16 个补丁；
3. `hashiqi12138/nxohos`（MIT）在此之上做成「通用宿主 HAP（3–5 MB）+ 每游戏 `.nxpk`」的成品形态，自述在 **Maleoon 910 / HarmonyOS 7.0.0.111 / API 26** 上有 4 款真机认证；
4. `rootrd/dontstarve-harmony`（MIT）是另一条独立实现，明确写 **Maleoon 920** 上「世界内可玩」，含 `nvn_vulkan.c`（521 KB）与 BC→ASTC 现编；
5. 因此我们方案书里「E1 重写器 / E2 线程与 TLS / E3 NVN 首帧 / E4 着色器」**不需要从零写**，改为「复用 + 适配 + 补壳」更合理。

## 1. 谱系

```
seedds/nxnative            (MIT, Apple 平台, NSO 重写 + HLE + NVN→Metal/Vulkan)
  ├─ hashiqi12138/nxnative (fork, + dm/ohos 鸿蒙平台层, 16 补丁)
  │    └─ hashiqi12138/nxohos (MIT, 通用宿主 HAP + .nxpk 分发 + 工具链)
  └─ (nx2ohos/nx2ohos 原 fork 已 404，内容由上面两支承接)

jhaizhou-ops/d2r-mobile    (MIT, 单游戏鸿蒙兼容层, dm/ 同源)
  ├─ rootrd/dontstarve-harmony (MIT, Maleoon 920, HLE + NVN→Vulkan)
  └─ Desm0nt/diablo3-port      (MIT, Android)

独立路线：
  fedebuonco/nxrt (Unlicense, 静态重编译运行时：loader/kernel/HLE/NVN)
  Chakeyy/Solistia-Android (MIT, Android NCE + NVN-over-Vulkan)
  voland-emu/Voland (GPL-2.0, wasm/WebGPU, 无 JIT 的 AOT 思路)
```

## 2. 逐项目卡片

### 2.1 `seedds/nxnative` —— 事实上的上游

| 项 | 值 |
|---|---|
| 许可 / 星标 | MIT / 17,769★（3,276 fork） |
| 时间 | 创建 2026-10-13，最后推送 2026-12-16 |
| 形态 | macOS 上把自有游戏打包成 Mac App 或未签名 IPA；「不是模拟器」 |
| 关键代码 | `dm/tools/patch_nso.py`（175 KB）、`dm/host/loader.c`（98 KB）、`hle_svc.c` 129 KB、`hle_thread.c` 130 KB、`hle_fs.c` 173 KB、`hle_hid.c` 189 KB、`hle_audio.c` 116 KB、`hle_audren.c` 69 KB、`hle_net.c` 50 KB、`hle_codec.c` 35 KB、`hle_movie.c` 100 KB、`hle_swkbd.c` 26 KB、`hle_ldn.c` 67 KB、`hle_oe.c` 54 KB |
| 图形 | `dm/gfx/nvn/hle_nvn.c` 495 KB、`nvn_mtl.m` 2.9 MB（Metal）、`dm/gfx/vk/hle_vk.m` 301 KB（**Vulkan 后端存在**）、`dm/gfx/gl/hle_gl.m` 354 KB |
| 着色器 | `dm/gfx/tools/vk_shaders.py` 49 KB、`vk_spirv.cpp` 24 KB、`dm/gfx/tests/t_vk_spirv.c` 40 KB |
| 覆盖面 | `dm/games/` 下大量逐游戏 profile（含多款 Switch 2） |

**判断**：我们的 E1–E4 在这里基本都有对应实现；Vulkan 后端不是空白。

### 2.2 `hashiqi12138/nxnative` —— 鸿蒙平台层

| 项 | 值 |
|---|---|
| 形态 | 上游 fork（领先 10 提交、落后 0，2026-11-15 记录） |
| 平台文件 | `dm/ohos/napi_bridge.c` 15 KB、`front_ohos.c` 14 KB、`gfx_vk_present_ohos.c` 67 KB（surfaceId→`OHNativeWindow`→`VkSurfaceOHOS`）、`audiotoolbox_ohos.c` 11 KB、`perf_ohos.c` 10 KB、`ohos_diag.c` 10 KB |
| 构建 | `build_ohos.py` 17 KB、`mkhap.py` 17 KB、`devpush.py` 18 KB、`e2e_smoke.py` 23 KB |
| 补丁 | `dm/ohos/patches/` 27 个 patch（含 `loader.c`、`hle_thread.c`、`hle_svc.c`、`nso_asm.py`、`patch_nso.py`） |
| HAP 壳 | `dm/ohos/hap/`：`Index.ets` 99 KB、`SettingsPage.ets` 46 KB、`GameLibrary.ets` 30 KB、`SaveData.ets` 16 KB、`DiagHud.ets` 3 KB |

**判断**：鸿蒙侧最难的几件事（surface/present、音频、崩溃转 hilog、HAP 打包、真机快循环）已经有实现。

### 2.3 `hashiqi12138/nxohos` —— 成品形态与自述战绩

| 项 | 值 |
|---|---|
| 许可 | MIT（LICENSE 明示上游 `seedds/nxnative`、`shirai91/nx2ohos`） |
| 时间 | 创建 2026-11-08，推送 2026-12-15 |
| 形态 | 通用宿主 HAP 3–5 MB + 每游戏 `.nxpk`（80 字节头 + tar），游戏数据永不进 HAP |
| 自述战绩 | 659 profile（610 S1 / 49 S2）；**4 款真机认证**：TotK（峰值 61 fps、洞穴 5–6 fps）、BotW（1080p 6–7 fps）、Celeste（36 fps）、Fast Fusion（S2，赛道 9–12 fps）；测试机 Pura 70 Pro+ / Maleoon 910 / HarmonyOS 7.0.0.111 / API 26 |
| 诚实度参考 | `ROADMAP.zh-CN.md`（2026-11-15）当时状态是「游戏线程到达 `nnosInitialize`」，P0 尚未出关——说明战绩是 11 月中旬之后拿到的 |

**判断**：与我们目标平台（HarmonyOS 7 / API 26 / Maleoon）几乎重合；但其「4 款认证」为项目自述，我们尚未独立复验。

### 2.4 `rootrd/dontstarve-harmony` —— Maleoon 920 上的独立实现

| 项 | 值 |
|---|---|
| 许可 / 星标 | MIT / 6★；最后推送 2026-10-25（已停更约 7 周） |
| 形态 | 饥荒联机版 Switch 版原生移植：HLE 宿主 + NVN→Vulkan 重放 + ArkTS 壳 |
| 关键代码 | `dm/gfx/nvn/nvn_vulkan.c` 521 KB、`hle_nvn.c` 167 KB、`hle_thread.c` 94 KB、`hle_fs.c` 89 KB、`dm/tools/patch_nso.py` 87 KB |
| 已解问题 | 视口 Y 翻、混合因子表错位、着色器库 96→222 键、**Maleoon 不支持 BC → 设备端 BC1/3/4/5 现编 ASTC 4×4 + 落盘缓存** |
| 已知遗留 | 地面贴图噪点、丢唤醒根因未修（伪唤醒兜底）、渲染通道附件级/层未区分、世界内提交帧率 23.7–30 fps、p99 250 ms |

**判断**：与我们的 GPU（Maleoon 920）完全同型，其 BC→ASTC 方案可直接借用；但项目已停更，适合作参考而非基座。

### 2.5 其他可参考

| 项目 | 许可/星标 | 价值 |
|---|---|---|
| `jhaizhou-ops/d2r-mobile` | MIT / 5,481★ | 鸿蒙已验证的单游戏兼容层，`dm/` 同源，HLE 分层清楚 |
| `fedebuonco/nxrt` | Unlicense / 4★ | 「静态重编译运行时」库化：loader、kernel、IPC、HLE、NVN→Metal/Vulkan，Vulkan 路径未复验 |
| `Chakeyy/Solistia-Android` | MIT / 33★ | Android 上 NCE + NVN-over-Vulkan，可看 Android 侧平台差异 |
| `Lucas-blip-png/dkb-pc-recomp` | 1,755★ | Switch 2 静态重编译到 PC + Vulkan，验证「离线重编译」工程可行性 |
| `aoxzh/bayo3-recomp` | 72★ | ARM→C++ 重编译器 + Horizon/NVN 运行时 + Vulkan |
| `voland-emu/Voland` | GPL-2.0 / 40★ | wasm/WebGPU，天生无 JIT，AOT 架构参考 |

## 3. 与我们 E0–E6 的对照

| 我们的阶段 | 已有实现 | 结论 |
|---|---|---|
| E0 空引擎骨架 | 不需要：引擎本体已存在 | 改为「适配层 + 路由」 |
| E1 NSO 重写器 v0 | `dm/tools/patch_nso.py`、`nso_match.py`、`nso_asm.py` | 直接复用（含 16 KB 段与指令级补丁） |
| E2 线程/TLS/异常 | `hle_thread.c`、`hle_svc.c`、`crash.c` 补丁、`hle_jit.c` | 直接复用；`tpidr_el0` 方案已被实践检验 |
| E3 NVN 首帧 | `hle_nvn.c` + `nvn_mtl.m` / `hle_vk.m` + `gfx_vk_present_ohos.c` | 复用；鸿蒙 present 已通 |
| E4 着色器翻译 | `vk_shaders.py`、`vk_spirv.cpp`、`t_vk_spirv` | 复用；离线翻译已有 |
| E5 真实镜像 | `dm/games/*` 逐游戏 profile | 复用 + 逐游戏适配 |
| E6 音频/输入/存档 | `hle_audio.c`、`hle_audren.c`、`hle_hid.c`、`SaveData.ets` | 复用 |

**我们的差异化仍在壳这一层**：引擎契约 ABI、`.nxpack` 容器、引擎路由与自检、诊断导出、存档快照、CI/Release 与未签名 HAP 交付——这些上游没有，也不需要改。

## 4. 三条路线

### 路线 A（建议）：以 `hashiqi12138/nxnative` 的 `dm` 为引擎内核

- 做法：把 `dm` 编成 `libnxdeckengine.so`，实现 `nx_engine_api`（init/start/stop/shutdown），`nx_host.cpp` 的 `kCandidates` 增加该名；`.nxpack` 的 `manifest.engine` 写 `deck`。
- 复用：NSO 重写、HLE、NVN→Vulkan、鸿蒙 present、音频、输入、存档路径。
- 我们写：适配层（约 1–2 千行）、构建链（OHOS 交叉编译进 CI）、包格式映射、逐游戏 profile 校验。
- 首帧预期：**3–6 周**（含真机联调），而非 30–50 人月。
- 风险：上游同步（16 补丁队列）、仓库体积（1.5 GB）、重写器依赖 macOS 工具链的部分需在 Linux/OHOS 上验证、逐游戏适配不可省。

### 路线 B：以 `dontstarve-harmony` 为 Vulkan 参考，自建薄宿主

- 取它的 `nvn_vulkan.c` 与 BC→ASTC 方案，配我们的载体与契约；项目已停更，需自己接手维护。
- 适合：只想跑少量游戏、希望代码量可控（~50 万行级）。

### 路线 C：继续自研（原方案）

- 只有在「A/B 的许可或质量不可接受」时才成立；当前证据不支持这个前提。

## 5. 许可与合规

- 上游为 MIT：保留版权声明即可商用/闭源分发；`dm/third_party/` 含 Ryujinx（MIT）、vulkan-headers（Apache-2.0/MIT）、flip、libdeflate、bcdec、imgui 等，需在 `NOTICE` 中列明。
- 与本仓库 Apache-2.0 并存：引擎作为独立目录/独立 `.so` 引入，各自保留 LICENSE，不混合声明。
- 红线不变：不收录游戏内容、密钥、固件、签名证书；`.nxpack` 与镜像均不入库。

## 6. 建议的下一步

1. 拉 `hashiqi12138/nxnative`，用 `dm/ohos/build_ohos.py --lib` 在 Linux + OHOS SDK 上编出 `libdmhost.so`（先不接壳）；
2. 写 `deck_adapter.c`，把 `dm` 的 front/start/stop 映射到 `nx_engine_api`，产出 `libnxdeckengine.so`（ids=`deck`）；
3. 真机跑通「引擎自检 → 首帧」，再决定是否把 `.nxpk` 映射进 `.nxpack`；
4. 依结果把《自研引擎构建方案》升到 v1.1：把「自研」改为「复用 + 适配」，工作量与里程碑重写。

> 待用户决策：A / B / C。选 A 的话，上面 1–2 步可以直接开工，不需要等上游。
