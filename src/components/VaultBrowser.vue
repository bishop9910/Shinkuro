<script setup lang="ts">
import { computed, nextTick, onBeforeUnmount, onMounted, reactive, ref, shallowRef, useTemplateRef, watch } from 'vue'
import GfDialog from './ui/GfDialog.vue'
import GfIcon from './ui/GfIcon.vue'
import SettingsDialog from './SettingsDialog.vue'
import FolderTree from './FolderTree.vue'
import VaultRows from './VaultRows.vue'
import VaultActions, { type Operation } from './VaultActions.vue'
import { notify, toasts } from '../scripts/toast'
import { formatSize } from '../scripts/file-format'
import { useDirectory, errorText, type Entry } from '../scripts/useDirectory'
import * as api from '../scripts/ipc/vault'
import type { Config } from '../../type'

const props = defineProps<{ path: string; config: Config }>()
const emit = defineEmits<{
  locked: []
  config: [value: Config]
}>()

interface Progress {
  phase: string
  done: number
  total: number
}


const { current, trail, entries, physicalBytes, freeBytes, loading, failure, revision, search,
  query, global, searching, searchError, rows, sort, ascending, selected, selection, clear,
  navigate, refresh, reset } = useDirectory()
const searchInput = useTemplateRef('searchInput')
const crumbs = useTemplateRef('crumbs')
const progress = shallowRef<Progress | null>(null)
const settingsOpen = ref(false)
const busy = shallowRef(false)
const closed = shallowRef(false)
const action = shallowRef<Operation | null>(null)
const items = shallowRef<Entry[]>([])
const error = shallowRef('')
const cut = shallowRef<string[]>([])
const target = shallowRef<string>()
const menu = shallowRef<{ left: number; top: number; blank: boolean }>()
const popup = useTemplateRef('popup')
const blocked = computed(() => busy.value || loading.value || closed.value)
const counts = computed(() => rows.value.filter(e => e.type === 'directory').length)
const idleMinutes = computed(() => props.config.idleLockMinutes ?? 20)
let lastPing = 0
let dragIds: string[] = []

const passwordOpen = ref(false)
const pwdForm = reactive({ old: '', fresh: '', confirm: '' })
const pwdError = ref('')
const pwdBusy = ref(false)

const displayPath = computed(() => props.path)
const vaultName = computed(() => {
  const full = displayPath.value
  if (!full) return '已打开的保险柜'
  return full.split(/[\\/]/).pop() || full
})
const liveBytes = computed(() => Math.max(0, physicalBytes.value - freeBytes.value))
const usedPercent = computed(() =>
  physicalBytes.value > 0 ? (liveBytes.value / physicalBytes.value) * 100 : 0,
)
const freePercent = computed(() =>
  physicalBytes.value > 0 ? (freeBytes.value / physicalBytes.value) * 100 : 0,
)

const PHASE_LABEL: Record<string, string> = {
  encrypt: '正在加密',
  compact: '正在整理',
  reencrypt: '正在重新加密',
}

const progressLabel = computed(() =>
  progress.value ? (PHASE_LABEL[progress.value.phase] ?? '处理中') : '',
)
const progressPercent = computed(() => {
  const p = progress.value
  if (!p || p.total <= 0) return 0
  return Math.min(100, Math.round((p.done / p.total) * 100))
})


