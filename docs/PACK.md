# .nxpack 安装包格式

`.nxpack` 是一个标准 zip，由电脑端移植工具导出，应用通过系统文件选择器导入。

## 结构

```
manifest.json          必需
icon.png               可选（应用图标，PNG）
payload/               必需（游戏派生文件：程序与数据）
```

## manifest.json（schema 1）

```json
{
  "schema": 1,
  "titleId": "0100F2C0115B6000",
  "name": "示例游戏",
  "version": "1.0.0",
  "engine": "s2arm-ohos-1",
  "entry": "payload/program.so",
  "data": "payload/data",
  "sizeBytes": 12345678
}
```

| 字段 | 必需 | 说明 |
|---|---|---|
| schema | 是 | 当前必须为 1 |
| titleId | 是 | 16 位十六进制程序号，作为沙箱目录名 |
| name | 是 | 库内显示名 |
| version | 是 | 游戏版本字符串 |
| engine | 是 | 引擎标识，供引擎适配层路由 |
| entry | 是 | payload 内入口文件（相对路径） |
| data | 否 | payload 内数据目录 |
| sizeBytes | 否 | 参考大小 |

## 安装流程

1. 文件选择器选择 `.nxpack`；
2. 复制到 `cache/import.nxpack`；
3. `zlib.decompressFile` 解包到 `cache/unpack/`；
4. 校验 manifest（schema / titleId / entry 存在）；
5. 移入 `files/games/<titleId>/`（覆盖旧版本）；
6. 写入 `files/library.json` 索引；
7. 清理 cache。

## 安全边界

- 不校验、不接受任何密钥材料；
- 安装包只来自用户自己的文件；
- 安装产物只落在应用沙箱；
- 卸载即删除对应目录与索引记录。

## 快速生成测试包

仓库提供 `tools/make_nxpack.py`，一键生成符合 schema 1 的测试包，或把任意按布局放好的目录打包：

```
python tools/make_nxpack.py --demo --out nxdeck-test.nxpack
python tools/make_nxpack.py --dir <pack_root> --out my.nxpack
```

`--demo` 支持自定义主键与引擎 id，可一次造出多个不冲突的测试条目：

```
python tools/make_nxpack.py --demo --out nxdeck-vk.nxpack \
  --title-id 0100DEAD00000002 --name "NXDeck VK Test" --engine vkdemo
python tools/make_nxpack.py --demo --out nxdeck-aot.nxpack \
  --title-id 0100DEAD00000003 --name "NXDeck AOT Test" --engine aottest
```

生成器会在包根写入带引擎配色的 `icon.png`（Pillow 可用时；不可用则省略，图标是可选字段）。
注意：

- `titleId` 必须 16 位十六进制且**互不相同**，否则同 titleId 的导入会覆盖旧安装；
- `engine` 必须能被某个引擎的 `nx_engine_ids()` 匹配，否则启动返回 `-5`；
- 测试包只是数据，**不入库、不随 HAP 分发**（见方案书 §10）。
