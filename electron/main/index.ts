import { app, BrowserWindow, shell, ipcMain, dialog } from 'electron'
import { createRequire } from 'node:module'
import { fileURLToPath } from 'node:url'
import path from 'node:path'
import { appendFileSync } from 'node:fs'
import os from 'node:os'
import { showNotification } from './notify'
import { type NotifyOption, type Config } from '../../type'
import { init } from './init'
import { getRealImageData } from './image'
import { getConfig, writeConfig } from './config'
import { checkTheme } from './theme'
import { registerVaultIpc, lockVault, shutdownBackend } from './vault'
import { registerAutoLock, registerAutoLockIpc, stopAutoLock } from './autolock'
import { integrityLevel, isLowIntegrity } from './integrity'


// const require = createRequire(import.meta.url)
const __dirname = path.dirname(fileURLToPath(import.meta.url))

// The built directory structure
//
// ├─┬ dist-electron
// │ ├─┬ main
// │ │ └── index.js    > Electron-Main
// │ └─┬ preload
// │   └── index.mjs   > Preload-Scripts
// ├─┬ dist
// │ └── index.html    > Electron-Renderer
//
process.env.APP_ROOT = path.join(__dirname, '../..')

export const MAIN_DIST = path.join(process.env.APP_ROOT, 'dist-electron')
export const RENDERER_DIST = path.join(process.env.APP_ROOT, 'dist')
export const VITE_DEV_SERVER_URL = process.env.VITE_DEV_SERVER_URL

process.env.VITE_PUBLIC = VITE_DEV_SERVER_URL
  ? path.join(process.env.APP_ROOT, 'public')
  : RENDERER_DIST

// Disable GPU Acceleration for Windows 7
if (os.release().startsWith('6.1')) app.disableHardwareAcceleration();

// Set application name for Windows 10+ notifications
if (process.platform === 'win32') app.setAppUserModelId(app.getName());

// In development keep Chromium's profile inside the repository. Using the
// production profile (%APPDATA%\Shinkuro) means a stale SingletonLock or a
// profile directory without write access kills the new instance before any
// window is created, which surfaces only as "no window + cannot find process".
if (!app.isPackaged) {
  app.setPath('userData', path.join(process.env.APP_ROOT, '.dev-user-data'));
}

// The single-instance lock also lives in userData; skip it in development so a
// leftover dev process can never block the next `pnpm dev`.
if (app.isPackaged && !app.requestSingleInstanceLock()) {
  app.quit();
  process.exit(0);
}

export let win: BrowserWindow | null = null;
const preload = path.join(__dirname, '../preload/index.cjs');
const indexHtml = path.join(RENDERER_DIST, 'index.html');

async function createWindow() {
  win = new BrowserWindow({
    title: 'Shinkuro 保险柜',
    icon: path.join(process.env.VITE_PUBLIC, 'icon.ico'),
    autoHideMenuBar: true,
    width: 900,
    height: 650,
    minWidth: 900,
    minHeight: 650,
    webPreferences: {
      preload,
      devTools: false,
      // Warning: Enable nodeIntegration and disable contextIsolation is not secure in production
      // nodeIntegration: true,

      // Consider using contextBridge.exposeInMainWorld
      // Read more on https://www.electronjs.org/docs/latest/tutorial/context-isolation
      // contextIsolation: false,
    },
  })

  if (VITE_DEV_SERVER_URL) {
    win.loadURL(VITE_DEV_SERVER_URL)
    // Open devTool if the app is not packaged
    // win.webContents.openDevTools()
  } else {
    win.loadFile(indexHtml);
  }

  win.webContents.on('did-finish-load', () => {
    win?.webContents.send('main-process-message', new Date().toLocaleString());
    win?.webContents.send('main-process-message', app.getName())
  })

  win.webContents.setWindowOpenHandler(({ url }) => {
    if (url.startsWith('https:') || url.startsWith('http:')) shell.openExternal(url)
    return { action: 'deny' }
  })

  win.on('close', () => {
    lockVault(); // 关闭窗口即锁定保险柜并清除敏感信息
  });
}

