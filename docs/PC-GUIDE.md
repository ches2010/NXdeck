# PC 侧打包指引：从自有镜像到可导入的 `.nxpack`

> 目标：在你的电脑上把**你自己合法拥有的 Switch 游戏**处理成 NXdeck 能运行的包。
> 镜像、密钥、派生模块**只留在你的机器上**；本仓库只有工具与文档。
> 适用：Windows 10/11、macOS 12+、Linux（x86_64/arm64），Python 3.10+。

## 0. 先检索：已经有哪些现成工具

动手前先确认哪些轮子不用重复造（检索日 2026-12-16）：

| 工具 | 位置 | 做什么 | 能不能直接用 |
|---|---|---|---|
| `pack_game.py` | `hashiqi12138/nxnative/dm/tools/` | 把 porter 数据目录打成 **`.nxpk`**：80 字节头（`NXP\K`+版本+titleId+stamp+tar 长度）+ GNU tar 流 | 格式不同（我们是 zip 容器），**不直接用**，但它的校验思路与 stamp 设计值得照抄 |
| `gen_pack_manifest.py` | 同上 | 生成 `dm.files.tsv` 与 `# DM_DATA <sha1>` 头，供 `pack_game.py` 算 stamp | 不需要（我们的包用 manifest.json） |
| `mkhap.py` / `devpush.py` / `build_ohos.py` | `dm/ohos/` | 生成 HAP、推设备、交叉编译 | 你不需要：NXdeck 的 HAP 由 CI 出 |
| `patch_nso.py` / `game.py` | `dm/tools/`、`dm/games/` | **指令级重写**与 **profile 生成** | **要用**，这是本指引的核心步骤 |
| 社区前端（NX2Apple、Cartouche、nxCompile…） | nxnative README「Community front ends」 | macOS 上把游戏目录做成 App/IPA 的 GUI | 只服务 Apple 平台，与鸿蒙无关 |
| `SPIN0ZAi/nup-extractor` | GitHub | Switch 1/2 `.nup` 解包/重打包（Windows/Linux GUI） | 仅当你手上是 `.nup` 时用于解包 |
| `fedebuonco/nxrt` | GitHub | 另一套「静态重编译运行时」 | 不是打包器，不适用 |

结论：**打包这一步上游已经有 CLI（`.nxpk`），但没有面向 `.nxpack` 的 GUI**。所以本仓库提供
`tools/nxpack_studio.py`（GUI + CLI），复用 `check_nxpack.py` 的判定规则，产出 NXdeck 能导入的 zip 容器。

## 1. 准备

```bash
git clone https://github.com/hashiqi12138/nxnative.git
cd nxnative
git checkout c102917cbd0fa1f8a3bc815914b293dedd550e0b   # 与 HAP 内引擎同源
python3 -m pip install capstone nsz zstd
```

Windows 提示：命令用 `py -3`；控制台若乱码先 `set PYTHONUTF8=1`。

## 2. 解包（用你自己的密钥）

按上游 `docs/UNPACKING.md` 操作，产出目录约定为：

```
<dump>/
  main  sdk  subsdk0        # 程序模块
  RomFS/                    # 资源
```

上游文档里对密钥位置、`prod.keys` 用法有完整说明；**不要把 key 文件放进任何仓库或分享**。

## 3. 指令级重写

```bash
python3 dm/tools/patch_nso.py ...      # 目标平台取 ohos；具体参数以上游 docs 为准
```

产物应落在 `<game>/mods/*.patched.bin`，必须是 **ELF64 / little-endian / AArch64 / ET_DYN**。
（`file` 命令看到 `ELF 64-bit LSB shared object, ARM aarch64` 就对了。）

## 4. 生成运行时 profile

```bash
python3 dm/games/game.py profile <titleId> <game>/profile.tsv
```

`<titleId>` 是 16 位十六进制程序 ID（例如 `01007EF00011E000`）。**必须与目录名一致**，
否则上游会打一行 `[RED] game profile: title id … but the folder is …`（它继续跑，但存档目录会错位）。

## 5. 打包（GUI 或 CLI）

**GUI**：

```bash
python3 tools/nxpack_studio.py
```

窗口里依次选：游戏目录（第 3、4 步的产出目录）、Title ID、显示名称、输出 `.nxpack`，点「开始打包」。
日志区会显示拒绝原因或完成信息。

**CLI**（同机无图形界面时）：

```bash
python3 tools/nxpack_studio.py --cli --game-dir <game> \
    --title-id 01007EF00011E000 --name "你的游戏名" --out game.nxpack
```

只想先体检、不出包：

```bash
python3 tools/nxpack_studio.py --cli --game-dir <game> --check-only
```

## 6. 出包后自检

```bash
python3 tools/check_nxpack.py game.nxpack
```

期望 `result: READY`。它与设备端守卫**同一套规则**（`engine-adapter/nxdeck_dm_adapter.c`），
所以这里过了，手机上就不会被拦。

## 7. 装机

1. 手机装 NXdeck（Release 里的未签名 HAP，用你自己的证书签）；
2. 把 `game.nxpack` 传到手机；
3. 应用内「导入」→ 选文件 → 运行。

## 8. 失败对照表（都是我们实际踩过的）

| 现象 | 原因 | 处置 |
|---|---|---|
| `拒绝：缺少 profile.tsv` | 没跑第 4 步，或产到了别处 | 重跑 `game.py profile` |
| `拒绝：模块 … 不合格：e_phnum is zero` / `not an ELF file` | 模块不是重写器产物（或被截断） | 重新跑第 3 步；确认 `file` 输出 |
| `拒绝：RomFS/ 是空的` | 解包时没带资源 | 重解，确认 `RomFS/` 下有文件 |
| `titleId 必须是 16 位十六进制` | 用了包名而不是程序 ID | 从游戏信息里取 `0100…` 这类 ID |
| 手机上 `[RED] no profile.tsv` | 包内少了 profile，或包不是 zip 结构 | 用 `check_nxpack.py` 复检 |
| 手机上 `[RED] not an ELF64 aarch64 module` | 模块格式不对 | 同上，重打 |
| 导入成功但运行即退出 | 模块合法但与引擎版本不匹配 | 用与 HAP 同 SHA 的上游（见第 1 步） |

## 9. 与上游 `.nxpk` 的关系

上游用「80 字节头 + tar」的 `.nxpk`，我们用的是「zip + manifest.json」的 `.nxpack`：
NXdeck 的导入逻辑（`PackInstaller.ets`）已经在用系统 `zlib.decompressFile` 解 zip，
换容器等于重写导入器与沙箱布局，收益不大。若将来要对齐，`pack_game.py` 的头布局就是现成规范。

## 10. 合规

- 只处理你自己拥有的游戏；不下载、不分享镜像与密钥。
- 包内是**你本机的派生数据**，不入库、不发 Release。
- 本仓库与发布物不含任何游戏内容、密钥、固件或签名证书。