watch(trail, async () => {
  await nextTick()
  if (crumbs.value) crumbs.value.scrollLeft = crumbs.value.scrollWidth
})
watch([search, global, action], () => { menu.value = undefined })
watch(passwordOpen, open => {
  if (!open) Object.assign(pwdForm, { old: '', fresh: '', confirm: '' })
})
function go(id: string) {
  if (!busy.value && !closed.value) void navigate(id)
}
function up() {
  const parent = trail.value.at(-2)
  if (parent) go(parent.id)
}
async function run(job: () => Promise<void>) {
  if (blocked.value) return
  busy.value = true
  error.value = ''
  try {
    await job()
  } catch (err) {
    if (closed.value) return
    if (err instanceof api.VaultError && err.code === 'NOT_OPEN') finish()
    else if (action.value) error.value = errorText(err)
    else notify('error', errorText(err))
  } finally {
    busy.value = false
    progress.value = null
  }
}
function show(kind: Operation) {
  if (blocked.value || (kind !== 'new' && !selection.value.length)) return
  items.value = kind === 'new' ? [] : selection.value
  error.value = ''
  action.value = kind
}
function scissors() {
  cut.value = [...selected.value]
  clear()
}
function open(e: Entry) {
  if (e.type === 'directory') return go(e.id)
  void run(async () => {
    const r = await api.openNode(e.id)
    if (!r.opened) notify('warning', r.openError || '系统未能打开文件')
  })
}
function extract(nodes: Entry[]) {
  void run(async () => {
    if (nodes.length === 1 && nodes[0].type === 'file') {
      if (await api.saveNode(nodes[0].id)) notify('success', '已提取文件')
    } else {
      const r = await api.exportNodes(nodes.map(e => e.id))
      if (r) notify('success', '已提取 ' + r.count + ' 项')
    }
  })
}
function add(folder: boolean, paths?: string[], parent = current.value) {
  void run(async () => {
    const result = paths ? await api.importPaths(parent, paths) : await api.pickImport(parent, folder)
    if (!result || closed.value) return
    notify('success', '已存入 ' + result.count + ' 项')
    search.value = ''
    await refresh()
  })
}
async function move(ids: string[], parent: string) {
  const moved = await api.moveNodes(ids, parent)
  cut.value = []
  notify('success', '已移动 ' + moved.length + ' 项')
}
function paste(parent = current.value, ids = cut.value) {
  if (!ids.length || ids.includes(parent)) return
  void run(async () => { await move(ids, parent); await refresh() })
}
function submit(kind: Operation, value: string) {
  void run(async () => {
    const ids = items.value.map(e => e.id)
    if (kind === 'new') {
      await api.mkdir(current.value, value)
      search.value = ''
    } else if (kind === 'rename') {
      await api.renameNode(ids[0], value)
    } else if (kind === 'move') {
      await move(ids, value)
    } else if (kind === 'delete') {
      const deleted = await api.deleteNodes(ids, true)
      cut.value = []
      notify('success', '已删除 ' + deleted.deleted + ' 项')
    }
    action.value = null
    if (kind === 'delete' && trail.value.some(e => ids.includes(e.id))) await navigate(api.ROOT_ID, true)
    else await refresh()
  })
}
async function context(event: MouseEvent, e?: Entry) {
  if (blocked.value) return
  if (!e) clear()
  else if (!selected.value.has(e.id)) selected.value = new Set([e.id])
  menu.value = { left: event.clientX, top: event.clientY, blank: !e }
  await nextTick()
  const el = popup.value
  if (!el || !menu.value) return
  menu.value = { ...menu.value, left: Math.max(4, Math.min(event.clientX, innerWidth - el.offsetWidth - 6)),
    top: Math.max(4, Math.min(event.clientY, innerHeight - el.offsetHeight - 6)) }
  el.querySelector('button')?.focus()
}
function dismiss(event?: Event) {
  if (event?.target instanceof Node && popup.value?.contains(event.target)) return
  menu.value = undefined
}
function startDrag(event: DragEvent, node: Entry) {
  if (!event.dataTransfer || blocked.value) return event.preventDefault()
  if (!selected.value.has(node.id)) selected.value = new Set([node.id])
  dragIds = [...selected.value]
  event.dataTransfer.effectAllowed = 'move'
  event.dataTransfer.setData('application/x-shinkuro', 'move')
}
function endDrag() {
  target.value = undefined
  dragIds = []
}
function dragOver(event: DragEvent) {
  const data = event.dataTransfer
  if (!data || blocked.value || (!dragIds.length && !data.types.includes('Files'))) return
  const folder = (event.target as HTMLElement).closest<HTMLElement>('[data-folder]')?.dataset.folder
  target.value = folder ?? current.value
  data.dropEffect = dragIds.length ? 'move' : 'copy'
}
function drop(event: DragEvent) {
  const parent = target.value ?? current.value
  const ids = dragIds
  endDrag()
  if (blocked.value) return
  if (ids.length) return paste(parent, ids)
  const paths = Array.from(event.dataTransfer?.files ?? [], f => window.ipcRenderer.pathForFile(f)).filter(Boolean)
  if (paths.length) add(false, paths, parent)
}
function keyboard(e: KeyboardEvent) {
  if (action.value || passwordOpen.value || settingsOpen.value || blocked.value || e.isComposing) return
  if (menu.value) {
    if (e.key === 'Escape') dismiss()
    if (e.key === 'ArrowDown' || e.key === 'ArrowUp') {
      e.preventDefault()
      const btns = Array.from(popup.value?.querySelectorAll('button') ?? [])
      const i = btns.indexOf(document.activeElement as HTMLButtonElement)
      btns[(i + (e.key === 'ArrowDown' ? 1 : -1) + btns.length) % btns.length]?.focus()
    }
    return
  }
  const ctrl = e.ctrlKey || e.metaKey
  const key = e.key.toLowerCase()
  if (ctrl && key === 'f') {
    e.preventDefault()
    searchInput.value?.focus()
    searchInput.value?.select()
    return
  }
  if (key === 'escape') {
    if (search.value) search.value = ''
    else if (selected.value.size) clear()
    else cut.value = []
    searchInput.value?.blur()
    return
  }
  if (e.target instanceof HTMLInputElement && e.target.type !== 'checkbox' || e.target instanceof HTMLSelectElement) return
  if (ctrl && key === 'a') selected.value = new Set(rows.value.map(e => e.id))
  else if (ctrl && key === 'x' && selected.value.size) scissors()
  else if (ctrl && key === 'v') paste()
  else if (ctrl && e.shiftKey && key === 'n') show('new')
  else if (key === 'f2' && selected.value.size === 1) show('rename')
  else if (key === 'delete') show('delete')
  else if (key === 'backspace' || (e.altKey && key === 'arrowup')) up()
  else if (key === 'enter' && selection.value.length === 1 && !(e.target instanceof HTMLButtonElement)) open(selection.value[0])
  else return
  e.preventDefault()
}

