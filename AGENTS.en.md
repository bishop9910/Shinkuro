# AGENTS.md — Shinkuro repository conventions and troubleshooting manual

This file is for agents and people working in this repository: hard conventions, common commands, and the environment pitfalls we have already hit.
Body text is in Simplified Chinese in [AGENTS.md](AGENTS.md); this English mirror keeps the same structure. Code identifiers, paths and config keys stay in English in both.

## 1. Project map

| Path | Description |
|---|---|
| `electron/main/` | Electron main process: `index.ts` (window, IPC, single instance), `vault.ts` (stdio JSON-RPC driver for the C++ backend), `config.ts`, `io.ts`, `autolock.ts`, `integrity.ts` |
| `electron/preload/` | `contextBridge` exposes `window.ipcRenderer`; the build output must be CJS (`index.cjs`), because a `sandbox: true` preload does not support ESM |
| `src/` | Vue 3 renderer, hand-drawn components (`GfIcon` / `GfDialog` / `GfToasts`), no UI component library |
| `cpp_backend/` | C++17 encryption engine, talking to Electron over JSON-RPC on stdio; build output `cpp_backend/build/vault_backend.exe` |
| `.dev-user-data/` | Development userData (`app.setName('Shinkuro dev')`), **not** `%APPDATA%\Shinkuro` |
| `.tmp/` | Local screenshot/probe scripts and other throwaway artifacts, gitignored |

## 2. Common commands

```powershell
pnpm install
pnpm build:backend      # build the C++ backend
pnpm dev                # development (vite + electron)
pnpm build              # build the installer
pnpm exec vue-tsc --noEmit
```

## 3. Hard conventions

- **Commit only, never push.** `git push` is performed by the user.
- The package manager is **pnpm 12**. pnpm only reads `allowBuilds` / `overrides` / `onlyBuiltDependencies` from `pnpm-workspace.yaml` and **no longer reads the `pnpm` field in `package.json`**; dependency install/postinstall scripts must be allowlisted in `allowBuilds`, otherwise pnpm reports `ERR_PNPM_IGNORED_BUILDS`.
- **Kill `electron.exe` and `vault_backend.exe` before rebuilding the C++ backend**, otherwise the link step fails with `Permission denied` (the exe is in use).
- Documentation is maintained in pairs: `README.md` ↔ `README.en.md`, `cpp_backend/README.md` ↔ `cpp_backend/README.en.md`, `AGENTS.md` ↔ `AGENTS.en.md`. Changing one side requires syncing the other.
- Development transient decrypted files live in `vault-temp/` under userData (see `.dev-user-data/vault-temp`); the fallback order is `%TEMP%\shinkuro-vault` → `%LOCALAPPDATA%\Shinkuro\vault-temp` → `<vault directory>\.shinkuro-temp`.
- Appearance is two-dimensional: `theme` (`light` / `dark`) × `palette` (`steel` / `rose` / `celadon`), both persisted in `config.json`. Tokens live in the `html:not(.dark)[data-palette=...]` and `html.dark[data-palette=...]` blocks of `src/assets/style/base.css`; `applyTheme(theme, palette)` flips both `html.dark` and `data-palette`. **Change colours through those tokens only — do not hard-code colours inside components** (the palette swatches in Settings are the exception).
- All `config.json` reads and writes go through `ReadJSON` / `writeConfig` in `electron/main/`: `ReadJSON` strips a UTF-8 BOM. When you add a config key, add it to `normalizeConfig()` in `config.ts` as well — old files are upgraded on startup by `migrateConfigFile()` (idempotent, never changes existing values). **Change colours through those tokens only — do not hard-code colours inside components** (the palette swatches in Settings are the exception).

## 4. Windows integrity level (Low Mandatory Level) troubleshooting

### Symptoms

- Save/open dialogs refuse Desktop, Documents and similar directories ("You don't have permission to save in this location");
- Vault files show "decrypted to a temporary file, but the system could not open it", or a "Windows cannot access the specified device, path, or file" dialog;
- The temp directory falls back to `%LOCALAPPDATA%` and even to `.shinkuro-temp` next to the vault;
- The main-process log `startup.log` records `integrity=Low` while `whoami` in the terminal reports Medium.

### Mechanism

Windows enforces: **process integrity level = min(token integrity level, executable file integrity level)**.
If `electron.exe` itself carries a Low label, the main process stays Low even when launched from a Medium terminal, and it has read-only access to Medium directories (Desktop, Documents, `%TEMP%`).

### Check

```powershell
icacls D:\Shinkuro | findstr Mandatory
icacls node_modules\electron\dist\electron.exe | findstr Mandatory
icacls D:\ | findstr Mandatory        # should be empty (Medium by default)
Get-Content D:\Shinkuro\.dev-user-data\startup.log -Tail 5
```

### Fix (requires elevation; verified 2026-12-13)

Writing SACLs from a non-elevated terminal fails: the agent session token only carries `SeChangeNotifyPrivilege` (`icacls` itself reports `Access is denied`), and `sudo` is rejected by UAC. The workable approach is to launch an **elevated cmd with a hidden window**, write output to a log, and poll it:

```powershell
# 1) Write a batch file (under .tmp is fine)
@'
@echo off
chcp 65001 >nul
echo [%TIME%] start > D:\Shinkuro\.tmp\il-fix.log
takeown /f D:\Shinkuro /r /d y >nul 2>&1
icacls D:\Shinkuro /setintegritylevel Medium /T /C >> D:\Shinkuro\.tmp\il-fix.log 2>&1
echo [%TIME%] done exit=%ERRORLEVEL% >> D:\Shinkuro\.tmp\il-fix.log
'@ | Set-Content D:\Shinkuro\.tmp\il-fix.cmd -Encoding ascii

# 2) Run elevated (-WindowStyle Hidden is essential: a visible window makes users think it hung and close it)
Start-Process cmd.exe -Verb RunAs -WindowStyle Hidden -ArgumentList '/c','D:\Shinkuro\.tmp\il-fix.cmd'

# 3) Poll until the log says done (about 2-3 minutes for 60k objects)
Start-Sleep 180; Get-Content D:\Shinkuro\.tmp\il-fix.log -Tail 2

# 4) Verify
icacls node_modules\electron\dist\electron.exe | findstr Mandatory
icacls cpp_backend\build\vault_backend.exe | findstr Mandatory
pnpm dev
Get-Content D:\Shinkuro\.dev-user-data\startup.log -Tail 3   # expect integrity=Medium
```

Measured result: `Successfully processed 59762 files; Failed processing 0 files`; afterwards `startup.log` recorded
`integrity=Medium` and saving to the Desktop / opening files worked again.

Note: `icacls /setintegritylevel "(OI)(CI)Medium"` only changes the directory's inheritance template and **does not retroactively touch existing files**; use the `/T` form without `(OI)(CI)` to stamp every object.

### Preventing recurrence

- Do not let an agent's sandboxed terminal (workspace-write, Low token) create or modify repository files and then run the app from a normal terminal;
- When suspicious permission errors appear, first read `integrity=` from `startup.log`, then inspect the file labels with `icacls`; do not blame the Electron version or the renderer code first.

## 5. Other known pitfalls

- Single-instance lock: if an old instance is still running, the new one exits silently and code changes appear not to take effect. Before starting: `Get-Process electron, vault_backend | Stop-Process -Force`.
- `pnpm dev` serves vite on port 5173; renderer changes hot-reload, main-process changes are restarted by vite-plugin-electron.
- Electron needs `--no-sandbox --disable-gpu` to start in GPU-less or restricted environments (automation/screenshot use only).
