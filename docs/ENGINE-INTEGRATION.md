# 引擎接入：复用 `dm` 宿主（路线 A）

> 依据：[生态检索](ECOSYSTEM-SURVEY.md)、[自研构建方案](ENGINE-BUILD-PLAN.md)。
> 结论：不再自写 HLE/NVN，改为把 `dm` 宿主编成 `libnxdeckengine.so`，在它外面套我们的引擎契约。

## 1. 上游与固定点

| 项 | 值 |
|---|---|
| 仓库 | `https://github.com/hashiqi12138/nxnative`（`seedds/nxnative` 的鸿蒙分支，MIT） |
| 固定提交 | `c102917cbd0fa1f8a3bc815914b293dedd550e0b`（2026-11-29） |
| 体量 | 约 1.5 GB（**不 vendor 进本仓库**，CI 按 SHA 浅拉取） |
| 许可 | MIT；`dm/third_party/` 另含 Ryujinx(MIT)、vulkan-headers(Apache-2.0)、flip、libdeflate、bcdec、imgui、libvpx、opus、dav1d 等，接进来时补 `NOTICE` |

## 2. 上游的对外形状

### 2.1 构建

`dm/ohos/build_ohos.py`：

```
build_ohos.py --lib [--release] [--gfx vk|null] [--sdk <SDK 目录>] [--out <目录>] [--jobs N]
```

- 需要 SDK 里有 `native/llvm/bin/clang` 与 `native/sysroot`（`--sdk` 或 `OHOS_SDK`/`HOS_SDK_HOME`/`DEVECO_SDK_HOME`）；
- 需要 `glslc`（生成 Vulkan 后端自带的小着色器，可用 `GLSLC=` 指定）；
- 产物：`<out>/libdmhost.so`（HAP 用的动态库）与 `<out>/dmhost`（`--exe` 时，无窗口可执行）。

### 2.2 运行期约定（环境变量）

`dm/ohos/front_ohos.c` 在启动前设置并读取：

| 变量 | 含义 |
|---|---|
| `DM_ROOT` | 数据根（模块、romfs、存档都在其下） |
| `DM_ROMFS` | romfs 目录 |
| `DM_SAVE` | 存档目录 |
| `DM_TEMP` | 临时目录 |
| `DM_VK_SHADERS` | 离线 SPIR-V 库（`shaders.dmsv`）路径 |

宿主入口是 `host/main.c` 的 `main(argc, argv)`，`argv[1]` 是模块目录（其布局：`<dir>/<name>.patched.bin`，即重写器产物）。

### 2.3 平台接口

- `front.h`：`front_run(void (*guest)(void))`、`front_metal_layer()`（鸿蒙下不使用）、窗口尺寸等；
- `dm/ohos/napi_bridge.c`：ArkTS ↔ 原生，负责 `surfaceId` → `OHNativeWindow*` → `dm_ohos_front_set_surface()`；
- `dm/ohos/gfx_vk_present_ohos.c`：`VkSurfaceOHOS` 呈现。

## 3. 我们的接法

```
NXdeck 壳（ArkTS，不变）
  └─ nx_engine_api.h（ABI v1，不变）
       └─ libnxdeckengine.so（我们写：engine-adapter/nxdeck_dm_adapter.c）
            ├─ init(cfg)   : 记录 files_root/cache_root，落 DM_ROOT 等环境变量
            ├─ start(sess) : 拼 argv、起 guest 线程、调用 dm 的 main()
            ├─ stop()      : 通知 guest 退出并 join
            └─ shutdown()  : 释放
                 └─ libdmhost.so（上游，原样）
```

- `nx_host.cpp` 的 `kCandidates` 增加 `libnxdeckengine.so`；
- `.nxpack` 的 `manifest.engine` 写 `deck`；
- 包内 `payload/mods/*.patched.bin` 对应上游的模块目录；`payload/romfs/` 对应 `DM_ROMFS`。

