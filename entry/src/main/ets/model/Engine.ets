export interface EngineEntry {
  name: string;
  id: string;
  version: string;
  abi: number;
  source?: string;   // "builtin" (inside the HAP) or "external" (<files>/engines)
  path?: string;
}

export interface EngineInfo {
  present: boolean;
  name: string;
  version: string;
  abi: number;
  engines?: EngineEntry[];
}

/** Aggregated by nxhost: engine frame timings plus process RSS. */
export interface EngineStats {
  engine?: string;
  frames?: number;
  fps?: number;
  p50?: number;
  p99?: number;
  rssKb?: number;
  extent?: string;
  transform?: number;
}

/** Result of the one-shot engine self test (init + shutdown). */
export interface EngineProbe {
  ok: boolean;
  engine?: string;
  name?: string;
  ms?: number;
  reason?: string;
  code?: number;
}
