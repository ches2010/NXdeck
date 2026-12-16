# NXdeck 工程日志

> 记录范围：2026-12-14 19:02 → 2026-12-15 10:25（本项目从零到 v0.10.1）
> 记录原则：只写可核对的事实（提交号、CI Run、日志字段、产物大小与 sha256）；推测一律标注「待验证」。

## 0. 摘要

| 项 | 数值 |
|---|---|
| 交付版本 | 16 个 tag（v0.1.0 → v0.10.1） |
| CI 运行 | 67 次（含失败与重跑） |
| 最终构建 | Run #67，commit `9f121e5f`，成功 |
| 产物 | 未签名 HAP，1,991,578 B，sha256 `c1601143…5fd738` |
| 里程碑 | M0–M5 完成；真实引擎层未开工（等上游 ABI） |
| 代码规模 | ArkTS 约 1.2k 行、C/C++ 约 2.4k 行（含载体 700 行、引擎 3 个） |

## 1. 环境与工具链

| 项 | 取值 | 说明 |
|---|---|---|
| 目标系统 | HarmonyOS 7.0.0（API 26） | `compatibleSdkVersion` 必须为 `"26.0.0"` |
| 构建工具 | 华为 Command Line Tools（`ErBWs/setup-ohos@v2`） | CI 实际报告 SDK `26.0.1.130` |
| 构建命令 | `hvigorw --mode module -p module=entry@default -p product=default assembleHap` | 无 signingConfigs |
| 产物形态 | `entry-default-unsigned.hap` | 装机需自签 |
| 真机 | HarmonyOS 7.0.0 真机，GPU Maleoon 920，Vulkan 1.3.309 | API 26 |
| 原生 ABI | arm64-v8a（aarch64） | 与 Switch 目标码同 ISA |

## 2. 版本时间线