## 4. 分步与验收

| 步 | 内容 | 验收 |
|---|---|---|
| A1 | CI 探针：按 SHA 拉上游，用鸿蒙工具链编出 `libdmhost.so` | workflow 绿 + 产物可下载（**当前进行**） |
| A2 | 写适配层，产出 `libnxdeckengine.so`，进 HAP | 设置页「引擎全部自检」出现 `deck ✓` |
| A3 | 用自制 `.nxpack`（无游戏内容）验证 `start/stop` 生命周期 | `deck.log` 有 init/start/stop 记录，返回码 0 |
| A4 | 用户自有镜像联调（用户本机） | 首帧/标题画面，日志与 `stats` 可查 |
| A5 | 补 `NOTICE`、升方案书 v1.1、登记 CR | 文档与许可齐备 |

## 5. 已知风险

1. **上游构建依赖多**（libvpx/opus/dav1d/glslc/SDK 布局），CI 首次大概率报错，需要按日志逐项补包；
2. **`libdmhost.so` 体积大**（含解码器），HAP 与 Release 资产都会显著变大；
3. **上游同步**：fork 用 16 个补丁跟随上游，我们固定在 SHA 上，升级需要重新验证；
4. **逐游戏 profile**：`.nxpk` 里有 `profile.tsv`，我们暂用「运行时 profile」构建（不带 `--game`），需要把这份表塞进 `.nxpack`；
5. **合规**：引擎 MIT，与仓库 Apache-2.0 并存；不引入任何游戏内容、密钥或固件。

## 6. 进展（2026-12-16）

| 步 | 状态 | 证据 |
|---|---|---|
| A1 | ✅ CI 编出上游库 | run #1：334 源文件 0 失败，`libdmhost.so` 3,481,728 B，aarch64 `ET_DYN` |
| A2 | ✅ 适配层编进同一 `.so` | run #2：335 源文件 0 失败，导出 `nx_engine_get_api` / `nx_engine_ids` / `nx_engine_stats`（GLOBAL DEFAULT），3,483,336 B |
| A3 | ✅ 随 HAP 出厂 | 构建 #84：HAP 5,497,442 B，内含 `libs/arm64-v8a/libnxdeckengine.so` 3,483,152 B |
| A4 | ⏳ 待真机 | 需安装 v0.13.0 后看设置页「引擎全部自检」是否出现 `deck ✓` |

构建方式：`build-hap.yml` 在 hvigor 之前按固定 SHA 拉上游、拷入适配层与契约头、调 `dm/ohos/build_ohos.py --lib`，再把产物放进 `entry/libs/arm64-v8a/`；该步骤 `continue-on-error`，上游不可达时 HAP 仍可出，只是没有 `deck` 引擎。

## 7. 包布局 v2（上游要求）

上游运行时宿主从沙箱里按固定路径读取，包解开后必须是：

```
<game_root>/profile.tsv            必需；`dm/games/game.py profile <titleId> <out>` 生成
<game_root>/mods/*.patched.bin     必需；`dm/tools/patch_nso.py` 重写后的模块（ELF64 aarch64）
<game_root>/RomFS/…                romfs 内容（可选，缺则游戏读不到资源）
<game_root>/shaders.dmsv           可选；离线 SPIR-V 库
```

对应 `.nxpack` 的 `payload/`：`payload/profile.tsv`、`payload/mods/…`、`payload/RomFS/…`。
适配层在 `start()` 前检查 profile 与模块：模块必须通过 ELF64/aarch64 头校验，否则返回 `-4` 并写 `deck.log`，
避免把无效模块交给上游 `load_modules`（那里失败会 `die()` 掉整个进程）。

> 注：`.nxpack` 把内容放在 `payload/` 下，而上游按包根读取；适配层检测到 `<root>/payload` 会把 dm 的根指向它，所以包里保持 `payload/profile.tsv`、`payload/mods/…` 即可。