async function onCompact(): Promise<void> {
  try {
    const r = await api.compactVault()
    notify('success', `整理完成，释放 ${formatSize(r.freed)}`)
    await refresh()
  } catch (err) {
    notify('error', err instanceof Error ? err.message : String(err))
  } finally {
    progress.value = null
  }
}

function startPasswordChange(): void {
  pwdForm.old = ''
  pwdForm.fresh = ''
  pwdForm.confirm = ''
  pwdError.value = ''
  passwordOpen.value = true
}

async function submitPasswordChange(): Promise<void> {
  pwdError.value = ''
  if (pwdForm.fresh.length === 0) {
    pwdError.value = '请输入新密码'
    return
  }
  if (pwdForm.fresh !== pwdForm.confirm) {
    pwdError.value = '两次输入的新密码不一致'
    return
  }
  pwdBusy.value = true
  try {
    await api.changePassword(pwdForm.old, pwdForm.fresh)
    passwordOpen.value = false
    notify('success', '密码已更新')
    await refresh()
  } catch (err) {
    pwdError.value = err instanceof Error ? err.message : String(err)
  } finally {
    progress.value = null
    pwdBusy.value = false
  }
}


function finish() {
  if (closed.value) return
  closed.value = true
  reset()
  endDrag()
  items.value = []
  cut.value = []
  menu.value = undefined
  action.value = null
  passwordOpen.value = settingsOpen.value = false
  toasts.splice(0)
  emit('locked')
}
async function onLock() {
  try { await api.lockVault(); finish() }
  catch (err) { notify('error', errorText(err)) }
}
const unsubscribe: (() => void)[] = []
function pingActivity(): void {
  const now = Date.now()
  if (now - lastPing < 4000) return
  lastPing = now
  window.ipcRenderer.send('vault:activity')
}


function onAutoLocked() {
  finish()
  notify('warning', '闲置 ' + idleMinutes.value + ' 分钟，保险柜已自动锁定')
}
onMounted(() => {
  unsubscribe.push(
    window.ipcRenderer.onVaultEvent('vault:progress', p => { progress.value = p as Progress }),
    window.ipcRenderer.onVaultEvent('vault:auto-locked', onAutoLocked),
  )
  window.addEventListener('pointerdown', pingActivity, { passive: true })
  window.addEventListener('keydown', pingActivity)
  window.addEventListener('keydown', keyboard)
  window.addEventListener('wheel', pingActivity, { passive: true })
  window.addEventListener('pointerdown', dismiss)
  window.addEventListener('blur', dismiss)
  void navigate(api.ROOT_ID)
})