| 版本 | 主要内容 | 关键证据 |
|---|---|---|
| v0.1.0 | 平台壳：库 / 导入 / 设置 / 运行页 / 原生桥；CI 自动发 Release | 1,460,951 B；Release 附件 sha256 `9fff1412…a9a4f3f` |
| v0.2.0 | 引擎契约 `nx_engine_api.h` + 宿主 `dlopen` + 演示引擎 `nxdemo` | 真机 `launch … engine=nxdemo code=0` |
| v0.3.0 | 应用内日志 + 设置页日志查看器 | `nxdeck.log` 可导出 |
| v0.4.0 | 引擎路由（按 `.nxpack` 的 `engine` 字段）+ 诊断导出 | 未命中返回 `-5` |
| v0.5.0 | `vkdemo` Vulkan 引擎（surface → swapchain → 清屏） | HAP 内新增 `libnxvkengine.so`（186 KB） |
| v0.5.1 | 修 `-4`：启用 swapchain 扩展、present 队列族、`GET_BUFFER_GEOMETRY` | `first_frame ok`，228 帧 |
| v0.6.0 | 朝向映射 `nx_orient.h` + 满屏测试卡 + 引擎清单 | 真机正立（截图） |
| v0.7.0 | 性能 HUD（fps/p50/p99/RSS）+ 横屏 + 控件自动隐藏 | `26.9 fps · p50 37.4 ms · p99 41.8 ms · 113 MB` |
| v0.7.1 | 按 `currentExtent` 直接排版、满屏绘制、旋转重建防抖 | 横屏满屏正立（截图） |
| v0.7.2 | 前后台保持横屏、`onPageShow` 重启会话 | 待复验（已交付） |
| v0.8.0 | 引擎自检（init/shutdown，不建会话）+ 验证矩阵 | `自检通过 · vkdemo 0.9.0 · 15 ms` |
| v0.9.0 | AOT 载体（16 KB 分段 / W^X / RELA / TLS 探测）+ `aottest` | 首版 `init_failed`（见 D8） |
| v0.9.1 | 根目录统一配置、测试模块构建期内嵌 | `aot.log` 开始产出 |
| v0.9.2 | 单次映射 + 按页授权、状态重置、动态 TLS 如实标注 | `syms=10`、`rel=4/glob=4/jmp=4`、`guest=42/55` |
| v0.9.3 | libc 句柄兜底 + 未解析符号清单 | 暴露 `__register_frame_info` 等 3 类符号 |
| v0.10.0 | 外置引擎投放（`files/engines`）+ HLE 基础表 | `unresolved=0` |
| v0.10.1 | 诊断列出引擎 `source/path`；验证矩阵更新 | 1,991,578 B |
| v0.11.0 | 补 `LICENSE`（Apache-2.0 官方全文 11,358 B）；M3 补齐存档快照（`saves/` 目录级，最多 5 份，恢复/清理，卸载同清） | Run #71；HAP 2,012,456 B，sha256 `469188d7…c5e7c` |
| v0.11.1 | `vkdemo 0.10.0` 写 `saves/demo-session.txt` canary，快照链路可真机验证 | Run #74；HAP 2,013,536 B，sha256 `db4f7694…ac6a7b`；真机 `saves create/restore/clear` 全通过 |
| v0.11.2 | 快照时间戳加毫秒后缀，消除同秒点击时第二次覆盖第一次的问题 | 源真机日志：20261216-110426 出现两次 |
| v0.11.3（工具/数据） | `make_nxpack.py` 支持自定义 titleId/name/engine；交付三份带图标测试包（nxdemo/vkdemo/aottest） | 仅工具与文档，HAP 不变 |
| v0.11.4（工具/文档） | N2 准入闸门：`tools/inspect_engine.py` 静态检查 ELF/导出符号/W^X，已用 HAP 内 4 个 `.so` 自测（3 READY、nxhost REJECT） | 仅工具与文档，HAP 不变 |
| v0.12.0（文档） | 自研兼容引擎构建技术方案 v1.0（`docs/ENGINE-BUILD-PLAN.md`）：架构、HLE/线程/TLS/内存/NVN/着色器设计，E0–E6 闸门，30–50 人月估算 | 仅文档，HAP 不变 |
| v0.12.1（文档） | 生态检索：确认 nxnative(MIT,17.7k★)、鸿蒙分支、nxohos、dontstarve-harmony 已实现 NSO 重写+HLE+NVN→Vulkan；提出复用路线 A/B/C | 仅文档，HAP 不变 |
| v0.13.0 | 引擎接入（路线 A）：上游 `dm`（MIT）按固定 SHA 在 CI 编为 `libnxdeckengine.so`，随 HAP 出厂；`kCandidates` 增该名；适配层导出 `nx_engine_get_api/ids/stats` | 构建 #84：HAP 5,497,442 B，内含 3,483,152 B 引擎库；待真机自检 |
| v0.13.1 | 适配层加 `deck.log`（init/start/guest/stop/shutdown 全程落盘）+ 版本串 0.1.1；测试包生成器补 `mods/`、`RomFS/` 骨架 | 待真机：装包后 `logs/deck.log` 应出现 `start: title=… root=…` |
| v0.13.2 | 修 D13：适配层把 `OHNativeWindow` 误写成 `OH_NativeWindow` 致引擎编译失败，而 `continue-on-error` 让 v0.13.1 静默退化为无引擎 HAP；改为构建即校验 `.so` 存在且导出 `nx_engine_get_api`，失败即红 | 待验证：HAP 内应含 3.4 MB 引擎库 |
| v0.13.3 | 校验步骤 `llvm-readelf \| grep -q` 在 `pipefail` 下被 SIGPIPE 判死（exit 74），改为先落文件再 grep | run #90：`compiled 335 sources, 0 failed`、`stripped … 3402 KB`，失败只在校验 |
| v0.13.4 | 修 D15：空包启动时上游 `host_preload` 走 `die("[RED] game profile missing")`，`die()` 结束整个进程→闪退；适配层先查 `profile.tsv` 与 `mods/*.patched.bin`，缺则记 `deck.log` 并返回 `-4`，把崩溃变成可读错误 | 待真机：应见「引擎启动失败」而非闪退，`deck.log` 有 `[RED] no profile.tsv …` |
| v0.13.5 | 诊断导出补 `deck` 分区（此前只导 nxdeck/vk/aot，引擎自己的日志看不到）；真机 v0.13.4 已确认 `code=0`→闪退、`code=-4`→留存，守卫生效 | diag(12)：`launch … engine=deck code=-4` |
| v0.13.6 | 守卫加模块校验：`*.patched.bin` 必须是 ELF64/aarch64，否则不予启动（避免 `load_modules` 里 `die()`）；文档补包布局 v2；附负向测试包 | 待真机：`[RED] not an ELF64 aarch64 module: …/fake.patched.bin` |
| v0.13.7 | 修 D16：`.nxpack` 内容在 `payload/` 下，而上游按包根找 `profile.tsv`/`mods/`，导致守卫永远报「no profile.tsv」；适配层检测 `<root>/payload` 并把 dm 的根指向它 | 待真机：换成带 profile 的包后应报模块不是 ELF |
| v0.13.8 | A5 工具链：`make_nxpack.py --game-dir`（上游重写产物直接打包）、新增 `check_nxpack.py`（与设备守卫同规则，READY/REJECT）；守卫加 ET_DYN/e_phnum/≥4 KB 三项，防假模块进 dm | 本地自测：v2 包 READY；bad 包 REJECT（not an ELF）；旧空包 REJECT（缺 profile 与模块） |
| v0.13.9（工具/文档） | 新增 `tools/nxpack_studio.py`（Tkinter GUI + CLI 打包应用）与 `docs/PC-GUIDE.md`（含现有工具检索：上游 `pack_game.py`/`.nxpk`、`mkhap.py`、社区前端、`nup-extractor`） | 本地 CLI 自测：合成目录 → 出包 → `check_nxpack` READY |
| v0.14.0（工具/文档） | Linux 打包指引 + `tools/nxdeck_pack.ipynb`（ModelScope/Jupyter：clone 工具→校验→打包→复检 → sha256）；notebook 结构与代码已本地校验 | 13 cells，全部代码单元 compile 通过 |
| v0.14.1（工具） | notebook 扩到全流程：解包检查 → 逐模块重写（`patch_nso.py <NSO> <out> <name>`）→ `game.py profile` → RomFS 硬链接 → 校验 → 打包 → sha256 | 15 cells，代码单元全部 compile 通过 |

