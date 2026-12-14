import fs from '@ohos.file.fs';
import { common } from '@kit.AbilityKit';
import { GameRecord } from '../model/Game';

const LIB_FILE: string = 'library.json';

export class LibraryStore {
  private static instance: LibraryStore | null = null;
  private games: GameRecord[] = [];
  private filePath: string = '';

  static get(): LibraryStore {
    if (LibraryStore.instance === null) {
      LibraryStore.instance = new LibraryStore();
    }
    return LibraryStore.instance;
  }

  init(context: common.UIAbilityContext): void {
    this.filePath = context.filesDir + '/' + LIB_FILE;
    this.load();
  }

  private load(): void {
    this.games = [];
    if (!fs.accessSync(this.filePath)) {
      return;
    }
    try {
      const text = fs.readTextSync(this.filePath);
      const parsed = JSON.parse(text) as GameRecord[];
      if (parsed !== null && parsed !== undefined) {
        this.games = parsed;
      }
    } catch (e) {
      this.games = [];
    }
  }

  private save(): void {
    try {
      const file = fs.openSync(this.filePath,
        fs.OpenMode.CREATE | fs.OpenMode.WRITE_ONLY | fs.OpenMode.TRUNC);
      try {
        fs.writeSync(file.fd, JSON.stringify(this.games));
      } finally {
        fs.closeSync(file);
      }
    } catch (e) {
      // keep the in-memory list usable even if persistence fails
    }
  }

  list(): GameRecord[] {
    return this.games.slice();
  }

  find(titleId: string): GameRecord | null {
    for (const g of this.games) {
      if (g.titleId === titleId) {
        return g;
      }
    }
    return null;
  }

  upsert(record: GameRecord): void {
    const next: GameRecord[] = [];
    let replaced = false;
    for (const g of this.games) {
      if (g.titleId === record.titleId) {
        next.push(record);
        replaced = true;
      } else {
        next.push(g);
      }
    }
    if (!replaced) {
      next.push(record);
    }
    this.games = next;
    this.save();
  }

  remove(titleId: string): void {
    const next: GameRecord[] = [];
    for (const g of this.games) {
      if (g.titleId !== titleId) {
        next.push(g);
      }
    }
    this.games = next;
    this.save();
  }

  touch(titleId: string): void {
    const g = this.find(titleId);
    if (g !== null) {
      g.lastPlayedAt = Date.now();
      this.save();
    }
  }

  totalBytes(): number {
    let total = 0;
    for (const g of this.games) {
      total += g.sizeBytes;
    }
    return total;
  }
}
