import type {
  AddFilesResult, OpenFileResult, OpenState, VaultList, NodeId, VaultNode, VaultDirectory,
  NodeStat, ImportResult, ExportResult, SearchHit, NodeQuery, IndexStats,
} from '../../../type'

export class VaultError extends Error {
  code: string
  constructor(code: string, message: string) {
    super(message)
    this.code = code
  }
}

type RpcResult<T> = { ok: true; result: T }
type RpcFailure = { ok: false; error: { code: string; message: string } }

async function call<T>(channel: string, ...args: unknown[]): Promise<T> {
  const res = (await window.ipcRenderer.invoke(channel, ...args)) as RpcResult<T> | RpcFailure | null
  if (!res || (res as RpcFailure).ok === false) {
    const err = (res as RpcFailure)?.error
    throw new VaultError(err?.code ?? 'INTERNAL', err?.message ?? '未知错误')
  }
  return (res as RpcResult<T>).result
}

export function isOpen(): Promise<OpenState> {
  return call('vault:isOpen')
}

export function pickSave(): Promise<string | null> {
  return call('vault:pickSave')
}

export function pickOpen(): Promise<string | null> {
  return call('vault:pickOpen')
}

export function createVault(path: string, password: string): Promise<{ open: boolean; path: string }> {
  return call('vault:create', { path, password })
}

export function openVault(path: string, password: string): Promise<{ open: boolean; path: string }> {
  return call('vault:open', { path, password })
}

export function lockVault(): Promise<OpenState> {
  return call('vault:lock')
}

export const ROOT_ID: NodeId = '1'
export const listDirectory = (parent = ROOT_ID) => call<VaultDirectory>('vault:listDirectory', parent)
export const nodeStat = (id: NodeId) => call<NodeStat>('vault:nodeStat', id)
export const nodePath = (id: NodeId) => call<VaultNode[]>('vault:nodePath', id)
export const indexStats = () => call<IndexStats>('vault:indexStats')
export const searchNodes = (query: NodeQuery) => call<SearchHit[]>('vault:searchNodes', query)
export const mkdir = (parent: NodeId, name: string) => call<VaultNode>('vault:mkdir', { parent, name })
export const renameNode = (id: NodeId, name: string) => call<VaultNode>('vault:renameNode', { id, name })
export const moveNode = (id: NodeId, parent: NodeId) => call<VaultNode>('vault:moveNode', { id, parent })
export const moveNodes = (ids: NodeId[], parent: NodeId) =>
  call<VaultNode[]>('vault:moveNodes', { ids, parent })
export const deleteNodes = (ids: NodeId[], recursive = false) =>
  call<{ deleted: number; freed: number }>('vault:deleteNodes', { ids, recursive })
export const importPaths = (parent: NodeId, paths: string[]) =>
  call<ImportResult>('vault:importPaths', { parent, paths })
export const pickImport = (parent: NodeId, directory = false) =>
  call<ImportResult | null>('vault:pickImport', { parent, directory })
export const exportNodes = (ids: NodeId[]) => call<ExportResult | null>('vault:exportNodes', ids)
export const openNode = (id: NodeId) => call<OpenFileResult>('vault:openNode', id)
export const saveNode = (id: NodeId) =>
  call<{ path: string; name: string; size: number } | null>('vault:saveNode', id)

export function listFiles(): Promise<VaultList> {
  return call('vault:list')
}

export function addFiles(): Promise<AddFilesResult> {
  return call('vault:addFile')
}

export function addPaths(paths: string[]): Promise<AddFilesResult> {
  return call('vault:addPaths', paths)
}

export function extractMany(names: string[]): Promise<{
  canceled: boolean
  dir: string
  extracted: string[]
  errors: string[]
}> {
  return call('vault:extractMany', names)
}

export function deleteMany(names: string[]): Promise<{ deleted: string[]; errors: string[] }> {
  return call('vault:deleteMany', names)
}

export function openFile(name: string): Promise<OpenFileResult> {
  return call('vault:openFile', name)
}

export function deleteFile(name: string): Promise<{ ok: boolean }> {
  return call('vault:delete', name)
}

export function compactVault(): Promise<{ before: number; after: number; freed: number }> {
  return call('vault:compact')
}

export function extractTo(
  name: string
): Promise<{ canceled: boolean; path?: string; name?: string; size?: number }> {
  return call('vault:extractTo', name)
}

export function changePassword(oldPassword: string, newPassword: string): Promise<{ ok: boolean }> {
  return call('vault:changePassword', { oldPassword, newPassword })
}
