# 引擎接入契约

## 1. 位置

NXDeck 的职责到「把 OHNativeWindow 与游戏根目录交给引擎」为止。兼容层引擎是独立动态库：

```
libS2AEngine.so   或   libnxengine.so
```

宿主按顺序尝试 `dlopen`，要求导出：

```c
const NxEngineApi* nx_engine_get_api(void);
```

且返回的 `api->abi_version == NX_ENGINE_ABI_VERSION`（当前为 1）。

## 2. 契约（nx_engine_api.h）

```c
typedef struct NxEngineConfig {
    const char* files_root;   /* 应用 files 目录 */
    const char* cache_root;   /* 应用 cache 目录 */
    uint32_t    abi_version;
} NxEngineConfig;

typedef struct NxSessionConfig {
    const char* title_id;     /* 16 位十六进制程序号 */
    const char* game_root;    /* <files_root>/games/<title_id> */
    uint32_t    width;        /* 0 = 引擎自行决定 */
    uint32_t    height;
} NxSessionConfig;

typedef struct NxEngineApi {
    uint32_t abi_version;
    int  (*init)(const NxEngineConfig*);
    int  (*start)(const NxSessionConfig*, void* native_window);
    int  (*stop)(void);
    void (*shutdown)(void);
    const char* (*version)(void);
} NxEngineApi;
```

调用顺序：`configure(files, cache)` → `start(title, surfaceId)` → `stop()`。

## 3. 两条接入路线

### 路线 A：S2Arm 通用层（推荐终态）

- S2Arm 的 `ohos/` 平台层最终产物是 `libS2AEngine.so`；
- 写一个薄适配器实现 `nx_engine_get_api()`，把 `init/start/stop` 映射到 S2Arm 的会话装配；
- 注意：S2Arm 的宿主 ABI 并非公开接口，需要与其 `ohos/` 协作源码对齐；
- 引擎 `.so` 放入 `entry/libs/arm64-v8a/` 随 HAP 分发。

### 路线 B：NX2Harmony 后端（单游戏快速验证）

- NX2Harmony 为每个（游戏、版本）产出可玩 HAP 与数据包；
- 可以把其中「ArkTS 外壳 + libS2AEngine 等价的引擎库」按本契约重新打包成 `libnxengine.so`；
- 每个游戏一个引擎变体，配合 `.nxpack` 的 `engine` 字段选择。

## 4. 运行期约束（来自两份技术报告）

| 约束 | 含义 | 本项目的配合 |
|---|---|---|
| 无 JIT | 运行期不得生成可执行代码 | 壳不生成代码；引擎必须离线产出全部代码 |
| 16 KB 页 / W^X | 载体需分段权限 | 引擎按 S2Arm 载体规范产出 `libs2a_guest_*.so` |
| musl TLS | 线程槽需探测 | 引擎内部完成（`tpidr_el0` 探针），壳不感知 |
| 签名 | 引擎与游戏数据随 HAP/数据包签名 | 壳不附证书，不落地任何密钥 |

## 5. 错误码

| 码 | 含义 |
|---|---|
| 0 | 成功 |
| -1 | 参数缺失 |
| -2 | 未找到可用引擎（NX_ERR_NO_ENGINE） |
| -3 | 无法从 surfaceId 创建 OHNativeWindow |
| -4 | 引擎 init/start 失败（NX_ERR_ENGINE） |
| -9 | ArkTS 调用异常 |

## 参考演示引擎（libnxengine.so）

为在没有真实兼容层引擎时也能走通「宿主 → 引擎」全链路，仓库内置一个参考演示引擎
`entry/src/main/cpp/nx_demo_engine.cpp`，编译为 `libnxengine.so`：

- 实现 `nx_engine_get_api()`，返回 ABI v1 的 `NxEngineApi`（init/start/stop/shutdown/version）；
- `start()` 只记录 title_id 并返回成功，**不渲染任何画面、不含任何游戏代码**；
- 宿主按 `libS2AEngine.so` → `libnxengine.so` 的顺序装载，真实引擎就绪后优先使用真实引擎。

用途：在真机上验证 M2 的生命周期（安装 → 启动会话 → 停止 → 卸载）与 NAPI/XComponent 链路；
它不是可玩游戏引擎。替换为真实引擎的方法见上文「两条接入路线」。

## 6. 可选导出：性能统计（nx_engine_stats）

引擎**可以**额外导出：

```c
extern "C" const char* nx_engine_stats(void);   /* JSON，调用方不释放 */
```

宿主发现该符号就原样转发，并补上进程 RSS：

```json
{"engine":"vkdemo","frames":189,"fps":30.1,"p50":33.1,"p99":35.0,"extent":"1280x2598","transform":1,"rssKb":412345}
```

运行页每秒读一次（`NativeBridge.stats()`），显示 HUD，退出时写 `nxdeck.log` 的 `stats ...` 行。
没有该符号时宿主只返回 `{"rssKb":N}`，UI 显示 `-`，不影响启动。

实现建议：用 present 间隔的环形缓冲（`vkdemo` 取 600 帧）算均值与分位数；
不要拿「帧计数 / 墙钟」估算，否则 `vkQueueWaitIdle` 的等待会被平均掉，看不出抖动。

## 7. 横屏与尺寸变化

- 运行页进入时 `setPreferredOrientation(LANDSCAPE)`，离开时恢复 `PORTRAIT`；
- 旋转会让交换链 out-of-date：引擎遇到 `VK_ERROR_OUT_OF_DATE_KHR` 停循环并写 `vk.log`，
  运行页在 `onAreaChange` 里 stop → start 重建会话；
- `vkdemo` 的 `init` 复用已创建的 `VkInstance`（不会每次旋转都新建实例）。引擎作者若实现真实后端，
  建议同样把「进程级资源」与「会话级资源」分开，避免重建会话时反复初始化驱动。
