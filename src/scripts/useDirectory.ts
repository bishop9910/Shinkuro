import { computed, onScopeDispose, shallowRef, watch } from 'vue'
import type { NodeId, SearchHit, VaultNode } from '../../type'
import { listDirectory, nodePath, searchNodes, ROOT_ID } from './ipc/vault'
import { notify } from './toast'

export type Entry = VaultNode & Partial<Pick<SearchHit, 'path'>>
export function errorText(err: unknown) {
  return err instanceof Error ? err.message : String(err)
}
const collator = new Intl.Collator('zh-CN', { numeric: true })
export function byName(a: VaultNode, b: VaultNode) {
  return collator.compare(a.name, b.name)
}
export function useDirectory() {
  const trail = shallowRef<VaultNode[]>([])
  const current = computed(() => trail.value.at(-1)?.id ?? ROOT_ID)
  const entries = shallowRef<VaultNode[]>([])
  const physicalBytes = shallowRef(0)
  const freeBytes = shallowRef(0)
  const loading = shallowRef(true)
  const failure = shallowRef('')
  const revision = shallowRef(0)
  const search = shallowRef('')
  const query = computed(() => search.value.trim().toLowerCase())
  const global = shallowRef(false)
  const hits = shallowRef<SearchHit[]>([])
  const searching = shallowRef(false)
  const searchError = shallowRef('')
  const selected = shallowRef(new Set<NodeId>())
  const sort = shallowRef<'name' | 'mtime' | 'size'>('name')
  const ascending = shallowRef(true)
  let epoch = 0
  let disposed = false

  const rows = computed<Entry[]>(() => {
    const q = query.value
    const items = q && global.value ? hits.value :
      q ? entries.value.filter(e => e.name.toLowerCase().includes(q)) : entries.value
    const key = sort.value
    const dir = ascending.value ? 1 : -1
    return [...items].sort((a, b) => {
      if (a.type !== b.type) return a.type === 'directory' ? -1 : 1
      const cmp = key === 'name' ? byName(a, b) : a[key] - b[key]
      return dir * cmp || byName(a, b)
    })
  })
  const selection = computed(() => rows.value.filter(e => selected.value.has(e.id)))

  function clear() {
    selected.value = new Set()
  }

  async function navigate(id: NodeId, refresh = false) {
    const ticket = ++epoch
    loading.value = true
    failure.value = ''
    try {
      const [list, path] = await Promise.all([listDirectory(id), nodePath(id)])
      if (ticket !== epoch) return
      clear()
      if (!refresh) search.value = ''
      trail.value = path
      entries.value = list.entries
      freeBytes.value = list.free_bytes
      physicalBytes.value = list.physical_size
      if (refresh) revision.value++
    } catch (err) {
      if (ticket !== epoch) return
      if (id !== ROOT_ID && refresh) return void await navigate(ROOT_ID)
      if (refresh || !trail.value.length) failure.value = errorText(err)
      else notify('error', errorText(err))
    } finally {
      if (ticket === epoch) loading.value = false
    }
  }

  watch([query, global, revision], ([q, all], _, cleanup) => {
    clear()
    hits.value = []
    searchError.value = ''
    searching.value = !!q && all
    if (!searching.value || disposed) return
    let stale = false
    const timer = window.setTimeout(async () => {
      try {
        const result = await searchNodes({ parent: ROOT_ID, query: q, recursive: true })
        if (!stale) hits.value = result
      } catch (err) {
        if (!stale) searchError.value = errorText(err)
      } finally {
        if (!stale) searching.value = false
      }
    }, 220)
    cleanup(() => { stale = true; clearTimeout(timer) })
  })

  function reset() {
    disposed = true
    epoch++
    clear()
    trail.value = []
    entries.value = []
    hits.value = []
    search.value = ''
  }
  onScopeDispose(reset)
  return { current, trail, entries, physicalBytes, freeBytes, loading, failure, revision,
    search, query, global, searching, searchError, rows, sort, ascending, selected, selection,
    clear, navigate, reset, refresh: () => navigate(current.value, true) }
}
