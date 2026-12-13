import path from "node:path";
import { Exist, ReadJSON, WriteJSON, Mkdir, RootDistPath, LegacyRootDistPath } from './io'
import { type Config } from '../../type'

const OriginConfig: Config = {
  theme: "light",
  palette: "steel",
  idleLockMinutes: 20,
};

/** Idle-lock default, in minutes; the settings dialog persists idleLockMinutes to config.json. */
export const DEFAULT_IDLE_LOCK_MINUTES = 20;

export function getIdleLockMinutes(): number{
  const raw = getConfig()?.idleLockMinutes;
  if(typeof raw !== "number" || !Number.isFinite(raw)){
    return DEFAULT_IDLE_LOCK_MINUTES;
  }
  return Math.min(720, Math.max(0, Math.round(raw)));
}

function ConfigDistPath(): string{
  return RootDistPath();
}

function ConfigFilePath(): string{
  return path.join(RootDistPath(), "config.json");
}

export type ConfigWriteResult = { ok: true } | { ok: false; error: string }

export function checkConfig(): void{
  try{
    Mkdir(ConfigDistPath());
    migrateLegacyConfig();
    if(!isConfigFileExist()){
      ConfigInit();
    }
    migrateConfigFile();
  }catch(e){
    // A broken config directory must never stop the app from opening: the
    // renderer falls back to defaults when the file cannot be read.
    console.error("[config] initialise failed:", e);
  }
  console.log("Config File Ready");
}

/** Fills in keys added after a config file was first written (e.g. `palette`). */
export function normalizeConfig(raw: Partial<Config> | undefined): Config{
  const theme = raw?.theme === "dark" ? "dark" : "light";
  const palette = raw?.palette === "rose" || raw?.palette === "celadon" ? raw.palette : "steel";
  const idle = typeof raw?.idleLockMinutes === "number" && Number.isFinite(raw.idleLockMinutes)
    ? Math.min(720, Math.max(0, Math.round(raw.idleLockMinutes)))
    : DEFAULT_IDLE_LOCK_MINUTES;
  return { theme, palette, idleLockMinutes: idle };
}

export function getConfig(): Config | undefined{
  try{
    return ReadJSON(ConfigFilePath()) as Config;
  }catch(e){
    return undefined;
  }
}

export function writeConfig(data: Config): ConfigWriteResult{
  try{
    Mkdir(ConfigDistPath());
    WriteJSON(ConfigFilePath(), data);
    return { ok: true };
  }catch(e){
    const error = e instanceof Error ? e.message : String(e);
    console.error("[config] write failed:", error);
    return { ok: false, error };
  }
}

function ConfigInit(): void{
  const result = writeConfig(OriginConfig);  if(!result.ok){
    console.error("[config] cannot write default config:", result.error);
  }
}

function isConfigFileExist(): boolean{
  return Exist(ConfigFilePath());
}

function migrateLegacyConfig(): void{
  try{
    if(isConfigFileExist()){
      return;
    }
    const legacy = path.join(LegacyRootDistPath(), "config.json");
    if(!Exist(legacy)){
      return;
    }
    const data = ReadJSON(legacy) as Config;
    WriteJSON(ConfigFilePath(), data);
    console.log("[config] migrated legacy config from", legacy);
  }catch(e){
    console.warn("[config] legacy config migration skipped:", e);
  }
}

/** Rewrites config files written by older builds so every key exists. */
function migrateConfigFile(): void{
  if(!isConfigFileExist()){
    return;
  }
  try{
    const raw = ReadJSON(ConfigFilePath()) as Partial<Config>;
    const normalized = normalizeConfig(raw);
    if(JSON.stringify(raw) === JSON.stringify(normalized)){
      return;
    }
    writeConfig(normalized);
    console.log("[config] migrated config.json to the current schema");
  }catch(e){
    console.warn("[config] config schema migration skipped:", e);
  }
}
