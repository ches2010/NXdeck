import fs from '@ohos.file.fs';
import { common } from '@kit.AbilityKit';

const LOG_FILE = 'nxdeck.log';

export class DeckLog {
  static append(context: common.UIAbilityContext, line: string): void {
    try {
      const dir = context.filesDir + '/logs';
      if (!fs.accessSync(dir)) {
        fs.mkdirSync(dir, true);
      }
      const path = dir + '/' + LOG_FILE;
      const file = fs.openSync(path,
        fs.OpenMode.CREATE | fs.OpenMode.WRITE_ONLY | fs.OpenMode.APPEND);
      try {
        fs.writeSync(file.fd, new Date().toISOString() + ' ' + line + '\n');
      } finally {
        fs.closeSync(file);
      }
    } catch (e) {
      // logging must never break the caller
    }
  }

  static read(context: common.UIAbilityContext): string {
    try {
      const path = context.filesDir + '/logs/' + LOG_FILE;
      if (!fs.accessSync(path)) {
        return '';
      }
      return fs.readTextSync(path);
    } catch (e) {
      return '';
    }
  }
}
