# NXdeck 阶段性验收报告

> 验收依据：`S2Arm-鸿蒙技术报告`、`NX2Harmony-技术报告`（同 ISA 二进制改写 + HLE 宿主 + NVN 录制/回放 +
> 着色器离线预翻译 + ArkTS 外壳；无 JIT；16 KB 分段载体；musl TLS）
> 验收对象：NXdeck v0.10.1（commit `9f121e5f`，HAP sha256 `c1601143…5fd738`）
> 验收时间：2026-12-15

## 0. 结论摘要

**平台层与载体层验收通过；兼容引擎层未开工。**

| 层 | 判定 | 说明 |
|---|---|---|
| A 平台壳（库/安装/启动/卸载/路由/外置引擎） | **通过**（A4 部分） | 真机闭环，日志可自证 |
| B AOT 载体（同 ISA / 分段 / W^X / RELA / HLE） | **通过**（B6、B8、B9 部分或未开始） | `unresolved=0`、`guest=42/55` |
| C 兼容引擎能力（NVN / 着色器 / 系统调用 / 运行游戏） | **未开始** | 依赖上游 ABI，不得宣称可玩 |
| D 性能与诊断 | **通过** | HUD + 三份日志 + 引擎自检 |
| E 合规 | **通过** | 无游戏内容、无密钥、无证书、不生成代码 |

> 一句话：**壳和底座已经可交付，引擎还是空的**——这是预期状态，不是缺陷。

## 1. 验收方法与判定规则

- 证据分级：**真机验证**（日志/截图）＞ **仅编译通过** ＞ **未验证**；
- 判定：**通过** = 有真机证据且可复现；**部分** = 实现完成但证据不全或存在明确限制；**未开始** = 无实现；
- 每条结论必须能追到：版本号、日志字段或产物 sha256。

## 2. 验收矩阵

### A 平台壳

| 编号 | 验收项 | 判定 | 证据 |
|---|---|---|---|
| A1 | 游戏库 / 导入 `.nxpack` / 启动 / 卸载 全链路 | 通过 | 真机操作；`nxdeck.log` 有 `import ok` / `launch … code=0` / `uninstall` |
| A2 | 引擎契约（ABI v1）与宿主装载 | 通过 | `nxdemo` / `vkdemo` / `aottest` 三个引擎同 ABI 并存 |
| A3 | 按 `.nxpack` 的 `engine` 字段路由 | 通过 | `launch … engine=vkdemo code=0`；未命中返回 `-5` |
| A4 | 外置引擎投放（`files/engines`） | 部分 | 代码完成，清单标 `builtin/external`；尚无外部 `.so` 实测 |
| A5 | 横屏 / 旋转重建 / 前后台 | 部分 | 横屏满屏正立已截图；前后台切换待复验 |
| A6 | 引擎自检（init/shutdown，不建会话） | 通过 | `✓ nxdemo 0 ms / ✓ vkdemo 15 ms / ✓ aottest 0 ms` |

### B AOT 载体（对照报告的四条硬约束）

| 编号 | 验收项 | 判定 | 证据 |
|---|---|---|---|
| B1 | 同 ISA（aarch64）ELF64 装载，不做翻译 | 通过 | `carrier loaded origin=embedded segments=4` |
| B2 | 分段载体（16 KB 语义） | 通过 | 按系统页（本机 4 KB）实现，16 KB 页系统自然退化；`span=16384` |
| B3 | 无 RWX 页 | 通过 | `rwx=0`，出现 W|X 同页即判失败 |
| B4 | RELA 重定位 | 通过 | `relocs(rel=4 glob=4 jmp=4 abs=0 skipped=0)` |
| B5 | 符号解析 + HLE 介入 | 通过 | `syms=10`、`unresolved=0`；HLE 基础表覆盖 3 类编译器运行时符号 |
| B6 | musl TLS 布局 | 部分 | 已测 `tpidr_el0` 并标注 `kind=dynamic`；**静态偏移 -272 未在本机证实**（需主可执行文件内代码） |
| B7 | 不在运行期生成代码 | 通过 | 载体只做映射/重定位，无 JIT 路径；代码审查 + 无 `mmap(PROT_EXEC)` 后写入 |
| B8 | 构造器（`.init_array`）执行 | 未开始 | 载体当前不跑构造器 |
| B9 | `DT_NEEDED` 递归加载 | 未开始 | 仅记录依赖名，不递归装载 |

### C 兼容引擎能力（本轮**不在**交付范围）

