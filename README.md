# NXDeck

**鸿蒙 7.0.0+ 的 Switch 原生移植游戏库**：用平台统一管理游戏库，库内安装、启动由兼容层引擎运行的游戏。

> NXDeck 是「平台壳 + 引擎契约」：它负责游戏库、安装包管理、启动调度与画面窗口；
> 真正把 Switch 游戏跑起来的，是一个独立的兼容层引擎（`libS2AEngine.so` / `libnxengine.so`），
> 通过 `nx_engine_api.h` 定义的 C ABI 接入。**本仓库不含引擎、不含任何游戏内容、密钥或签名材料。**

设计依据：`S2Arm-鸿蒙技术报告` 与 `NX2Harmony-技术报告`（见 `docs/` 与 `NXDeck-技术方案书.md`）。

## 功能

- **游戏库**：网格展示已安装游戏（图标、版本、占用），空库引导导入；
- **安装**：通过系统文件选择器选择 `.nxpack` 安装包，解包校验后落入应用沙箱（见 `docs/PACK.md`）；
- **运行**：XComponent 提供 OHNativeWindow，通过 N-API 把会话交给引擎（见 `docs/ENGINE.md`）；
- **卸载**：删除游戏目录并更新索引；
- **设置**：引擎状态、库占用、版本信息。

## 工程结构

```
NXDeck/
  AppScope/                     应用级配置与图标
  entry/
    src/main/ets/
      entryability/EntryAbility.ets
      model/                    Game / Engine 数据模型
      service/
        LibraryStore.ets        游戏库索引（files/library.json）
        PackInstaller.ets       .nxpack 安装与卸载
        NativeBridge.ets        N-API 桥
      pages/
        Index.ets               库 / 导入 / 设置 三页
        Player.ets              运行页（XComponent）
    src/main/cpp/
      nx_engine_api.h           引擎契约（ABI v1）
      nx_host.{h,cpp}           引擎装载与转发
      napi_init.cpp             N-API 注册
      types/libnxhost/          ArkTS 侧类型声明
  hvigor/                       构建配置
```

## 工程文档

- `docs/PROJECT-LOG.md` —— 工程日志：版本时间线、12 条缺陷的根因与修复、8 项关键决策、CI 统计。
- `docs/ACCEPTANCE.md` —— 阶段性验收：**以《NXdeck 技术方案书》v1.0 为唯一基准**，按 §2–§13 与 D1–D8 逐条判定，超出/偏离项以 CR-1…CR-7 变更单登记，未达成项列 N1–N7。
- `docs/ENGINE-BUILD-PLAN.md` —— 自研兼容引擎构建技术方案 v1.0（不等上游；架构、HLE/TLS/NVN/着色器、E0–E6 闸门与工作量估算）。
- `docs/ECOSYSTEM-SURVEY.md` —— 生态检索：nxnative / nxohos / dontstarve-harmony 等已有实现与许可、可复用面、三条路线取舍（2026-12-16）。

## 验证矩阵（真机，HarmonyOS 7.0.0 / API 26，Maleoon 920）

| 能力 | 版本 | 证据 |
|---|---|---|
| 库 / 导入 / 卸载 全链路 | v0.1.0–v0.2.0 | 真机操作 + `nxdeck.log` 中 `import ok` / `uninstall` |
| 演示引擎生命周期 | v0.2.0 | `launch … engine=nxdemo code=0` |
| 引擎路由（按 `.nxpack` 的 engine 字段） | v0.4.0 | `engine=vkdemo` 命中，未命中返回 -5 |
| Vulkan 上屏（XComponent → swapchain） | v0.5.1 | `stage=swapchain result=OK` + `render first_frame ok`，228 帧 |
| 朝向 / 满屏（竖屏 + 横屏） | v0.6.0 / v0.7.1 | 测试卡红上绿左黄右蓝下、满屏贴边（截图确认） |
| 性能 HUD（fps / p50 / p99 / RSS） | v0.7.0 | `stats 26.9 fps · p50 37.4 ms · p99 41.8 ms · 113 MB` |
| 横屏 + 旋转重建 + 前后台 | v0.7.2 | `extent=2832x1182 transform=2` + `acquire=OUT_OF_DATE` 重建 |
| 引擎自检（init/shutdown，不建会话） | v0.8.0 | 详情页「引擎自检」显示 `自检通过 · vkdemo 0.9.0 · N ms` |
| AOT 载体（分段 / W^X / RELA / HLE） | v0.9.0–v0.10.0 | 真机：`segments=4 syms=10 relocs(rel=4 glob=4 jmp=4) unresolved=0 rwx=0`，`guest_answer()=42`、`guest_sum(10)=55` |
| 外置引擎投放（`files/engines`） | v0.10.0 | 代码完成；待上游 `.so` 导入后验证（清单应出现 `[external]` 条目） |
| 存档快照（平台侧，`saves/`） | v0.11.0–v0.11.2 | 真机：创建 / 恢复 / 清理 / 空态四条路径通过；`vk.log` 有 `save demo written` |
| 真实兼容层引擎 | — | 未接入（等上游产物） |
| 快照 / 存档 | — | 未做（需引擎状态接口） |

> 证据等级约定：**真机验证**（有日志/截图）> **仅编译通过** > **未验证**。上表全部为真机验证项，除最后两行。

## 构建与运行

1. DevEco Studio 打开本目录（API 26 / HarmonyOS 7.0.0 SDK）；
2. `hvigorw assembleHap` 或直接运行（真机：开启开发者模式与 USB 调试）；
3. 用你自己的证书/Profile 签名后安装：
   ```
   hvigorw assembleHap
   hdc install -r entry/build/default/outputs/default/entry-default-signed.hap
   ```

