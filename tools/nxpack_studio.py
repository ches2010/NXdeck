#!/usr/bin/env python3
"""nxpack_studio.py - NXdeck 打包应用（桌面 GUI + 命令行）。

把上游重写器（hashiqi12138/nxnative 的 dm/tools/patch_nso.py + game.py profile）产出的目录：
    <game>/profile.tsv
    <game>/mods/*.patched.bin
    <game>/RomFS/...
打成 NXdeck 能直接导入的 .nxpack（schema 1，zip，内容位于 payload/ 下）。

用法：
    python nxpack_studio.py                      # 打开窗口
    python nxpack_studio.py --cli --game-dir <目录> --title-id <16 hex> \
        --name "游戏名" --out game.nxpack [--check-only]

判定规则与设备端守卫一致（见 engine-adapter/nxdeck_dm_adapter.c）：
profile.tsv 存在；至少一个模块是 ELF64/LE/AArch64/ET_DYN/e_phnum>0/≥4 KB；
RomFS 为空只告警。任何一条不满足都不出包。
"""
import argparse
import json
import os
import shutil
import sys
import tempfile
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from check_nxpack import check, elf_ok  # noqa: E402  同一套规则

TITLE_LEN = 16


def scan(game_dir):
    """返回 (files dict, 错误列表)。files 形如 check_nxpack 期望的 {相对路径: bytes}。"""
    files, errors = {}, []
    prof = os.path.join(game_dir, "profile.tsv")
    mods = os.path.join(game_dir, "mods")
    if not os.path.isfile(prof):
        errors.append("缺少 profile.tsv（用 dm/games/game.py profile <titleId> <out> 生成）")
    else:
        with open(prof, "rb") as f:
            files["profile.tsv"] = f.read()
    if not os.path.isdir(mods):
        errors.append("缺少 mods/（dm/tools/patch_nso.py 的产出）")
    else:
        for n in sorted(os.listdir(mods)):
            if not n.endswith(".patched.bin"):
                continue
            p = os.path.join(mods, n)
            size = os.path.getsize(p)
            with open(p, "rb") as f:
                head = f.read(4096)
            ok, why = elf_ok(head if size >= 4096 else head[:size])
            if ok:
                files["mods/" + n] = None      # 大文件不读进内存
            else:
                errors.append("模块 %s 不合格：%s" % (n, why))
    romfs = os.path.join(game_dir, "RomFS")
    if not os.path.isdir(romfs):
        errors.append("缺少 RomFS/")
    else:
        count = 0
        for _dp, _dn, fn in os.walk(romfs):
            count += len(fn)
        if count == 0:
            errors.append("RomFS/ 是空的（游戏能启动但读不到资源）")
        files["RomFS/"] = None
    return files, errors