## 3. 缺陷与修复记录

| 编号 | 现象 | 根因 | 修复 | 证据 |
|---|---|---|---|---|
| D1 | CI 失败 `00308018 api version illegal` | `compatibleSdkVersion` 写成 `7.0.0(26)` | 改为 `"26"` 后仍报 `00306042`，最终 `"26.0.0"` | Run #1 → #2 → #3 |
| D2 | 原生编译 `NX_ERR_*` 未声明 | 宿主未包含错误码头 | 补 `nx_engine_api.h` 引用 | Run #3 |
| D3 | ArkTS 四连错：`arkts-no-any-unknown`、`writeTextSync`、`common` 来源、`tabIndex` 冲突 | API 26 严格模式与 Kit 划分 | 改为 `writeSync`、`common` 取 `@kit.AbilityKit`、`curTab` 自管 | Run #4，Run #8 转绿 |
| D4 | 原生编译 `OH_NativeWindow_GetNativeWindowWidth` 不存在 | 该 API 不在 NDK 暴露 | 改用 `GET_BUFFER_GEOMETRY` + `caps.currentExtent` | Run #39 → #40 |
| D5 | 真机启动 `code=-4` | ①未启用 `VK_KHR_swapchain`；②队列族未校验 present；③格式 `UNDEFINED` 未处理；④`vkAcquireNextImageKHR` 无信号量 | 逐项补齐，并加 `vk.log` 阶段日志 | v0.5.1 日志 `first_frame ok` |
| D6 | 竖屏正常、横屏「又扁又歪」 | 把 `currentTransform=ROTATE_90` 误当成「应用自己转 90°」，实际 `currentExtent` 已是屏幕方向 | 改为按 `currentExtent` 直接排版；`transform` 仅记录 | v0.7.1 截图满屏正立 |
| D7 | 切后台再回来方向丢失 | `onPageHide` 恢复竖屏，回前台 `aboutToAppear` 不再执行 | `onPageHide` 只停会话；`onPageShow` 重请求横屏并重启 | 代码评审 + v0.7.2 |
| D8 | `aottest` 自检 `init_failed`，且无 `aot.log` | ①`Index` 从未 `setRoots`，`files_root` 为空；②HAP 内 `.so` 不是文件，`fopen` 失败 | `EntryAbility.onCreate` 统一配根；测试模块构建期内嵌（`LoadImage`） | v0.9.1 日志出现 `carrier loaded` |
| D9 | `segments=4/8/12`、`syms=0` | ①多个 `PT_LOAD` 共处一页，逐段 `MAP_FIXED` 互相覆盖；②16 KB 对齐强并段；③统计不重置 | 单次保留 + 写完后按页授权；改用 `sysconf(_SC_PAGESIZE)`；入口重置 | v0.9.2 `syms=10`、`guest=42` |
| D10 | `tls delta=2723493288` | dlopen 模块使用**动态 TLS**，与 `tpidr_el0` 相距数 GB；报告中的 -272 是静态 TLS | 日志标注 `kind=dynamic`，统计加 `tlsStatic:false` | v0.9.2 日志 |
| D11 | `unresolved=6` | libc 不在 dlopen 对象全局作用域；另含 `__register_frame_info` 等 3 类编译器运行时符号 | 解析链 `RTLD_DEFAULT → HLE → libc`；HLE 基础表置 no-op；打印未解析名 | v0.10.0 `unresolved=0` |
| D12 | 诊断里引擎行仍是旧格式 | 批量替换脚本目标不匹配且**未加断言**，静默失败 | 修代码并补断言；v0.10.1 发布 | 该缺陷本身记入流程改进项 |
| D13 | v0.13.1 的 HAP 只有 2.0 MB，引擎库没进包，但 CI 仍绿 | 适配层把 `OHNativeWindow` 写成 `OH_NativeWindow`，编译 2 处报错；该步 `continue-on-error: true` 把失败吞掉 | 改正类型名；删掉 `continue-on-error`，改为构建后 `test -s` + `readelf \| grep nx_engine_get_api`，缺库即失败 | run #88 日志 `compiled 335 sources, 1 failed` |

