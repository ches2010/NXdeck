import { configure, engineInfo, engineStats, probe, start, stop, version } from 'libnxhost.so';
import { EngineInfo, EngineProbe } from '../model/Engine';

const EMPTY: EngineInfo = { present: false, name: 'none', version: '', abi: 0 };

export class NativeBridge {
  static setRoots(filesRoot: string, cacheRoot: string): void {
    try {
      configure(filesRoot, cacheRoot);
    } catch (e) {
      // engine may be absent; start() will report NX_ERR_NO_ENGINE
    }
  }

  static info(): EngineInfo {
    try {
      const text = engineInfo();
      const parsed = JSON.parse(text) as EngineInfo;
      if (parsed !== null && parsed !== undefined) {
        return parsed;
      }
      return EMPTY;
    } catch (e) {
      return EMPTY;
    }
  }

  static stats(): string {
    try {
      return engineStats() as string;
    } catch (e) {
      return '{}';
    }
  }

  static probeEngine(engineId: string): EngineProbe {
    try {
      return JSON.parse(probe(engineId)) as EngineProbe;
    } catch (e) {
      return { ok: false, reason: 'call_failed' };
    }
  }

  static start(titleId: string, surfaceId: string, engineId: string): number {
    try {
      return start(titleId, surfaceId, engineId) as number;
    } catch (e) {
      return -9;
    }
  }

  static stop(): void {
    try {
      stop();
    } catch (e) {
      // ignore: stopping an idle engine is harmless
    }
  }

  static hostVersion(): string {
    try {
      return version() as string;
    } catch (e) {
      return 'unknown';
    }
  }
}
