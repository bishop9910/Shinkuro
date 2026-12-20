<script setup lang="ts">
import { computed, nextTick, shallowRef, useTemplateRef, watch } from 'vue'
import type { NodeStat, VaultNode } from '../../type'
import { nodePath, nodeStat, ROOT_ID } from '../scripts/ipc/vault'
import { errorText } from '../scripts/useDirectory'
import { formatSize, formatTime } from '../scripts/file-format'
import GfDialog from './ui/GfDialog.vue'
import FolderTree from './FolderTree.vue'

export type Operation = 'new' | 'rename' | 'move' | 'delete' | 'info'
const action = defineModel<Operation | null>({ required: true })
const props = defineProps<{
  items: VaultNode[]
  trail: VaultNode[]
  entries: VaultNode[]
  revision: number
  busy: boolean
  error: string
}>()
const emit = defineEmits<{ submit: [action: Operation, value: string] }>()
const titles = { new: '新建文件夹', rename: '重命名', move: '移动到', delete: '确认删除', info: '属性' }
const input = useTemplateRef('field')
const value = shallowRef('')
const detail = shallowRef<NodeStat>()
const location = shallowRef('')
const problem = shallowRef('')
const title = computed(() => action.value ? titles[action.value] : '')
const open = computed({
  get: () => !!action.value,
  set: visible => { if (!props.busy && !visible) action.value = null },
})
const blocked = computed(() => props.busy || (action.value !== 'delete' && !value.value.trim()))
watch(action, async (kind, _, cleanup) => {
  let stale = false
  cleanup(() => { stale = true })
  detail.value = undefined
  problem.value = location.value = ''
  value.value = kind === 'rename' ? props.items[0].name : kind === 'move' ? ROOT_ID : ''
  if (kind === 'info') {
    const id = props.items[0].id
    try {
      const [stat, path] = await Promise.all([nodeStat(id), nodePath(id)])
      if (stale) return
      detail.value = stat
      location.value = path.slice(0, -1).map(e => e.name || '根目录').join(' / ')
    } catch (err) {
      if (!stale) problem.value = errorText(err)
    }
  } else if (kind === 'rename') {
    await nextTick()
    const dot = value.value.lastIndexOf('.')
    input.value?.setSelectionRange(0, props.items[0].type === 'file' && dot > 0 ? dot : value.value.length)
  }
})
function submit() {
  if (!blocked.value && action.value) emit('submit', action.value, value.value)
}
</script>

<template>
  <GfDialog v-model="open" :title="title" :dismissible="!busy">
    <form v-if="action === 'new' || action === 'rename'" @submit.prevent="submit">
      <label class="field">
        <span class="field__label">{{ action === 'new' ? '文件夹名称' : '新名称' }}</span>
        <input ref="field" v-model="value" class="input" autocomplete="off" data-autofocus maxlength="255" />
      </label>
    </form>
    <template v-else-if="action === 'delete'">
      <p>确定删除<strong>{{ items.length === 1 ? '「' + items[0].name + '」' : '选中的 ' + items.length + ' 项' }}</strong>吗？</p>
      <p class="danger">{{ items.some(e => e.type === 'directory') ? '文件夹内的全部内容也将删除。' : '' }}删除后无法恢复。</p>
    </template>
    <template v-else-if="action === 'move'">
      <p>将 {{ items.length }} 项移至所选文件夹</p>
      <FolderTree class="destination" :active="value" :exclude="items.map(e => e.id)" :trail="trail"
        :entries="entries" :revision="revision" @select="value = $event.id" />
    </template>
    <template v-else-if="action === 'info'">
      <dl v-if="detail">
        <dt>名称</dt><dd>{{ detail.name }}</dd>
        <dt>位置</dt><dd>{{ location }}</dd>
        <dt>类型</dt><dd>{{ detail.type === 'directory' ? '文件夹' : '文件' }}</dd>
        <dt>大小</dt><dd>{{ formatSize(detail.total_size) }}</dd>
        <template v-if="detail.type === 'directory'"><dt>包含</dt><dd>{{ detail.descendants }} 项</dd></template>
        <dt>修改时间</dt><dd>{{ formatTime(detail.mtime) }}</dd>
      </dl>
      <p v-else-if="!problem">正在读取…</p>
    </template>
    <p v-if="error || problem" class="field__error" role="alert">{{ error || problem }}</p>
    <template #footer>
      <button class="btn btn--ghost" :disabled="busy" @click="open = false">{{ action === 'info' ? '关闭' : '取消' }}</button>
      <button v-if="action !== 'info'" class="btn" :class="action === 'delete' ? 'btn--danger' : 'btn--primary'"
        :disabled="blocked" @click="submit">
        {{ busy ? '处理中…' : action === 'new' ? '创建' : action === 'move' ? '移动' : action === 'delete' ? '删除' : '保存' }}
      </button>
    </template>
  </GfDialog>
</template>

<style scoped>
.destination { height: 240px; margin-top:12px; background:var(--room); padding:6px; }
p, dl { font-size:13px; overflow-wrap:anywhere; }
dl { display:grid; grid-template-columns:80px 1fr; gap:12px; }
dt { color:var(--ink-2); }
.danger, .field__error { color:var(--stamp); margin-top:10px; }
</style>
