// Bridges Electron main <-> the C++ vault backend over newline-delimited JSON-RPC.
import { spawn, type ChildProcessWithoutNullStreams } from 'node:child_process'
import path from 'node:path'
import fs from 'node:fs'
import { app, BrowserWindow, dialog, ipcMain, shell } from 'electron'
import { vaultClosed, vaultOpened } from './autolock'

import type {
  VaultEntry, VaultList, OpenState, NodeId, VaultNode, VaultDirectory, NodeStat,
  ImportResult, ExportResult, SearchHit, NodeQuery, IndexStats,
} from '../../type'
export type { VaultEntry, VaultList, OpenState } from '../../type'

export class VaultBackendError extends Error {
  code: string
  constructor(code: string, message: string) {
    super(message)
    this.code = code
  }
}

type Pending = { resolve: (v: unknown) => void; reject: (e: Error) => void }

let proc: ChildProcessWithoutNullStreams | null = null
let nextId = 1
const pending = new Map<number, Pending>()
let stdoutBuf = ''
let stderrBuf = ''
let shuttingDown = false
let activePath = ''

function backendBinary(): string {
  const exe = process.platform === 'win32' ? 'vault_backend.exe' : 'vault_backend'
  if (process.env.VAULT_BACKEND_PATH) return process.env.VAULT_BACKEND_PATH
  const root = process.env.APP_ROOT ?? process.cwd()
  const candidates = [
    path.join(root, 'cpp_backend', 'build', exe),
    ...(app.isPackaged ? [path.join(process.resourcesPath, 'vault_backend', exe)] : []),
  ]
  return candidates.find((p) => fs.existsSync(p)) ?? candidates[0]
}

function failAll(err: Error) {
  for (const p of pending.values()) p.reject(err)
  pending.clear()
}

function ensureBackend(): ChildProcessWithoutNullStreams {
  if (shuttingDown) throw new Error('保险柜后端正在关闭')
  if (proc && proc.exitCode === null) return proc
  const bin = backendBinary()
  if (!fs.existsSync(bin)) {
    throw new Error(`未找到保险柜后端程序：${bin}\n请先在 cpp_backend 目录运行 build.bat 编译。`)
  }
  proc = spawn(bin, [], {
    stdio: ['pipe', 'pipe', 'pipe'],
    windowsHide: true,
    // The backend picks the first usable temp root itself: %TEMP%\shinkuro-vault,
    // then %LOCALAPPDATA%\Shinkuro\vault-temp, then a folder next to the vault.
    // SHINKURO_TEMP_DIR (if the user sets it) still overrides everything.
    env: process.env,
  })
  stdoutBuf = ''
  stderrBuf = ''
  proc.stdout.setEncoding('utf8')
  proc.stdout.on('data', (chunk: string) => {
    stdoutBuf += chunk
    let idx: number
    while ((idx = stdoutBuf.indexOf('\n')) >= 0) {
      const line = stdoutBuf.slice(0, idx).trim()
      stdoutBuf = stdoutBuf.slice(idx + 1)
      if (!line) continue
      try {
        const msg = JSON.parse(line)
        // Progress notifications share the in-flight request id but carry no
        // ok/result: forward them to the renderer instead of resolving pending.
        if (msg.progress) {
          const payload = {
            id: msg.id,
            phase: msg.progress.phase,
            done: msg.progress.done,
            total: msg.progress.total,
          }
          for (const w of BrowserWindow.getAllWindows()) {
            w.webContents.send('vault:progress', payload)
          }
          continue
        }
        const p = pending.get(msg.id)
        if (p) {
          pending.delete(msg.id)
          if (msg.ok) p.resolve(msg.result)
          else
            p.reject(
              new VaultBackendError(msg.error?.code ?? 'INTERNAL', msg.error?.message ?? '后端错误')
            )
        }
      } catch {
        /* ignore malformed line */
      }
    }
  })
  proc.stderr.setEncoding('utf8')
  proc.stderr.on('data', (c: string) => {
    stderrBuf = (stderrBuf + c).slice(-4096)
  })
  // Swallow EPIPE: if the backend exits before we finish writing (e.g. during quit),
  // the write error must not crash the main process.
  proc.stdin.on('error', () => {
    /* ignore */
  })
  proc.on('error', (e) => {
    failAll(new Error(`无法启动保险柜后端：${e.message}`))
    proc = null
  })
  proc.on('exit', (code) => {
    activePath = ''
    proc = null
    if (pending.size) {
      failAll(
        new Error(`保险柜后端异常退出（code=${code}）${stderrBuf.trim() ? '：' + stderrBuf.trim() : ''}`)
      )
    }
  })
  return proc
}

function request<T = unknown>(method: string, params: Record<string, unknown> = {}): Promise<T> {
  const p = ensureBackend()
  const id = nextId++
  return new Promise<T>((resolve, reject) => {
    pending.set(id, { resolve: resolve as (v: unknown) => void, reject })
    p.stdin.write(JSON.stringify({ id, method, params }) + '\n', (err) => {
      if (err) {
        pending.delete(id)
        reject(err)
      }
    })
  })
}

