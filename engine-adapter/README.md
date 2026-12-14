# 引擎适配层（engine adapter）

NXDeck 通过 `nx_engine_api.h`（ABI v1）装载兼容层引擎。宿主按顺序 dlopen 候选：
`libS2AEngine.so` → `libnxengine.so` → `libnxvkengine.so`；指定 `manifest.engine` 时按引擎导出的
`nx_engine_ids()` 匹配。

## 如何把上游引擎接进来

1. 上游产物（S2Arm `ohos/` 最终引擎，或 NX2Harmony 后端重打包）必须导出：
   - `const NxEngineApi* nx_engine_get_api(void);`
   - 可选 `const char* nx_engine_ids(void);`（供路由）
2. 若上游入口与契约不同，写一个薄适配器（见 `s2arm_adapter.c` / `nx2harmony_adapter.c` 模板），
   把上游 init/start/stop 映射到 `NxEngineApi`。
3. 用 OHOS clang 编译为 `.so`（见 `build_engine.sh`），放入 `entry/libs/arm64-v8a/` 或随包分发。
4. 在 `.nxpack` 的 `manifest.engine` 填引擎 id 即可被路由选中。

## 现状

- S2Arm `ohos/` 仍为 Draft、宿主 ABI 未公开：适配器模板中的 TODO 钩子待上游入口公开后填充。
- NX2Harmony 为每游戏 HAP 流水线：需将其引擎库重打包为本契约的 `.so`。
- 在真实引擎到位前，`libnxengine.so`（nxdemo）与 `libnxvkengine.so`（vkdemo，真渲染）用于验证链路。