## 接入引擎（否则只能进 UI，不能运行游戏）

- 引擎以独立 `.so` 提供并在启动时导出 `nx_engine_get_api()`；
- 无引擎时，运行页返回 `NX_ERR_NO_ENGINE`，设置页显示「未接入」；
- 两条已知接入路线见 `docs/ENGINE.md`。

## 边界与合规

- 不含游戏内容、密钥、固件、签名证书与任何游戏派生数据；
- `.nxpack` 由用户在电脑上用自己的游戏文件与密钥生成，只留在用户本机；
- 仅用于运行用户自己拥有的游戏备份；是否合法由用户自行判断。

## License

Apache-2.0


## CI：自动构建未签名 HAP

仓库内置 `.github/workflows/build-hap.yml`，在 GitHub Actions 上用**华为 Command Line Tools**构建**未签名** HAP：

- 通过 `ErBWs/setup-ohos@v2` 下载并配置 HarmonyOS command-line-tools（镜像自华为官方包，含 `hvigorw` / `ohpm` / SDK）；
- `ohpm install --all` 安装依赖；
- `hvigorw ... assembleHap` 构建（工程未配置 signingConfigs，产物为 `entry-default-unsigned.hap`）；
- 以 artifact 上传未签名 HAP。

默认 SDK 版本 `26.0.1.450`（API 26）。如需换版本，在 `workflow_dispatch` 里填 `sdk_version`，或改 workflow 默认值（可用标签见 `ErBWs/ohos-sdk` releases）。

> 未签名 HAP 只能用于测试/分析；安装到真机需要你用开发者证书自行签名（见 `docs/ENGINE.md` 与华为调试签名文档）。

## Milestones

- **M0 平台壳**（已完成）：游戏库 / 导入 / 设置 / 运行页 / 原生桥；CI 用华为 Command Line Tools 构建未签名 HAP 并自动发 Release。
- **M1 引擎适配**（已完成）：契约 `nx_engine_api.h`（ABI v1）+ 宿主 `dlopen` + 内置参考演示引擎 `libnxengine.so`（`nxdemo`，走通 init/start/stop，不渲染）；真实引擎（S2Arm / NX2Harmony）按 `docs/ENGINE.md` 接入，适配器模板见 `engine-adapter/`。
- **M2 真机闭环**（已完成，2026-12-15 真机验证）：安装 → 运行 → 卸载 在 HarmonyOS 7 真机跑通。
- **M4 AOT 载体 / M5 外置引擎**（v0.10.0）：
  - 引擎路由：`.nxpack` 的 `engine` 字段 → 引擎 `nx_engine_ids()` 匹配，不匹配返回 `NX_ERR_ENGINE_MATCH (-5)`；
  - 参考图形引擎 `vkdemo`（`libnxvkengine.so`）：XComponent → OHNativeWindow → Vulkan swapchain → 清屏上屏，**真机渲染 228 帧**；v0.6.0 朝向测试卡真机**正立**（红上/绿左/黄右/蓝下 + 16:9 居中，截图确认）；
  - 诊断导出：引擎信息、库索引、`nxdeck.log`、`vk.log`（引擎阶段日志）；
  - 朝向/尺寸适配：`nx_orient.h` 提供 display→surface 映射（`docs/ORIENTATION.md`），`vkdemo` 用红/绿/黄/蓝四向测试卡自检；
  - 引擎清单：设置页与诊断列出**所有**可装载引擎（id / 版本 / 文件名），不只第一个；
  - 性能 HUD：运行页显示 fps / p50 / p99 / RSS（宿主 + 引擎统计合并），退出时写入日志；
  - 引擎自检：详情页一键 init/shutdown（不建会话），设置页可对全部引擎批量自检；
  - **外置引擎投放**：设置页导入 `.so` 到 `files/engines/`，宿主按「内置 → 外置」顺序装载，清单标 `builtin`/`external`；
  - AOT 载体 `aottest`：16 KB 分段映射 + W^X 校验 + RELA 重定位 + musl TLS 探测，用自研测试模块验证「装载→重定位→调用」全链路（见 `docs/AOT.md`）；
  - 横屏：运行页切横屏，按 `currentExtent` 直接排版（不自转，`transform` 仅记录）；尺寸变化 600 ms 防抖后重建会话；前后台切换保持横屏；控件 3.5 秒自动隐藏、点按唤出；
  - 存档快照（平台侧）：`games/<titleId>/saves/` 目录级快照，最多保留 5 份，支持恢复与清理（见 `docs/SAVES.md`）；
    引擎状态序列化待上游 ABI；
  - 待做：崩溃堆栈采样。

### M2 真机验证清单

1. 用你的调试证书签名 Release 里的 `entry-default-unsigned.hap`（或本地构建后签名）；
2. `hdc install -r <signed>.hap`；
3. 打开 NXDeck，导入一个 `.nxpack`（可按 `docs/PACK.md` 自制一个测试包）；
4. 点「运行」：设置页显示引擎 `nxdemo`，运行页进入 running，hilog 出现 `nxdemo: start title=...`；
5. 返回键停止、卸载游戏，确认目录与索引清除。
- `docs/PC-GUIDE.md` —— PC 侧打包指引：自有镜像 → 重写 → profile → `.nxpack`，含失败对照表与现成工具检索。
- `docs/PC-GUIDE-LINUX.md` —— Linux 打包指引（含 ModelScope Notebook 注意事项）。
- `tools/nxdeck_pack.ipynb` —— 可直接在 ModelScope/Jupyter 执行的打包 notebook。
