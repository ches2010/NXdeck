export interface GameRecord {
  titleId: string;
  name: string;
  version: string;
  engine: string;
  iconPath: string;
  root: string;
  sizeBytes: number;
  installedAt: number;
  lastPlayedAt: number;
}

export interface PackManifest {
  schema: number;
  titleId: string;
  name: string;
  version: string;
  engine: string;
  entry: string;
  data: string;
  sizeBytes?: number;
}
