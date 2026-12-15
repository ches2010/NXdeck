export const configure: (filesRoot: string, cacheRoot: string) => void;
export const engineInfo: () => string;
export const engineStats: () => string;
export const probe: (engineId: string) => string;
export const start: (titleId: string, surfaceId: string, engineId: string) => number;
export const stop: () => void;
export const version: () => string;
