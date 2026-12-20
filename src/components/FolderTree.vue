<script setup lang="ts">
import { computed, shallowReactive, watch } from 'vue'
import { listDirectory, ROOT_ID } from '../scripts/ipc/vault'
import { byName, errorText } from '../scripts/useDirectory'
import type { VaultNode, NodeId } from '../../type'
import GfIcon from './ui/GfIcon.vue'

const props = defineProps<{
  active: NodeId
  trail: VaultNode[]
  entries: VaultNode[]
  revision: number
  exclude?: NodeId[]
  target?: NodeId
}>()
const emit = defineEmits<{ select: [node: VaultNode] }>()
const root: VaultNode = { id: ROOT_ID, name: '根目录', parent: '0', type: 'directory', size: 0, mtime: 0 }
const expanded = shallowReactive(new Set([ROOT_ID]))
const cache = shallowReactive(new Map<NodeId, VaultNode[]>())
const errors = shallowReactive(new Map<NodeId, string>())
const pending = shallowReactive(new Set<NodeId>())
let version = 0
const folders = (items: VaultNode[]) => items.filter(e => e.type === 'directory').sort(byName)

async function expand(id: NodeId) {
  expanded.add(id)
  if (cache.has(id) || pending.has(id)) return
  const stamp = version
  pending.add(id)
  errors.delete(id)
  try {
    const list = await listDirectory(id)
    if (stamp === version) cache.set(id, folders(list.entries))
  } catch (err) {
    if (stamp === version) errors.set(id, errorText(err))
  } finally {
    if (stamp === version) pending.delete(id)
  }
}

watch([() => props.trail, () => props.entries, () => props.revision], ([,, revision], previous) => {
  if (revision !== previous[2]) {
    version++
    cache.clear()
    pending.clear()
    errors.clear()
    expanded.clear()
  }
  const current = props.trail.at(-1)
  if (!current) return
  cache.set(current.id, folders(props.entries))
  for (const dir of props.trail) void expand(dir.id)
}, { immediate: true })

const lines = computed(() => {
  const result: { node: VaultNode; level: number; disabled: boolean }[] = []
  function walk(node: VaultNode, level: number) {
    const disabled = !!props.exclude?.includes(node.id)
    result.push({ node, level, disabled })
    if (!disabled && expanded.has(node.id)) {
      for (const child of cache.get(node.id) ?? []) walk(child, level + 1)
    }
  }
  walk(root, 0)
  return result
})
function choose(node: VaultNode) {
  void expand(node.id)
  emit('select', node)
}
</script>

<template>
  <nav class="tree" aria-label="文件夹">
    <template v-for="{ node, level, disabled } in lines" :key="node.id">
      <div class="branch" :class="{ active: active === node.id, over: target === node.id }"
        :data-folder="node.id" :style="{ paddingLeft: Math.min(level, 6) * 13 + 2 + 'px' }">
        <button class="twist" :aria-expanded="expanded.has(node.id)"
          :aria-label="(expanded.has(node.id) ? '折叠' : '展开') + node.name"
          :disabled="disabled || !cache.get(node.id)?.length && cache.has(node.id)"
          @click="expanded.has(node.id) ? expanded.delete(node.id) : expand(node.id)">
          <GfIcon name="chevron" :size="13" />
        </button>
        <button class="folder" :disabled="disabled" :title="node.name" :aria-current="active === node.id"
          @click="choose(node)">
          <GfIcon :name="node.id === ROOT_ID ? 'shield' : 'folder'" :size="17" />
          <span>{{ node.name }}</span>
        </button>
      </div>
      <button v-if="errors.has(node.id)" class="retry" :title="errors.get(node.id)" @click="expand(node.id)">加载失败，重试</button>
    </template>
  </nav>
</template>

<style scoped>
.tree { min-height: 0; overflow: auto; font-size: 13px; }
.branch, button { display: flex; align-items: center; color: var(--ink-2); }
.branch { height: 33px; border-radius: var(--r-1); padding-right: 6px; }
.branch:hover { background: var(--raised); }
.active, .over { background: color-mix(in srgb, var(--brass) 14%, transparent); box-shadow: inset 2px 0 var(--brass); }
.over { outline: 1px solid var(--brass); outline-offset: -1px; }
button { height: 100%; padding: 0; font: inherit; border: 0; background: none; cursor: pointer; }
button:focus-visible { outline: 1px solid var(--brass); outline-offset: -1px; }
button:disabled { opacity: .5; cursor: default; }
.twist { flex: none; width: 20px; justify-content: center; }
.twist:disabled { opacity: 0; }
.twist[aria-expanded=true] svg { transform: rotate(90deg); }
.folder { gap: 7px; min-width: 0; flex: 1; }
.folder svg { flex: none; }
.folder span { white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
.active .folder { font-weight: 600; color: var(--brass); }
.retry { height: 30px; color: var(--stamp); }
</style>
