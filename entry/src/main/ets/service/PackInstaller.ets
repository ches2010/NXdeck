import fs from '@ohos.file.fs';
import { zlib } from '@kit.BasicServicesKit';
import { common } from '@kit.AbilityKit';
import { GameRecord, PackManifest } from '../model/Game';
import { LibraryStore } from './LibraryStore';
import { DeckLog } from './DeckLog';

export interface InstallResult {
  ok: boolean;
  titleId: string;
  message: string;
}

function rmrf(path: string): void {
  if (!fs.accessSync(path)) {
    return;
  }
  const st = fs.statSync(path);
  if (st.isDirectory()) {
    const names = fs.listFileSync(path);
    for (const name of names) {
      rmrf(path + '/' + name);
    }
    fs.rmdirSync(path);
  } else {
    fs.unlinkSync(path);
  }
}

function copyDir(src: string, dst: string): void {
  if (!fs.accessSync(dst)) {
    fs.mkdirSync(dst, true);
  }
  const names = fs.listFileSync(src);
  for (const name of names) {
    const s = src + '/' + name;
    const d = dst + '/' + name;
    if (fs.statSync(s).isDirectory()) {
      copyDir(s, d);
    } else {
      fs.copyFileSync(s, d);
    }
  }
}

function dirSize(path: string): number {
  const st = fs.statSync(path);
  if (!st.isDirectory()) {
    return st.size;
  }
  let total = 0;
  for (const name of fs.listFileSync(path)) {
    total += dirSize(path + '/' + name);
  }
  return total;
}

function isTitleId(value: string): boolean {
  return /^[0-9A-Fa-f]{16}$/.test(value);
}

export class PackInstaller {
  static async install(context: common.UIAbilityContext, uri: string): Promise<InstallResult> {
    const cache = context.cacheDir;
    const zipPath = cache + '/import.nxpack';
    const unpackDir = cache + '/unpack';
    try {
      if (fs.accessSync(zipPath)) {
        fs.unlinkSync(zipPath);
      }
      const src = fs.openSync(uri, fs.OpenMode.READ_ONLY);
      try {
        fs.copyFileSync(src.fd, zipPath);
      } finally {
        fs.closeSync(src);
      }

      rmrf(unpackDir);
      fs.mkdirSync(unpackDir, true);
      await zlib.decompressFile(zipPath, unpackDir);

      const manifestPath = unpackDir + '/manifest.json';
      if (!fs.accessSync(manifestPath)) {
        return { ok: false, titleId: '', message: '安装包缺少 manifest.json' };
      }
      const manifest = JSON.parse(fs.readTextSync(manifestPath)) as PackManifest;
      if (manifest.schema !== 1 ||
          !isTitleId(manifest.titleId) ||
          manifest.name.length === 0 ||
          manifest.engine.length === 0 ||
          manifest.entry.length === 0) {
        return { ok: false, titleId: '', message: 'manifest.json 字段不合法' };
      }
      if (!fs.accessSync(unpackDir + '/' + manifest.entry)) {
        return { ok: false, titleId: manifest.titleId, message: '安装包缺少入口文件' };
      }

      const gamesDir = context.filesDir + '/games';
      if (!fs.accessSync(gamesDir)) {
        fs.mkdirSync(gamesDir, true);
      }
      const target = gamesDir + '/' + manifest.titleId;
      rmrf(target);
      fs.mkdirSync(target, true);
      copyDir(unpackDir, target);

      const record: GameRecord = {
        titleId: manifest.titleId,
        name: manifest.name,
        version: manifest.version,
        engine: manifest.engine,
        iconPath: fs.accessSync(target + '/icon.png') ? target + '/icon.png' : '',
        root: target,
        sizeBytes: dirSize(target),
        installedAt: Date.now(),
        lastPlayedAt: 0
      };
      LibraryStore.get().upsert(record);
      DeckLog.append(context, 'import ok ' + record.titleId + ' ' + record.name);
      return { ok: true, titleId: record.titleId, message: '已安装 ' + record.name };
    } catch (e) {
      DeckLog.append(context, 'import fail ' + JSON.stringify(e));
      return { ok: false, titleId: '', message: '安装失败：' + JSON.stringify(e) };
    } finally {
      rmrf(unpackDir);
      if (fs.accessSync(zipPath)) {
        fs.unlinkSync(zipPath);
      }
    }
  }

  static uninstall(context: common.UIAbilityContext, titleId: string): boolean {
    try {
      rmrf(context.filesDir + '/games/' + titleId);
      LibraryStore.get().remove(titleId);
      DeckLog.append(context, 'uninstall ' + titleId);
      return true;
    } catch (e) {
      return false;
    }
  }
}