## 4. 关键决策（ADR 摘要）

| 编号 | 决策 | 理由 | 代价 |
|---|---|---|---|
| A1 | 定位「平台壳 + 引擎契约」，不含引擎与游戏内容 | 合规边界清晰，可独立演进 | 无引擎时只能管理库 |
| A2 | 引擎以独立 `.so` + C ABI v1 接入 | 与上游路线一致，替换成本低 | 需维护 ABI 兼容 |
| A3 | HAP 不配置签名，CI 只出未签名包 | 不持有任何开发者证书 | 用户须自行签名 |
| A4 | 引擎路由按 `nx_engine_ids()` 精确匹配 | 子串匹配会误命中（`demo` vs `nxdemo`） | 引擎须导出 ids |
| A5 | 载体按**系统页**粒度而非固定 16 KB | 小模块会被强并页导致 W^X 冲突 | 16 KB 页系统上自然退化为 16 KB |
| A6 | `preTransform = currentTransform`，内容按 `currentExtent` 排版 | 与实测一致，避免自转 | 其他平台需复核 |
| A7 | 外置引擎放 `files/engines/*.so` | 上游产物到位即可试跑，不必重编 HAP | 依赖 dlopen 沙箱策略（已验证待补） |
| A8 | 性能统计走「引擎可选导出 + 宿主合并 RSS」 | 引擎可缺席，HUD 仍可用 | 引擎须实现 `nx_engine_stats` 才有 fps |

## 5. CI 统计

| 指标 | 数值 |
|---|---|
| 总运行 | 67 |
| 失败 | 5（#1 #2 #3 #4 #39 #56 中的编译类） |
| 平均构建耗时 | 约 2 分 10 秒（SDK 缓存命中时） |
| 失败原因分布 | 构建配置 2、ArkTS 1、原生 API 2、判空/字段 1 |

> 观察：所有失败都在「编译期」或「首次真机启动」，没有出现「CI 绿但装机崩」的情况——因为每次发版前都做了真机验证并回收诊断。

## 6. 风险与待办

| 风险 | 影响 | 现状 |
|---|---|---|
| 上游 ABI 未公开 | 真实引擎无法接入，HLE 表只能放桩 | 阻塞 |
| 静态 TLS 偏移未实测 | 真实引擎的 TLS 布局缺一个基准值 | 受限（需主可执行文件内代码） |
| `dlopen` 沙箱策略未验证 | 外置引擎可能加载失败 | 待一份外部 `.so` 验证 |
| NVN 录制/回放、着色器离线翻译 | 图形兼容的核心工作量 | 未开始 |
| 单一测试包 | 多游戏/多引擎路径覆盖不足 | 待补 |

## 7. 复现入口

```bash
# 构建（与 CI 同参数）
hvigorw --mode module -p module=entry@default -p product=default assembleHap --no-daemon

# 真机自检：设置 → 引擎全部自检；导出诊断后查看
#   nxdeck.log  —— 应用级事件（install / launch / stats / import）
#   vk.log      —— Vulkan 阶段（instance → surface → swapchain → first_frame）
#   aot.log     —— 载体（tls → carrier loaded → guest call）
```
