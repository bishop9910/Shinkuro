// Locks the vault after a period without user activity.
//
// The timer lives in the main process so the vault cannot stay open because the
// renderer was reloaded or the window lost focus. Activity is reported by the
// renderer (pointer/keyboard/wheel) and only counts while a vault is open.
import { BrowserWindow, ipcMain } from 'electron'
import { getIdleLockMinutes } from './config'

const TICK_MS = 10_000

let lockFn: (() => Promise<void>) | null = null
let open = false
let lastActivity = 0
let timer: ReturnType<typeof setInterval> | null = null

/** Wire the idle timer to the function that actually locks the backend. */
export function registerAutoLock(lock: () => Promise<void>): void {
  lockFn = lock
}

export function registerAutoLockIpc(): void {
  ipcMain.on('vault:activity', () => {
    if (open) lastActivity = Date.now()
  })
}

export function vaultOpened(): void {
  open = true
  lastActivity = Date.now()
  if (!timer) {
    timer = setInterval(() => void tick(), TICK_MS)
    timer.unref?.()
  }
}

export function vaultClosed(): void {
  open = false
  if (timer) {
    clearInterval(timer)
    timer = null
  }
}

export function stopAutoLock(): void {
  vaultClosed()
}

async function tick(): Promise<void> {
  if (!open || !lockFn) return
  const minutes = getIdleLockMinutes()
  if (minutes <= 0) return
  if (Date.now() - lastActivity < minutes * 60_000) return

  open = false
  try {
    await lockFn()
  } catch {
    /* locking is best effort; the backend may already be gone */
  }
  for (const win of BrowserWindow.getAllWindows()) {
    win.webContents.send('vault:auto-locked')
  }
  vaultClosed()
}
