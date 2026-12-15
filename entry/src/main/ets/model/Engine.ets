export interface EngineEntry {
  name: string;
  id: string;
  version: string;
  abi: number;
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
