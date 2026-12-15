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