function ok<T>(result: T) {
  return { ok: true, result }
}
function fail(e: unknown) {
  if (e instanceof VaultBackendError) return { ok: false, error: { code: e.code, message: e.message } }
  return { ok: false, error: { code: 'INTERNAL', message: e instanceof Error ? e.message : String(e) } }
}

function nodeHandler<T>(channel: string, handler: (arg: T) => Promise<unknown>) {
  ipcMain.handle('vault:' + channel, async (_event, arg: T) => {
    try {
      return ok(await handler(arg))
    } catch (e) {
      return fail(e)
    }
  })
}

export function registerVaultIpc() {
  nodeHandler<NodeId>('listDirectory', parent => request<VaultDirectory>('list', { parent }))
  nodeHandler<NodeId>('nodeStat', id => request<NodeStat>('stat', { id }))
  nodeHandler<NodeId>('nodePath', id => request<VaultNode[]>('get_path', { id }))
  nodeHandler('indexStats', () => request<IndexStats>('index_stats'))
  nodeHandler<NodeQuery>('searchNodes', ({ parent, query, recursive }) =>
    request<SearchHit[]>('search', { parent, query, recursive }))
  nodeHandler<{ parent: NodeId; name: string }>('mkdir', ({ parent, name }) =>
    request<VaultNode>('mkdir', { parent, name }))
  nodeHandler<{ id: NodeId; name: string }>('renameNode', ({ id, name }) =>
    request<VaultNode>('rename', { id, name }))
  nodeHandler<{ id: NodeId; parent: NodeId }>('moveNode', ({ id, parent }) =>
    request<VaultNode>('move', { id, parent }))
  nodeHandler<{ ids: NodeId[]; parent: NodeId }>('moveNodes', ({ ids, parent }) =>
    request<VaultNode[]>('move', { ids, parent }))
  nodeHandler<{ ids: NodeId[]; recursive: boolean }>('deleteNodes', ({ ids, recursive }) =>
    request('delete', { ids, recursive }))
  nodeHandler<{ parent: NodeId; paths: string[] }>('importPaths', ({ parent, paths }) =>
    request<ImportResult>('import_paths', { parent, paths }))
  nodeHandler<{ parent: NodeId; directory: boolean }>('pickImport', async ({ parent, directory }) => {
    const r = await dialog.showOpenDialog({
      properties: [directory ? 'openDirectory' : 'openFile', 'multiSelections'],
    })
    if (r.canceled || !r.filePaths.length) return null
    return request<ImportResult>('import_paths', { parent, paths: r.filePaths })
  })
  nodeHandler<NodeId[]>('exportNodes', async ids => {
    const r = await dialog.showOpenDialog({ properties: ['openDirectory', 'createDirectory'] })
    if (r.canceled || !r.filePaths.length) return null
    return request<ExportResult>('export_nodes', { ids, dest: r.filePaths[0] })
  })
  nodeHandler<NodeId>('openNode', async id => {
    const file = await request<{ path: string; name: string; size: number }>('extract', { id })
    const error = await shell.openPath(file.path)
    return { ...file, opened: !error, openError: error || null }
  })
  nodeHandler<NodeId>('saveNode', async id => {
    const file = await request<NodeStat>('stat', { id })
    const r = await dialog.showSaveDialog({ defaultPath: path.basename(file.name) })
    if (r.canceled || !r.filePath) return null
    return request('extract_to', { id, dest: r.filePath })
  })

  ipcMain.handle('vault:isOpen', async () => {
    try {
      const state = await request<OpenState>('is_open')
      return ok(state.open ? { ...state, path: activePath } : state)
    } catch (e) {
      return fail(e)
    }
  })

  ipcMain.handle('vault:pickSave', async () => {
    try {
      const r = await dialog.showSaveDialog({
        title: '新建保险柜',
        defaultPath: '我的保险柜.vault',
        filters: [{ name: '保险柜文件', extensions: ['vault'] }],
      })
      return ok(r.canceled || !r.filePath ? null : r.filePath)
    } catch (e) {
      return fail(e)
    }
  })

  ipcMain.handle('vault:pickOpen', async () => {
    try {
      const r = await dialog.showOpenDialog({
        title: '打开保险柜',
        properties: ['openFile'],
        filters: [{ name: '保险柜文件', extensions: ['vault'] }],
      })
      return ok(r.canceled || !r.filePaths.length ? null : r.filePaths[0])
    } catch (e) {
      return fail(e)
    }
  })

  ipcMain.handle('vault:create', async (_e, arg: { path: string; password: string }) => {
    try {
      const result = await request('create', arg)
      activePath = arg.path
      vaultOpened()
      return ok(result)
    } catch (e) {
      return fail(e)
    }
  })

  ipcMain.handle('vault:open', async (_e, arg: { path: string; password: string }) => {
    try {
      const result = await request('open', arg)
      activePath = arg.path
      vaultOpened()
      return ok(result)
    } catch (e) {
      return fail(e)
    }
  })

  ipcMain.handle('vault:lock', async () => {
    try {
      await lockVault()
      return ok({ open: false })
    } catch (e) {
      return fail(e)
    }
  })

  ipcMain.handle('vault:list', async () => {
    try {
      return ok(await request<VaultList>('list'))
    } catch (e) {
      return fail(e)
    }
  })

  ipcMain.handle('vault:addFile', async () => {
    const r = await dialog.showOpenDialog({
      title: '选择要加入保险柜的文件',
      properties: ['openFile', 'multiSelections'],
    })
    if (r.canceled || !r.filePaths.length) return ok({ added: [] as VaultEntry[], errors: [] as string[] })
    return ok(await addFromPaths(r.filePaths))
  })

  // Files dropped onto the window arrive as paths (webUtils.getPathForFile).
  ipcMain.handle('vault:addPaths', async (_e, paths: unknown) => {
    return ok(await addFromPaths(stringList(paths)))
  })

  // Extract many entries into one directory chosen once by the user.
  ipcMain.handle('vault:extractMany', async (_e, names: unknown) => {
    const list = stringList(names)
    const r = await dialog.showOpenDialog({
      title: '提取所选文件到',
      properties: ['openDirectory', 'createDirectory'],
    })
    if (r.canceled || !r.filePaths.length) return ok({ canceled: true, dir: '', extracted: [], errors: [] })
    const dir = r.filePaths[0]
    const extracted: string[] = []
    const errors: string[] = []
    for (const name of list) {
      try {
        await request('extract_to', { name, dest: path.join(dir, name) })
        extracted.push(name)
      } catch (e) {
        errors.push(`${name}：${e instanceof Error ? e.message : String(e)}`)
      }
    }
    return ok({ canceled: false, dir, extracted, errors })
  })

  ipcMain.handle('vault:deleteMany', async (_e, names: unknown) => {
    const deleted: string[] = []
    const errors: string[] = []
    for (const name of stringList(names)) {
      try {
        await request('delete', { name })
        deleted.push(name)
      } catch (e) {
        errors.push(`${name}：${e instanceof Error ? e.message : String(e)}`)
      }
    }
    return ok({ deleted, errors })
  })

  ipcMain.handle('vault:openFile', async (_e, name: string) => {
    try {
      const r = await request<{ path: string; name: string; size: number }>('extract', { name })
      const openError = await shell.openPath(r.path)
      return ok({ ...r, opened: openError === '', openError: openError || null })
    } catch (e) {
      return fail(e)
    }
  })

  ipcMain.handle('vault:delete', async (_e, name: string) => {
    try {
      return ok(await request('delete', { name }))
    } catch (e) {
      return fail(e)
    }
  })

  ipcMain.handle('vault:compact', async () => {
    try {
      return ok(await request<{ before: number; after: number; freed: number }>('compact'))
    } catch (e) {
      return fail(e)
    }
  })

  ipcMain.handle('vault:extractTo', async (_e, name: string) => {
    try {
      const r = await dialog.showSaveDialog({
        title: '提取文件',
        defaultPath: name,
      })
      if (r.canceled || !r.filePath) return ok({ canceled: true })
      const res = await request<{ path: string; name: string; size: number }>('extract_to', {
        name,
        dest: r.filePath,
      })
      return ok({ canceled: false, ...res })
    } catch (e) {
      return fail(e)
    }
  })

  ipcMain.handle(
    'vault:changePassword',
    async (_e, arg: { oldPassword: string; newPassword: string }) => {
      try {
        return ok(
          await request('change_password', {
            old_password: arg.oldPassword,
            new_password: arg.newPassword,
          })
        )
      } catch (e) {
        return fail(e)
      }
    }
  )
}

