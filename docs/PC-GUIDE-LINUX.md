# Linux 打包指引（含 ModelScope Notebook）

> 面向 Linux 桌面与 **ModelScope Notebook**（已装华为 command line tools 的环境）。
> 打包本身**不需要鸿蒙 SDK**：它是纯 Python 的校验 + zip 封装；SDK 只在你要自己编 HAP 时才用。
> 合规：镜像、密钥、派生模块只留在本地/工作区，不入库、不发 Release。

## 0. 一句话流程

```
自有镜像 → 解包（你的密钥） → patch_nso.py 重写 → game.py profile → 校验 → 打包 .nxpack → 传到手机导入
```

第 1–3 步见 `docs/PC-GUIDE.md`；本文写第 4 步之后在 Linux 上怎么做，以及 notebook 版本。

## 1. Linux 环境

```bash
sudo apt-get update
sudo apt-get install -y python3 python3-pip git zip unzip file
python3 -m pip install --user capstone nsz zstd     # 上游重写器依赖
export PATH="$HOME/.local/bin:$PATH"
export PYTHONUTF8=1                                  # 中文路径/输出更稳
```

检查：

```bash
python3 -c "import sys;print(sys.version)"
df -h .            # 打包峰值约 2× 游戏体积：14 GB 的游戏准备 30 GB
```

无图形界面时用 CLI（GUI 需要 tkinter，服务器通常没装）：

```bash
python3 tools/nxpack_studio.py --cli --game-dir <game> --title-id <id> --name "名字" --out game.nxpack
```

## 2. ModelScope Notebook

已装华为 CLI 工具不影响本流程（打包不调用 `hvigorw`/`ohpm`）。步骤：

1. 新建 Notebook，选 Python 3.10+ 镜像（无需 GPU）；
2. 打开 `tools/nxdeck_pack.ipynb`（本仓库自带），按顺序执行；
3. notebook 会：clone 本仓库（工具）→ 可选 fetch 上游固定 SHA → 校验 → 打包 → 复检并打印 sha256；
4. 产出在 `work/<你的输出名>`，在左侧文件树右键下载。

注意事项：

| 事项 | 说明 |
|---|---|
| 磁盘 | 免费实例盘有限；14 GB 游戏 + 打包临时副本约需 30 GB，先 `df -h` |
| 上传 | 大目录建议先 `zip -0` 分卷上传，或在实例里 `git`/`wget` 取（仅限你自己的文件） |
| 会话回收 | 实例空闲会回收，`work/` 可能丢失；打完立刻下载 |
| 网络 | clone 失败时重试一次；必要时 `git clone --depth 1` 换 https 代理 |
| 隐私 | 不要把含密钥的目录放进 `public/` 或任何共享路径 |

## 3. 命令细节

```bash
# 只体检，不出包
python3 tools/nxpack_studio.py --cli --game-dir <game> --check-only

# 出包
python3 tools/nxpack_studio.py --cli --game-dir <game> \
    --title-id 01007EF00011E000 --name "游戏名" --out game.nxpack

# 独立复检（与设备端同一套规则）
python3 tools/check_nxpack.py game.nxpack
```

判定：`profile.tsv` 存在；至少一个 `mods/*.patched.bin` 是 **ELF64 / LE / AArch64 / ET_DYN / e_phnum>0 / ≥4 KB**；
`RomFS/` 非空（空则只告警）。任一条不满足就**不出包**，避免手机上被守卫拦或被上游 `die()` 带走。

## 4. Linux 常见坑

| 现象 | 原因 | 处置 |
|---|---|---|
| `ModuleNotFoundError: tkinter` | 服务器无 GUI | 用 `--cli` |
| `Permission denied` 写输出 | 目录属主/只读盘 | 输出到 `$HOME` 或 `/workspace` |
| `No space left on device` | 临时副本占空间 | 清理 `work/`，或把 `TMPDIR` 指到大盘 |
| zip 体积 >4 GB 后打不开 | 老解压工具不认 zip64 | 用 `unzip 6.0+`/`7z`；Python `zipfile` 默认写 zip64 |
| 路径含中文报错 | locale | `export PYTHONUTF8=1 LANG=C.UTF-8` |
| 打包中断留下半个包 | 进程被杀 | 删除输出重跑（工具先写临时目录再落盘，残留只在 `TMPDIR`） |

## 5. 交付前自检清单

- [ ] `check_nxpack.py` 输出 `result: READY`
- [ ] 包内 `payload/profile.tsv`、`payload/mods/*.patched.bin`、`payload/RomFS/` 齐全
- [ ] `sha256sum game.nxpack` 记下来，装机后对照
- [ ] 包未上传到任何公开位置

## 6. 与 HAP 构建的关系

如果你还要在 Linux 上自己编 HAP（不经 CI）：

```bash
# 需要已安装的华为 command line tools（本环境已有）
hvigorw --mode module -p module=entry@default -p product=default assembleHap --no-daemon
```

这一步会调用 `tools/` 之外的构建链，与打包互不依赖；NXdeck 的 Release HAP 由 CI 产出，一般不必自己编。