onBeforeUnmount(() => {
  window.removeEventListener('pointerdown', dismiss)
  window.removeEventListener('blur', dismiss)
  unsubscribe.forEach(stop => stop())
  window.removeEventListener('pointerdown', pingActivity)
  window.removeEventListener('keydown', pingActivity)
  window.removeEventListener('keydown', keyboard)
  window.removeEventListener('wheel', pingActivity)
})
</script>

<template>
  <div v-if="!closed" class="vault" @dragover.prevent="dragOver" @dragend="endDrag"
    @dragleave="!$event.relatedTarget && (target = undefined)" @drop.prevent="drop">
    <header class="bar">
      <div class="bar__id">
        <span class="bar__seal" aria-hidden="true">
          <GfIcon name="lock" :size="16" />
        </span>
        <div class="bar__titles">
          <h1 class="bar__name">{{ vaultName }}</h1>
          <p v-if="displayPath" class="bar__path mono" :title="displayPath">{{ displayPath }}</p>
        </div>
        <span class="pill pill--safe"><span class="pill__dot" />已解锁</span>
      </div>

      <div class="bar__actions">

        <button class="btn btn--ghost" :disabled="blocked" @click="startPasswordChange"><GfIcon name="key" :size="16" />修改密码</button>
        <button class="btn btn--ghost" @click="settingsOpen = true"><GfIcon name="sliders" :size="16" />设置</button>
        <button class="btn btn--danger" @click="onLock"><GfIcon name="lock" :size="16" />锁定</button>
      </div>
    </header>
    <div class="body" :inert="busy">
      <aside class="rail">
        <div class="rail-title">
          <span class="plate-label">文件夹</span>
          <button class="tool" title="新建文件夹" aria-label="新建文件夹" @click="show('new')"><GfIcon name="newFolder" /></button>
        </div>
        <FolderTree class="folders" :active="current" :target="target" :entries="entries" :trail="trail"
          :revision="revision" @select="go($event.id)" />
        <section v-if="progress" class="rail__block rail__block--live">
          <p class="plate-label">{{ progressLabel }}</p>
          <div class="progress" role="progressbar" :aria-valuenow="progressPercent" aria-valuemin="0" aria-valuemax="100">
            <span class="progress__fill" :style="{ width: `${progressPercent}%` }" />
          </div>
          <p class="progress__meta mono faint">
            {{ formatSize(progress.done) }} / {{ formatSize(progress.total) }} · {{ progressPercent }}%
          </p>
        </section>


        <section class="rail__block space">
          <div class="rail-title">
            <span class="plate-label">柜内空间</span>
            <button class="tool" :disabled="!freeBytes || blocked" @click="run(onCompact)" title="回收空闲空间">整理</button>
          </div>
          <div class="gaugebar" role="img" :aria-label="`已占用 ${formatSize(liveBytes)}，可回收 ${formatSize(freeBytes)}`">
            <span class="gaugebar__live" :style="{ width: `${usedPercent}%` }" />
            <span class="gaugebar__free" :style="{ width: `${freePercent}%` }" />
          </div>
          <dl class="stats">

            <div class="stats__row">
              <dt>已占用</dt>
              <dd class="mono">{{ formatSize(liveBytes) }}</dd>
            </div>
            <div class="stats__row">
              <dt>可回收</dt>
              <dd class="mono" :class="{ 'is-loose': freeBytes > 0 }">{{ formatSize(freeBytes) }}</dd>
            </div>
            <div class="stats__row">
              <dt>磁盘占用</dt>
              <dd class="mono">{{ formatSize(physicalBytes) }}</dd>
            </div>
          </dl>

        </section>
      </aside>
      <main class="ledger" @contextmenu.prevent="context($event)">
        <div class="nav">
          <button class="tool" title="上一级" aria-label="上一级" :disabled="trail.length < 2" @click="up"><GfIcon name="up" /></button>
          <nav ref="crumbs" class="crumbs" aria-label="当前位置">
            <template v-for="(e, i) in trail" :key="e.id">
              <GfIcon v-if="i" name="chevron" :size="13" />
              <button class="tool" :data-folder="e.id" :title="e.name || '根目录'" :class="{ over: target === e.id }"
                :aria-current="current === e.id" @click="go(e.id)">{{ e.name || '根目录' }}</button>
            </template>
          </nav>
          <div class="search">
            <GfIcon name="search" :size="16" />
            <input ref="searchInput" v-model="search" class="search__input" placeholder="搜索名称" autocomplete="off" aria-label="搜索名称"/>
            <button v-if="search" class="search__clear" aria-label="清空搜索" @click="search = ''"><GfIcon name="close" :size="13" /></button>
            <select v-model="global" aria-label="搜索范围">
              <option :value="false">当前目录</option><option :value="true">整个柜子</option>
            </select>
          </div>
        </div>
        <div class="tools" :inert="loading">
          <template v-if="selected.size">
            <span>已选 {{ selected.size }} 项</span>
            <button class="tool" @click="scissors"><GfIcon name="cut" :size="16" />剪切</button>
            <button class="tool" @click="show('move')"><GfIcon name="move" :size="17" />移动到</button>
            <button class="tool" @click="extract(selection)"><GfIcon name="extract" :size="16" />提取</button>
            <button v-if="selected.size === 1" class="tool" @click="show('rename')"><GfIcon name="rename" :size="16" />重命名</button>
            <button class="tool danger" @click="show('delete')"><GfIcon name="trash" :size="16" />删除</button>
            <button class="tool right" @click="clear">取消选择</button>
          </template>
          <template v-else>
            <button class="btn btn--primary btn--sm" @click="add(false)"><GfIcon name="plus" :size="16" />添加文件</button>
            <button class="tool" @click="add(true)"><GfIcon name="folder" />导入文件夹</button>
            <button class="tool" @click="show('new')"><GfIcon name="newFolder" />新建文件夹</button>
            <button v-if="cut.length" class="tool right" @click="paste()"><GfIcon name="paste" :size="16" />粘贴 {{ cut.length }} 项</button>
            <button v-if="cut.length" class="tool" aria-label="取消剪切" @click="cut = []"><GfIcon name="close" :size="14" /></button>
          </template>
        </div>
        <div v-if="loading || searching || failure || searchError" class="empty" role="status">
          {{ failure || searchError || (loading ? '正在读取目录…' : '正在搜索…') }}
          <button v-if="failure || searchError" class="btn" @click="refresh">重试</button>
        </div>
        <VaultRows v-else v-model:selected="selected" v-model:sort="sort" v-model:ascending="ascending"
          :rows="rows" :cut="cut" :target="target" :query="query"
          @open="open" @menu="context" @drag="startDrag" @locate="go" @extract="extract([$event])">
          <div class="empty">
            <GfIcon :name="query ? 'search' : 'folder'" :size="52" />
            <h2 class="empty__title">{{ query ? '没有匹配的项目' : '此文件夹为空' }}</h2>
            <button v-if="query" class="btn btn--sm" @click="search = ''">清除搜索</button>
            <button v-else class="btn btn--sm" @click="add(false)"><GfIcon name="plus" :size="14" />添加文件</button>
          </div>
        </VaultRows>
        <footer class="ledger__foot" role="status">
          <span>{{ query ? '搜索结果 · ' : '' }}{{ counts }} 个文件夹，{{ rows.length - counts }} 个文件</span>
          <span v-if="busy">处理中…</span>
          <span v-else-if="target">目标 · {{ target === current ? '当前目录' : '选中文件夹' }}</span>
          <span v-else-if="cut.length">{{ cut.length }} 项待移动</span>
        </footer>
      </main>
    </div>

    <div v-if="menu" ref="popup" class="popup" :style="{ left: menu.left+'px', top:menu.top+'px' }"
      @click="dismiss()" @contextmenu.prevent @keydown.tab="dismiss()">
      <template v-if="menu.blank">
        <button @click="show('new')"><GfIcon name="newFolder" />新建文件夹</button>
        <button @click="add(false)"><GfIcon name="plus" />添加文件</button>
        <button @click="add(true)"><GfIcon name="folder" />导入文件夹</button>
        <button v-if="cut.length" @click="paste()"><GfIcon name="paste" />粘贴</button>
      </template>
      <template v-else>
        <button v-if="cut.length && selection.length === 1 && selection[0].type === 'directory'"
          @click="paste(selection[0].id)"><GfIcon name="paste" />粘贴到此处</button>
        <button v-if="selection.length === 1" @click="open(selection[0])"><GfIcon name="external" />打开</button>
        <button @click="extract(selection)"><GfIcon name="extract" />提取</button>
        <button @click="scissors"><GfIcon name="cut" />剪切</button>
        <button @click="show('move')"><GfIcon name="move" />移动到</button>
        <button v-if="selection.length === 1" @click="show('rename')"><GfIcon name="rename" />重命名</button>
        <button v-if="selection.length === 1" @click="show('info')"><GfIcon name="info" />属性</button>
        <button class="danger" @click="show('delete')"><GfIcon name="trash" />删除</button>
      </template>
    </div>
    <VaultActions v-model="action" :items="items" :entries="entries" :trail="trail" :revision="revision"
      :busy="busy" :error="error" @submit="submit" />
    <GfDialog v-model="passwordOpen" title="修改主密码" subtitle="旧数据会用新密码重新加密" width="440px">
      <form class="vform" @submit.prevent="submitPasswordChange">
        <label class="field">
          <span class="field__label">当前密码</span>
          <input v-model="pwdForm.old" class="input" type="password" autocomplete="current-password" />
        </label>
        <label class="field">
          <span class="field__label">新密码</span>
          <input
            v-model="pwdForm.fresh"
            class="input"
            type="password"
            autocomplete="new-password"
            data-autofocus
          />
        </label>
        <label class="field">
          <span class="field__label">确认新密码</span>
          <input v-model="pwdForm.confirm" class="input" type="password" autocomplete="new-password" />
        </label>
        <p v-if="pwdError" class="field__error" role="alert">{{ pwdError }}</p>
      </form>
      <template #footer>
        <button type="button" class="btn btn--ghost" @click="passwordOpen = false">取消</button>
        <button type="button" class="btn btn--primary" :disabled="pwdBusy" @click="submitPasswordChange">
          {{ pwdBusy ? '处理中…' : '更新密码' }}
        </button>
      </template>
    </GfDialog>

    <SettingsDialog v-model="settingsOpen" :config="config" @config="emit('config', $event)" />
  </div>