// Wipe keys + temp files while the app is still alive (called on lock & window close).
export async function lockVault() {
  if (proc && proc.exitCode === null) {
    try {
      await request('lock')
    } catch {
      /* best effort */
    }
  }
  activePath = ''
  vaultClosed()
}

function stringList(value: unknown): string[] {
  return Array.isArray(value) ? value.filter((v): v is string => typeof v === 'string') : []
}

async function addFromPaths(paths: string[]): Promise<{ added: VaultEntry[]; errors: string[] }> {
  const added: VaultEntry[] = []
  const errors: string[] = []
  for (const src of paths) {
    try {
      added.push(await request<VaultEntry>('add', { src }))
    } catch (e) {
      errors.push(`${path.basename(src)}：${e instanceof Error ? e.message : String(e)}`)
    }
  }
  return { added, errors }
}

// Final teardown on quit: ask the backend to lock/wipe, then kill it.
// Idempotent: quitApp() and the before-quit hook may both call this.
export function shutdownBackend() {
  if (shuttingDown) return
  shuttingDown = true
  if (proc && proc.exitCode === null) {
    const p = proc
    try {
      p.stdin.write(JSON.stringify({ id: nextId++, method: 'shutdown', params: {} }) + '\n')
    } catch {
      /* ignore */
    }
    const t = setTimeout(() => {
      try {
        p.kill()
      } catch {
        /* ignore */
      }
    }, 800)
    if (typeof t.unref === 'function') t.unref()
  }
}