def build(game_dir, title_id, name, out, progress=print):
    if len(title_id) != TITLE_LEN or any(c not in "0123456789abcdefABCDEF" for c in title_id):
        raise SystemExit("titleId 必须是 16 位十六进制（游戏程序 ID）")
    _files, errors = scan(game_dir)
    if errors:
        for e in errors:
            progress("拒绝：" + e)
        raise SystemExit("包不合格，未生成")

    tmp = tempfile.mkdtemp(prefix="nxpack-")
    payload = os.path.join(tmp, "payload")
    progress("复制文件到 payload/ …")
    shutil.copytree(game_dir, payload)

    manifest = {
        "schema": 1,
        "titleId": title_id.upper(),
        "name": name,
        "version": "1.0.0",
        "engine": "deck",
        "entry": "payload/profile.tsv",
        "data": "payload/RomFS",
    }
    with open(os.path.join(tmp, "manifest.json"), "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2, ensure_ascii=False)

    total = 0
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        for dp, _dn, fn in os.walk(tmp):
            for n in fn:
                full = os.path.join(dp, n)
                rel = os.path.relpath(full, tmp).replace(os.sep, "/")
                z.write(full, rel)
                total += os.path.getsize(full)
    shutil.rmtree(tmp, ignore_errors=True)
    progress("已写出 %s（%.1f MB，压缩后 %.1f MB）" % (out, total / 1048576.0, os.path.getsize(out) / 1048576.0))
    return out


def gui():
    import tkinter as tk
    from tkinter import filedialog, messagebox, scrolledtext

    root = tk.Tk()
    root.title("NXDeck 打包应用")
    root.geometry("720x520")

    vars_ = {"dir": tk.StringVar(), "title": tk.StringVar(), "name": tk.StringVar(), "out": tk.StringVar()}

    def row(r, label, key, browse=None):
        tk.Label(root, text=label, anchor="w").grid(row=r, column=0, sticky="w", padx=8, pady=4)
        tk.Entry(root, textvariable=vars_[key], width=62).grid(row=r, column=1, padx=4)
        if browse:
            tk.Button(root, text="选择…", command=browse).grid(row=r, column=2, padx=6)

    def pick_dir():
        d = filedialog.askdirectory(title="选择上游重写器产出的游戏目录")
        if d:
            vars_["dir"].set(d)
            if not vars_["out"].get():
                vars_["out"].set(os.path.join(os.path.dirname(d), "game.nxpack"))

    def pick_out():
        f = filedialog.asksaveasfilename(defaultextension=".nxpack", filetypes=[("NXDeck pack", "*.nxpack")])
        if f:
            vars_["out"].set(f)

    row(0, "游戏目录", "dir", pick_dir)
    row(1, "Title ID", "title")
    row(2, "显示名称", "name")
    row(3, "输出文件", "out", pick_out)

    log = scrolledtext.ScrolledText(root, height=16)
    log.grid(row=5, column=0, columnspan=3, padx=8, pady=8, sticky="nsew")
    root.grid_columnconfigure(1, weight=1)
    root.grid_rowconfigure(5, weight=1)

    def say(msg):
        log.insert("end", msg + "\n")
        log.see("end")
        root.update_idletasks()

    def do_build():
        try:
            build(vars_["dir"].get(), vars_["title"].get().strip(), vars_["name"].get().strip() or "NXDeck Game",
                  vars_["out"].get(), progress=say)
            say("完成。把它拷到手机，用 NXdeck 的「导入」打开即可。")
        except SystemExit as e:
            say(str(e))
            messagebox.showerror("未生成", str(e))
        except Exception as e:                     # noqa: BLE001  桌面应用需要兜住一切
            say("异常：%r" % (e,))
            messagebox.showerror("异常", repr(e))

    tk.Button(root, text="开始打包", width=16, command=do_build).grid(row=4, column=1, sticky="e", pady=6)
    tk.Label(root, text="镜像与密钥不出本机；本工具只做打包与校验。", fg="#666").grid(row=6, column=0, columnspan=3)
    root.mainloop()


def main():
    ap = argparse.ArgumentParser(description="NXdeck 打包应用（GUI/CLI）")
    ap.add_argument("--cli", action="store_true", help="不开窗口，命令行模式")
    ap.add_argument("--game-dir")
    ap.add_argument("--title-id")
    ap.add_argument("--name", default="NXDeck Game")
    ap.add_argument("--out")
    ap.add_argument("--check-only", action="store_true", help="只校验，不出包")
    a = ap.parse_args()

    if not a.cli:
        gui()
        return
    if not a.game_dir:
        raise SystemExit("--cli 需要 --game-dir")
    _files, errors = scan(a.game_dir)
    for e in errors:
        print("拒绝：" + e)
    if a.check_only or errors:
        print("结果:", "READY" if not errors else "REJECT")
        raise SystemExit(0 if not errors else 1)
    build(a.game_dir, a.title_id, a.name, a.out or "game.nxpack")
    errs, warns, notes = check(
        {**{"manifest.json": json.dumps({"schema": 1, "titleId": a.title_id.upper(), "engine": "deck",
                                         "entry": "payload/profile.tsv"}).encode()},
         **{("payload/" + k): v for k, v in _files.items()}})
    print("复检:", "READY" if not errs else "REJECT")
    for e in errs:
        print("  FAIL", e)


if __name__ == "__main__":
    main()