</template>

<style scoped>
.vault {
  position: relative;
  height: 100%;
  display: flex;
  flex-direction: column;
  background: var(--room);
}

/* ---------- header bar ---------- */

.bar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: var(--space-4);
  padding: 12px 20px;
  border-bottom: 1px solid var(--line);
  background: var(--panel);
}

.bar__id {
  display: flex;
  align-items: center;
  gap: var(--space-3);
  min-width: 0;
}

.bar__seal {
  display: grid;
  place-items: center;
  width: 30px;
  height: 30px;
  flex: none;
  color: var(--brass);
  border: 1px solid var(--line-strong);
  border-radius: var(--r-1);
  background: var(--room);
}

.bar__titles {
  min-width: 0;
}

.bar__name {
  font-size: 15px;
  letter-spacing: 0;
  white-space: nowrap;
  overflow: hidden;
  text-overflow: ellipsis;
}

.bar__path {
  font-size: 10.5px;
  color: var(--ink-3);
  white-space: nowrap;
  overflow: hidden;
  text-overflow: ellipsis;
  max-width: 42ch;
}

.bar__actions {
  display: flex;
  align-items: center;
  gap: 6px;
  flex: none;
}

/* ---------- body ---------- */

.body {
  flex: 1;
  display: grid;
  grid-template-columns: clamp(196px, 22vw, 268px) minmax(0, 1fr);
  min-height: 0;
}

