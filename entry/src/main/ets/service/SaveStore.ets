import fs from '@ohos.file.fs';
import { common } from '@kit.AbilityKit';

/**
 * Platform-side save snapshot manager (design doc M3 "快照/存档管理").
 *
 * Convention with the engine: a game writes its saves under
 *   <files>/games/<titleId>/saves/
 * NXDeck never interprets their content; it only copies that directory to
 *   <files>/snapshots/<titleId>/<YYYYMMDD-HHmmss>/
 * so a user can roll back after a bad run. This keeps the platform free of
 * engine-specific state formats (the engine-side serialisation hook is still
 * pending; see docs/ACCEPTANCE.md N6).
 */

export interface SaveSnapshot {
  stamp: string;
  path: string;
  bytes: number;
}

const SAVES_DIR = 'saves';
const SNAP_DIR = 'snapshots';
const KEEP = 5;

function rmrf(path: string): void {
  if (!fs.accessSync(path)) {
    return;
  }
  const st = fs.statSync(path);
  if (st.isDirectory()) {
    for (const name of fs.listFileSync(path)) {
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
  for (const name of fs.listFileSync(src)) {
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

function stamp(): string {
  const d = new Date();
  const p = (n: number): string => (n < 10 ? '0' + n : '' + n);
  // Millisecond suffix: two snapshots in the same second must not collide
  // (observed on device: the second create silently replaced the first one).
  const ms = d.getMilliseconds();
  return '' + d.getFullYear() + p(d.getMonth() + 1) + p(d.getDate()) + '-' +
    p(d.getHours()) + p(d.getMinutes()) + p(d.getSeconds()) + '-' +
    (ms < 10 ? '00' : ms < 100 ? '0' : '') + ms;
}

function formatSize(bytes: number): string {
  if (bytes >= 1048576) {
    return (bytes / 1048576).toFixed(1) + ' MB';
  }
  if (bytes >= 1024) {
    return (bytes / 1024).toFixed(1) + ' KB';
  }
  return bytes + ' B';
}

export class SaveStore {
  static savesPath(ctx: common.UIAbilityContext, titleId: string): string {
    return ctx.filesDir + '/games/' + titleId + '/' + SAVES_DIR;
  }

  static rootPath(ctx: common.UIAbilityContext, titleId: string): string {
    return ctx.filesDir + '/' + SNAP_DIR + '/' + titleId;
  }

  static list(ctx: common.UIAbilityContext, titleId: string): SaveSnapshot[] {
    const root = SaveStore.rootPath(ctx, titleId);
    const out: SaveSnapshot[] = [];
    if (!fs.accessSync(root)) {
      return out;
    }
    for (const name of fs.listFileSync(root)) {
      const p = root + '/' + name;
      try {
        if (!fs.statSync(p).isDirectory()) {
          continue;
        }
        out.push({ stamp: name, path: p, bytes: dirSize(p) });
      } catch (e) {
        // skip unreadable entry
      }
    }
    out.sort((a: SaveSnapshot, b: SaveSnapshot): number => (a.stamp < b.stamp ? 1 : -1));
    return out;
  }

  static summary(ctx: common.UIAbilityContext, titleId: string): string {
    const list = SaveStore.list(ctx, titleId);
    const hasSaves = fs.accessSync(SaveStore.savesPath(ctx, titleId));
    if (!hasSaves && list.length === 0) {
      return '引擎尚未写入 saves/，也没有快照';
    }
    if (list.length === 0) {
      return '存档目录存在，暂无快照';
    }
    return '快照 ' + list.length + ' 个 · 最近 ' + list[0].stamp + ' · ' + formatSize(list[0].bytes);
  }

  static create(ctx: common.UIAbilityContext, titleId: string): string {
    const saves = SaveStore.savesPath(ctx, titleId);
    if (!fs.accessSync(saves)) {
      return '该游戏还没有存档目录（引擎约定：写入 games/' + titleId + '/saves/）';
    }
    const root = SaveStore.rootPath(ctx, titleId);
    if (!fs.accessSync(root)) {
      fs.mkdirSync(root, true);
    }
    const name = stamp();
    const dst = root + '/' + name;
    rmrf(dst);
    copyDir(saves, dst);
    const list = SaveStore.list(ctx, titleId);
    for (let i = KEEP; i < list.length; i++) {
      rmrf(list[i].path);   // keep the newest KEEP snapshots
    }
    return '已创建快照 ' + name + ' · ' + formatSize(dirSize(dst));
  }

  static restoreLatest(ctx: common.UIAbilityContext, titleId: string): string {
    const list = SaveStore.list(ctx, titleId);
    if (list.length === 0) {
      return '没有可恢复的快照';
    }
    const saves = SaveStore.savesPath(ctx, titleId);
    rmrf(saves);
    copyDir(list[0].path, saves);
    return '已恢复 ' + list[0].stamp + '（覆盖 saves/）';
  }

  static clear(ctx: common.UIAbilityContext, titleId: string): string {
    rmrf(SaveStore.rootPath(ctx, titleId));
    return '已清理全部快照';
  }
}
