export type Theme = "light" | "dark";
export type Palette = "steel" | "rose" | "celadon";

export type Config = {
  theme: Theme;
  /** Colour palette applied on top of light/dark. */
  palette?: Palette;
  /** Minutes of inactivity before the open vault locks itself. 0 disables it. */
  idleLockMinutes?: number;
}

export type NotifyOption = {
  title?: string;
  body: string;
}

/** Decimal uint64. "1" is the root. "0" is the root's parent sentinel. */
export type NodeId = string
export type VaultNode = VaultEntry & {
  id: NodeId
  parent: NodeId
  type: "file" | "directory"
}

export type VaultDirectory = {
  parent: NodeId
  entries: VaultNode[]
  physical_size: number
  free_bytes: number
}

export type NodeStat = VaultNode & { total_size: number; descendants: number }
export type SearchHit = VaultNode & { path: VaultNode[] }
export type ImportResult = { added: VaultNode[]; count: number }
export type ExportResult = { dir: string; count: number }
export type NodeQuery = { parent: NodeId; recursive: boolean; query: string }
export type IndexStats = {
  height: number; nodes: number; pages: number; live_pages: number
  cache_hits: number; cache_misses: number; cached: number; page_writes: number; commits: number
}

export type VaultEntry = {
  name: string;
  size: number;
  mtime: number;
}

export type VaultList = {
  path: string;
  count: number;
  files: VaultEntry[];
  physical_size?: number;
  free_bytes?: number;
}

export type OpenState = {
  open: boolean;
  path?: string;
}

export type AddFilesResult = {
  added: VaultEntry[];
  errors: string[];
}

export type OpenFileResult = {
  path: string;
  name: string;
  size: number;
  opened: boolean;
  openError: string | null;
}