.rail {
  display: flex;
  flex-direction: column;
  gap: 6px;
  padding: 12px;
  border-right: 1px solid var(--line);
  overflow-y: auto;
}

.rail__block {
  display: flex;
  flex-direction: column;
  gap: 10px;
}

.gaugebar {
  display: flex;
  height: 10px;
  background: var(--raised);
  border: 1px solid var(--line);
  border-radius: var(--r-1);
  overflow: hidden;
}

.gaugebar__live {
  background: var(--brass);
  transition: width 220ms var(--ease);
}

.gaugebar__free {
  background-image: repeating-linear-gradient(
    -45deg,
    var(--stamp) 0 1px,
    transparent 1px 4px
  );
  border-left: 1px solid var(--stamp);
  transition: width 220ms var(--ease);
}

.stats {
  display: flex;
  flex-direction: column;
}

.stats__row {
  display: flex;
  align-items: baseline;
  justify-content: space-between;
  gap: var(--space-2);
  padding: 5px 0;
  border-bottom: 1px solid var(--hair);
}

.stats__row:last-child {
  border-bottom: 0;
}

.stats__row dt {
  font-size: 11.5px;
  color: var(--ink-2);
}

.stats__row dd {
  font-size: 11.5px;
  color: var(--ink);
}

.stats__row dd.is-loose {
  color: var(--stamp);
}