function quitApp() {
  stopAutoLock();
  shutdownBackend();
  if (win) {
    win.destroy();
  }
  app.quit();
}

app.whenReady().then(()=>{
  const level = integrityLevel()
  console.log(`[shinkuro] 进程完整性级别: ${level}`)
  // GUI 子系统程序在 PowerShell 里不回显 console，落一行到 userData 方便排查
  try {
    const dir = app.getPath('userData')
    appendFileSync(
      path.join(dir, 'startup.log'),
      `${new Date().toISOString()} integrity=${level} execPath=${process.execPath}\r\n`,
      'utf8'
    )
  } catch {
    /* 日志失败不影响启动 */
  }
  if (isLowIntegrity()) {
    console.warn('[shinkuro] 低完整性环境：系统保存/打开对话框会拒绝桌面、文档等目录，请从普通 PowerShell 启动 pnpm dev')
  }
  registerAutoLock(lockVault);
  registerAutoLockIpc();
  registerVaultIpc();
  createWindow();
})

app.on('before-quit', () => {
  shutdownBackend();
})

app.on('window-all-closed', () => {
  win = null
  if (process.platform !== 'darwin') app.quit()
})

ipcMain.on("init", () => {
  init()
})

ipcMain.on("show-notification", (_, option: NotifyOption) => {
  showNotification(option);
})

ipcMain.handle('dialog-selectFile', async (_event, options) => {
  const result = await dialog.showOpenDialog({
    properties: ['openFile'],
    filters: options?.filters || [],
    defaultPath: options?.defaultPath || undefined,
  });
  if (!result.canceled && result.filePaths.length > 0) {
    return result.filePaths[0];
  }
  return null;
});

app.on('activate', () => {
  const allWindows = BrowserWindow.getAllWindows()
  if (allWindows.length) {
    allWindows[0].focus()
  } else {
    createWindow()
  }
})

ipcMain.handle('load-local-image', async (_event, filePath) => {
  return getRealImageData(filePath)
});

ipcMain.handle('get-version', _ => {
  return app.getVersion()
})

ipcMain.handle('get-app-name', _ => {
  return app.getName()
})

ipcMain.handle('get-env', () => ({
  integrity: integrityLevel(),
  lowIntegrity: isLowIntegrity(),
}))

ipcMain.handle('open-win', (_, arg) => {
  const childWindow = new BrowserWindow({
    webPreferences: {
      preload,
      nodeIntegration: true,
      contextIsolation: false,
    },
  })

  if (VITE_DEV_SERVER_URL) {
    childWindow.loadURL(`${VITE_DEV_SERVER_URL}#${arg}`)
  } else {
    childWindow.loadFile(indexHtml, { hash: arg })
  }
})

ipcMain.handle('get-config', _ => {
  return getConfig()
})

ipcMain.handle('edit-config', (_e, data: Partial<Config>) => {
  if (!data || typeof data !== 'object') {
    return { ok: false, error: 'invalid configuration' }
  }
  const current = getConfig()
  const theme = data.theme === 'dark' || data.theme === 'light' ? data.theme : current?.theme ?? 'light'
  const palette =
    data.palette === 'steel' || data.palette === 'rose' || data.palette === 'celadon'
      ? data.palette
      : current?.palette ?? 'steel'
  const rawIdle =
    typeof data.idleLockMinutes === 'number' ? data.idleLockMinutes : current?.idleLockMinutes
  const idleLockMinutes =
    typeof rawIdle === 'number' ? Math.min(720, Math.max(0, Math.round(rawIdle))) : undefined

  const result = writeConfig({
    theme,
    palette,
    ...(idleLockMinutes !== undefined ? { idleLockMinutes } : {}),
  })
  if (result.ok) {
    checkTheme()
  }
  return result
})

ipcMain.on("quit", _ => {
  quitApp();
})