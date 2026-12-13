# AGENTS.md — Shinkuro 仓库约定与排障手册

本文件面向在本仓库工作的 agent 与人：记录硬性约定、常用命令，以及踩过的环境坑。
正文用简体中文；代码标识符、路径、配置键保持英文。

## 1. 项目地图

| 路径 | 说明 |
|---|---|
| `electron/main/` | Electron 主进程：`index.ts`（窗口、IPC、单实例）、`vault.ts`（stdio JSON-RPC 驱动 C++ 后端）、`config.ts`、`io.ts`、`autolock.ts`、`integrity.ts` |
| `electron/preload/` | `contextBridge` 暴露 `window.ipcRenderer`，构建产物必须是 CJS（`index.cjs`），因为 `sandbox: true` 的预加载不支持 ESM |
| `src/` | Vue 3 渲染层，自绘组件（`GfIcon` / `GfDialog` / `GfToasts`），无 UI 组件库 |
| `cpp_backend/` | C++17 加密引擎，与 Electron 通过 stdio 上的 JSON-RPC 通信；构建产物 `cpp_backend/build/vault_backend.exe` |
| `.dev-user-data/` | 开发态 userData（`app.setName('Shinkuro dev')`），**不是** `%APPDATA%\Shinkuro` |
| `.tmp/` | 本地截图/探测脚本等临时产物，已 gitignore |

## 2. 常用命令

```powershell
pnpm install
pnpm build:backend      # 编译 C++ 后端
pnpm dev                # 开发（vite + electron）
pnpm build              # 构建安装包
pnpm exec vue-tsc --noEmit
```

## 3. 硬性约定

- **只 commit，不 push**。git push 由用户本人执行。
- 包管理器是 **pnpm 12**。pnpm 只读 `pnpm-workspace.yaml` 中的 `allowBuilds` / `overrides` / `onlyBuiltDependencies`，**不再读 `package.json` 里的 `pnpm` 字段**；依赖的 install/postinstall 脚本需在 `allowBuilds` 里放行，否则报 `ERR_PNPM_IGNORED_BUILDS`。
- **重编 C++ 后端前必须先杀掉 `electron.exe` 与 `vault_backend.exe`**，否则链接阶段报 `Permission denied`（exe 被占用）。
- 文档成对维护：`README.md` ↔ `README.en.md`，`cpp_backend/README.md` ↔ `cpp_backend/README.en.md`。改一边必须同步另一边。
- 开发态临时解密文件落在 userData 下的 `vault-temp/`（见 `.dev-user-data/vault-temp`），选择顺序为 `%TEMP%\shinkuro-vault` → `%LOCALAPPDATA%\Shinkuro\vault-temp` → `<vault 所在目录>\.shinkuro-temp`。

## 4. Windows 完整性级别（Low Mandatory Level）排障

### 症状

- 保存/打开对话框拒绝桌面、文档等目录（「你没有权限在此位置中保存文件」）；
- 保险柜内文件「已解密到临时文件，但系统未能自动打开」，或弹「Windows 无法访问指定设备、路径或文件」；
- 临时文件目录退到 `%LOCALAPPDATA%` 甚至保险柜同目录的 `.shinkuro-temp`；
- 主进程日志 `startup.log` 里 `integrity=Low`，而终端 `whoami` 显示 Medium。

### 机制

Windows 规定：**进程完整性级别 = min(令牌完整性级别, 可执行文件完整性级别)**。
只要 `electron.exe` 这个文件本身带 Low 标签，即使从 Medium 终端启动，主进程仍是 Low，对 Medium 目录（桌面、文档、`%TEMP%`）只有读权限。

### 检查

```powershell
icacls D:\Shinkuro | findstr Mandatory
icacls node_modules\electron\dist\electron.exe | findstr Mandatory
icacls D:\ | findstr Mandatory        # 应为空（默认 Medium）
Get-Content D:\Shinkuro\.dev-user-data\startup.log -Tail 5
```

### 修复（必须在用户自己的 Medium 终端执行，agent 沙箱是 Low，改不动）

```powershell
cd D:\Shinkuro

# 1) 沙箱创建的文件所有者不同，先拿回所有权
takeown /f D:\Shinkuro /r /d y | Out-Null

# 2) 逐个显式重设为 Medium
icacls D:\Shinkuro /setintegritylevel Medium /T /C

# 3) 验证：两行都应显示 Medium
icacls D:\Shinkuro | findstr Mandatory
icacls node_modules\electron\dist\electron.exe | findstr Mandatory

# 4) 重启验证
pnpm dev
Get-Content D:\Shinkuro\.dev-user-data\startup.log -Tail 3   # 期望 integrity=Medium
```

注意：`icacls /setintegritylevel "(OI)(CI)Medium"` 只改目录的继承模板，**不会追溯已有文件**，必须用不带 `(OI)(CI)` 的 `/T` 形式逐个设置。若仍有 `Access is denied`，对该路径重复 `takeown` 后再执行。

### 复发预防

- 不要让 agent 的沙箱终端（workspace-write，Low 令牌）去创建或改动仓库文件后再用普通终端跑应用；
- 怀疑权限问题时，先用 `startup.log` 的 `integrity=` 判断主进程令牌，再看 `icacls` 的文件标签，不要先怀疑 Electron 版本或前端代码。

## 5. 其他已知坑

- 单实例锁：旧实例未退出时新实例会静默退出，表现为「改了代码没生效」。启动前 `Get-Process electron, vault_backend | Stop-Process -Force`。
- `pnpm dev` 启动的 vite 端口 5173；渲染层改动热更新，主进程改动由 vite-plugin-electron 重启。
- Electron 在无 GPU/受限环境下需 `--no-sandbox --disable-gpu` 才能启动（仅限自动化/截图场景）。