| 编号 | 验收项 | 判定 | 说明 |
|---|---|---|---|
| C1 | Vulkan 上屏（XComponent → swapchain → present） | 通过 | `first_frame ok`，连续 228 帧 |
| C2 | 朝向 / 满屏 / letterbox | 通过 | 测试卡正立、满屏贴边（截图） |
| C3 | 着色器离线预翻译 | 未开始 | 依赖上游产物格式 |
| C4 | NVN 录制 / 回放 | 未开始 | 同上 |
| C5 | HLE 图形/系统调用（`nvn*`、`nn::os`） | 未开始 | 表结构就绪，实体为桩 |
| C6 | 运行真实游戏 | 未开始 | **明确不具备该能力，对外不得宣称可玩** |

### D 性能与诊断

| 编号 | 验收项 | 判定 | 证据 |
|---|---|---|---|
| D1 | fps / p50 / p99 / RSS | 通过 | `26.9 fps · p50 37.4 ms · p99 41.8 ms · 113 MB`（demo 自节流 33 ms） |
| D2 | 诊断导出（应用/图形/载体三份日志） | 通过 | `nxdeck.log` + `vk.log` + `aot.log` 同包导出 |
| D3 | 失败可定位 | 通过 | 每个阶段都有字段：`stage=…`、`origin=`、`syms=`、`unresolved=`、`kind=` |

### E 合规

| 编号 | 验收项 | 判定 | 证据 |
|---|---|---|---|
| E1 | 不含游戏内容 / 密钥 / 固件 / 签名证书 | 通过 | 仓库与 HAP 内无相应文件；发布物仅未签名 HAP |
| E2 | 仅用于用户自有游戏备份的声明 | 通过 | README 与设置页均有声明 |
| E3 | 不绕过签名、不生成可执行代码 | 通过 | 无签名逻辑；载体不做代码生成 |

## 3. 关键判定依据（摘录）

```
# aot.log（v0.10.0）
carrier loaded origin=embedded segments=4 span=16384 syms=10 \
               relocs(rel=4 glob=4 jmp=4 abs=0 skipped=0 unresolved=0) rwx=0
carrier soname=libnxguesttest.so needed=1
guest call guest_answer()=42 guest_sum(10)=55
tls tpidr_el0=0x5a16bebe60 delta=2720598728 kind=dynamic(dlopen module; ...)

# vk.log（横屏会话）
stage=caps result=OK extent=2832x1182 transform=2
stage=swapchain result=OK extent=2832x1182
render first_frame ok extent=2832x1182 format=37
render loop exit frames=388

# nxdeck.log
launch 0100DEAD00000002 engine=vkdemo code=0
stats 26.9 fps · p50 37.4 ms · p99 41.8 ms · 113 MB
```

## 4. 放行边界

**可以对外表述：**

- 一个面向 HarmonyOS 7 的游戏库外壳，支持 `.nxpack` 安装、引擎契约、引擎路由、外置引擎投放；
- 一套可在真机验证的 AOT 载体：同 ISA 装载、分段授权（无 RWX）、RELA 重定位、HLE 符号解析；
- 一套可复现的诊断与性能度量：三份日志、引擎自检、fps/p50/p99/RSS。

**不可对外表述：**

- 「可以运行 Switch 游戏」「兼容 XX 款游戏」——引擎层未实现；
- 「TLS 偏移已确认为 -272」——本机只验证了动态 TLS 路径；
- 「支持 16 KB 页设备」——实现按系统页，16 KB 设备未实测。

## 5. 遗留项与下阶段准入条件

| 遗留项 | 阻塞点 | 准入条件 |
|---|---|---|
| C3–C6 引擎能力 | 上游 ABI（`libS2AEngine.so` / NX2Harmony 引擎库） | 拿到产物 + 接口签名清单 |
| B8 构造器 / B9 依赖递归 | 无 | 自研测试模块即可覆盖，不依赖上游 |
| B6 静态 TLS | 需主可执行文件内代码 | 真实引擎随 HAP 打包后可测 |
| A4 外置引擎实测 | 需一份外部 `.so` | 用 HAP 内 `libnxnaotengine.so` 解出导入即可验证 |
| A5 前后台复验 | 需真机一次切换 | 用户操作 30 秒 |

## 6. 签署

| 角色 | 结论 | 日期 |
|---|---|---|
| 工程实现（助手） | M0–M5 达标，引擎层未开工，按上述边界交付 | 2026-12-15 |
| 验收（项目所有者） | 待签署 | — |

> 附件：`docs/PROJECT-LOG.md`（工程日志）、`docs/AOT.md`、`docs/VERIFY-vkdemo.md`、`docs/ORIENTATION.md`、`docs/ENGINE.md`
