import { app } from "electron";
import fs from "node:fs";
import os from 'node:os';
import path from "node:path";

/**
 * Where the app keeps its own state (config.json).
 *
 * This must be Electron's per-user data directory. Older builds used
 * `<home>/<appName>`, which is not writable for every account and produced
 * `EPERM` when the user changed a setting. Resolve it lazily: `userData` is
 * redirected in development (see electron/main/index.ts), so a module-level
 * constant would capture the wrong directory.
 */
export function RootDistPath(): string {
  return app.getPath("userData")
}

/** Directory used by builds before the move to `userData`; only read for migration. */
export function LegacyRootDistPath(): string {
  return path.join(os.homedir(), app.getName())
}

export function Exist(path: string): boolean{
  return fs.existsSync(path)
}

export function ReadJSON(path: string): object{
  // Tolerate a UTF-8 BOM: hand-edited or tool-written files may include one,
  // and JSON.parse rejects it.
  return JSON.parse(fs.readFileSync(path).toString().replace(/^\uFEFF/, ""));
}

export function WriteJSON(path: string, object: object): void{
  fs.writeFileSync(path, JSON.stringify(object));
}

export function Mkdir(path: string): void{
  fs.mkdirSync(path, { recursive: true });
}