.rail__block--live {
  padding: 10px;
  border: 1px solid var(--line);
  border-radius: var(--r-1);
  background: var(--panel);
}

.progress {
  height: 4px;
  background: var(--room);
  border-radius: 999px;
  overflow: hidden;
}

.progress__fill {
  display: block;
  height: 100%;
  background: var(--brass);
  transition: width 160ms linear;
}

.progress__meta {
  font-size: 10.5px;
}


.ledger {
  display: flex;
  flex-direction: column;
  min-width: 0;
  min-height: 0;
}


.ledger__foot {
  display: flex;
  justify-content: space-between;
  padding: 9px 20px;
  font-size: 11px;
  border-top: 1px solid var(--line);
}


.vform {
  display: flex;
  flex-direction: column;
  gap: var(--space-4);
}


.search {
  display: inline-flex;
  align-items: center;
  gap: 7px;
  width: 240px;
  height: 31px;
  padding: 0 8px;
  color: var(--ink-3);
  background: var(--panel);
  border: 1px solid var(--line);
  border-radius: var(--r-1);
  transition:
    border-color 120ms var(--ease),
    box-shadow 120ms var(--ease);
}

.search:focus-within {
  color: var(--ink-2);
  border-color: color-mix(in srgb, var(--brass) 55%, var(--line));
  box-shadow: var(--ring);
}

.search__input {
  flex: 1;
  min-width: 0;
  height: 100%;
  font-family: var(--font-ui);
  font-size: 12.5px;
  color: var(--ink);
  background: none;
  border: 0;
  outline: none;
}

.search__input::placeholder {
  color: var(--ink-3);
}

.search__clear {
  display: grid;
  place-items: center;
  width: 18px;
  height: 18px;
  padding: 0;
  color: var(--ink-3);
  background: none;
  border: 0;
  border-radius: var(--r-1);
  cursor: pointer;
}

.search__clear:hover {
  color: var(--ink);
  background: var(--raised);
}


.ledger { background:var(--panel); }
.folders { flex:1; }
.space { padding:10px 6px 0; border-top:1px solid var(--line); gap:6px; }
.rail-title, .nav, .tools, .crumbs, .tool, .popup button { display:flex; align-items:center; }
.rail-title { justify-content:space-between; padding-left:6px; }
.space .rail-title { padding-left:0; }
.nav, .tools { padding:0 16px; gap:6px; flex:none; }
.nav { height:52px; border-bottom:1px solid var(--hair); }
.tools { height:51px; font-size:12px; }
.crumbs { flex:1; min-width:0; overflow:auto; scrollbar-width:none; color:var(--ink-3); }
.crumbs svg { flex:none; }
.tool, .popup button { border:none; background:none; color:var(--ink-2); cursor:pointer; font:inherit;
  height:30px; gap:6px; padding:0 8px; border-radius:var(--r-1); font-size:12.5px; white-space:nowrap; }
.tool:hover:not(:disabled), .popup button:hover, .over { background:var(--raised); color:var(--ink); }
.tool:focus-visible, .popup button:focus-visible { outline:1px solid var(--brass); }
.tool:disabled { opacity:.5; cursor:default; }
.crumbs .tool { display:block; flex:none; max-width:200px; text-overflow:ellipsis; overflow:hidden; font-size:13px; }
.crumbs [aria-current=true] { color:var(--ink); font-weight:600; }
select { color:var(--ink-2); background:var(--panel); border:none; border-left:1px solid var(--line); padding-left:6px; font:12px var(--font-ui); }
.right { margin-left:auto; }
.popup { position:fixed; padding:5px; width:165px; background:var(--panel); border:1px solid var(--line-strong);
  border-radius:var(--r-2); box-shadow:var(--shadow); z-index:30; }
.popup button { width:100%; height:33px; gap:10px; }
.popup button.danger, .tool.danger { color:var(--stamp); }
.empty { height:100%; display:flex; flex-direction:column; align-items:center; justify-content:center; gap:12px; color:var(--ink-2); }
.empty__title { font-size:15px; }
.empty svg { color:var(--brass); }
.ledger__foot { color:var(--ink-2); }
</style>
