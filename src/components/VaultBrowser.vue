<script setup lang="ts">
import { computed, onBeforeUnmount, onMounted, reactive, ref } from 'vue'
import GfDialog from './ui/GfDialog.vue'
import GfIcon from './ui/GfIcon.vue'
import SettingsDialog from './SettingsDialog.vue'
import { notify } from '../scripts/toast'
import {  addFiles,
  addPaths,
  changePassword,
  compactVault,
  deleteFile,
  deleteMany,
  extractMany,
  extractTo,
  listFiles,
  lockVault,
  openFile,
} from '../scripts/ipc/vault'
import type { Config, VaultEntry } from '../../type'
import { fileTypeOf } from '../scripts/file-type'
import type { FileType } from '../scripts/file-type'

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

const files = ref<VaultEntry[]>([])
const resolvedPath = ref('')
const freeBytes = ref(0)
const physicalBytes = ref(0)
const progress = ref<Progress | null>(null)
const settingsOpen = ref(false)
const selected = ref<Set<string>>(new Set())
const dragging = ref(false)
const confirm = ref<{ names: string[]; busy: boolean } | null>(null)
const idleMinutes = computed(() => props.config?.idleLockMinutes ?? 20)
let dragDepth = 0
let lastPing = 0

// ---- 文件搜索（方案 A：只在已加载列表上过滤，不碰后端与索引） ----
const search = ref('')
const searchInput = ref<HTMLInputElement | null>(null)
const query = computed(() => search.value.trim().toLowerCase())
const filtered = computed(() =>
  query.value ? files.value.filter((f) => f.name.toLowerCase().includes(query.value)) : files.value,
)

const typeCache = new Map<string, FileType>()
function typeOf(name: string): FileType {
  let type = typeCache.get(name)
  if (!type) {
    type = fileTypeOf(name)
    typeCache.set(name, type)
  }
  return type
}

/** 把文件名按搜索词切成可高亮的片段。 */
function segments(name: string): { text: string; hit: boolean }[] {
  const q = query.value
  if (!q) return [{ text: name, hit: false }]
  const lower = name.toLowerCase()
  const parts: { text: string; hit: boolean }[] = []
  let at = 0
  while (at < name.length) {
    const hit = lower.indexOf(q, at)
    if (hit < 0) {
      parts.push({ text: name.slice(at), hit: false })
      break
    }
    if (hit > at) parts.push({ text: name.slice(at, hit), hit: false })
    parts.push({ text: name.slice(hit, hit + q.length), hit: true })
    at = hit + q.length
  }
  return parts
}

function onSearchKeydown(event: KeyboardEvent): void {
  if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === 'f') {
    if (files.value.length === 0) return
    event.preventDefault()
    searchInput.value?.focus()
    searchInput.value?.select()
    return
  }
  if (event.key === 'Escape' && document.activeElement === searchInput.value) {
    search.value = ''
  }
}

const passwordOpen = ref(false)
const pwdForm = reactive({ old: '', fresh: '', confirm: '' })
const pwdError = ref('')
const pwdBusy = ref(false)

const displayPath = computed(() => props.path || resolvedPath.value)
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

const confirmOpen = computed({
  get: () => confirm.value !== null,
  set: (open: boolean) => {
    if (!open && confirm.value && !confirm.value.busy) confirm.value = null
  },
})

const allSelected = computed(
  () => filtered.value.length > 0 && filtered.value.every((f) => selected.value.has(f.name)),
)
const someSelected = computed(() => selected.value.size > 0 && !allSelected.value)
const hiddenSelected = computed(() => {
  if (!query.value) return 0
  const visible = new Set(filtered.value.map((f) => f.name))
  let count = 0
  for (const name of selected.value) if (!visible.has(name)) count += 1
  return count
})

function formatSize(bytes: number): string {
  if (!Number.isFinite(bytes) || bytes < 0) return '—'
  if (bytes < 1024) return `${bytes} B`
  if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KB`
  if (bytes < 1024 * 1024 * 1024) return `${(bytes / (1024 * 1024)).toFixed(1)} MB`
  return `${(bytes / (1024 * 1024 * 1024)).toFixed(2)} GB`
}

function formatTime(seconds: number): string {
  if (!seconds) return '—'
  const d = new Date(seconds * 1000)
  const pad = (n: number) => String(n).padStart(2, '0')
  return `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())} ${pad(d.getHours())}:${pad(d.getMinutes())}`
}

async function load(): Promise<void> {
  try {
    const list = await listFiles()
    resolvedPath.value = list.path || ''
    files.value = list.files
    freeBytes.value = list.free_bytes ?? 0
    physicalBytes.value = list.physical_size ?? 0
    const names = new Set(list.files.map((f) => f.name))
    selected.value = new Set([...selected.value].filter((name) => names.has(name)))
  } catch (err) {
    notify('error', err instanceof Error ? err.message : String(err))
  }
}

function onVaultProgress(p: Progress): void {
  progress.value = p
}

async function onAdd(): Promise<void> {
  try {
    const r = await addFiles()
    await reportAdded(r)
  } catch (err) {
    notify('error', err instanceof Error ? err.message : String(err))
  }
}

async function reportAdded(r: { added: VaultEntry[]; errors: string[] }): Promise<void> {
  if (r.errors.length > 0) notify('warning', r.errors.join('；'))
  if (r.added.length > 0) notify('success', `已存入 ${r.added.length} 个文件`)
  await load()
}

async function importPaths(paths: string[]): Promise<void> {
  if (paths.length === 0) return
  try {
    const r = await addPaths(paths)
    await reportAdded(r)
  } catch (err) {
    notify('error', err instanceof Error ? err.message : String(err))
  }
}

function toggleSelected(name: string): void {
  const next = new Set(selected.value)
  if (next.has(name)) next.delete(name)
  else next.add(name)
  selected.value = next
}

function toggleSelectAll(): void {
  const next = new Set(selected.value)
  if (allSelected.value) {
    for (const f of filtered.value) next.delete(f.name)
  } else {
    for (const f of filtered.value) next.add(f.name)
  }
  selected.value = next
}

function clearSelection(): void {
  selected.value = new Set()
}

function onDragEnter(event: DragEvent): void {
  if (!event.dataTransfer?.types.includes('Files')) return
  event.preventDefault()
  dragDepth += 1
  dragging.value = true
}

function onDragOver(event: DragEvent): void {
  if (!event.dataTransfer?.types.includes('Files')) return
  event.preventDefault()
  event.dataTransfer.dropEffect = 'copy'
}

function onDragLeave(): void {
  dragDepth = Math.max(0, dragDepth - 1)
  if (dragDepth === 0) dragging.value = false
}

async function onDrop(event: DragEvent): Promise<void> {
  event.preventDefault()
  dragDepth = 0
  dragging.value = false
  const dropped = Array.from(event.dataTransfer?.files ?? [])
  const paths = dropped
    .map((file) => window.ipcRenderer.pathForFile(file))
    .filter((value): value is string => Boolean(value))
  if (paths.length === 0) {
    notify('warning', '没有读到文件路径，请改用「添加文件」')
    return
  }
  await importPaths(paths)
}

async function onExtractSelected(): Promise<void> {
  const names = [...selected.value]
  if (names.length === 0) return
  try {
    const r = await extractMany(names)
    if (r.canceled) return
    if (r.errors.length > 0) notify('warning', r.errors.join('；'))
    if (r.extracted.length > 0) notify('success', `已提取 ${r.extracted.length} 个文件到 ${r.dir}`)
  } catch (err) {
    notify('error', err instanceof Error ? err.message : String(err))
  }
}

function askDeleteSelected(): void {
  if (selected.value.size === 0) return
  confirm.value = { names: [...selected.value], busy: false }
}

async function onOpen(name: string): Promise<void> {
  try {
    const r = await openFile(name)
    if (!r.opened && r.openError) {
      notify('warning', `已解密到临时文件，但系统未能自动打开：${r.openError}`)
    }
  } catch (err) {
    notify('error', err instanceof Error ? err.message : String(err))
  }
}

async function onExtract(name: string): Promise<void> {
  try {
    const target = await extractTo(name)
    if (target) notify('success', `已提取到 ${target}`)
  } catch (err) {
    notify('error', err instanceof Error ? err.message : String(err))
  }
}

async function confirmDelete(): Promise<void> {
  const target = confirm.value
  if (!target) return
  confirm.value = { ...target, busy: true }
  try {
    if (target.names.length === 1) {
      await deleteFile(target.names[0])
    } else {
      const r = await deleteMany(target.names)
      if (r.errors.length > 0) notify('warning', r.errors.join('；'))
    }
    notify('success', `已删除 ${target.names.length} 个文件`)
    confirm.value = null
    selected.value = new Set()
    await load()
  } catch (err) {
    notify('error', err instanceof Error ? err.message : String(err))
    confirm.value = null
  }
}

async function onCompact(): Promise<void> {
  try {
    const r = await compactVault()
    notify('success', `整理完成，释放 ${formatSize(r.freed)}`)
    await load()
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
    await changePassword(pwdForm.old, pwdForm.fresh)
    passwordOpen.value = false
    notify('success', '密码已更新')
  } catch (err) {
    pwdError.value = err instanceof Error ? err.message : String(err)
  } finally {
    pwdBusy.value = false
  }
}

async function onLock(): Promise<void> {
  try {
    await lockVault()
    files.value = []
    emit('locked')
  } catch (err) {
    notify('error', err instanceof Error ? err.message : String(err))
  }
}

const onProgressEvent = (_event: unknown, payload: Progress): void => onVaultProgress(payload)

function pingActivity(): void {
  const now = Date.now()
  if (now - lastPing < 4000) return
  lastPing = now
  window.ipcRenderer.send('vault:activity')
}

const onAutoLocked = (): void => {
  files.value = []
  selected.value = new Set()
  notify('warning', `闲置 ${idleMinutes.value} 分钟，保险柜已自动锁定`, 6000)
  emit('locked')
}

onMounted(() => {
  window.ipcRenderer.on('vault:progress', onProgressEvent)
  window.ipcRenderer.on('vault:auto-locked', onAutoLocked)
  window.addEventListener('pointerdown', pingActivity, { passive: true })
  window.addEventListener('keydown', pingActivity)
  window.addEventListener('keydown', onSearchKeydown)
  window.addEventListener('wheel', pingActivity, { passive: true })
  void load()
})

onBeforeUnmount(() => {
  window.ipcRenderer.off('vault:progress', onProgressEvent)
  window.ipcRenderer.off('vault:auto-locked', onAutoLocked)
  window.removeEventListener('pointerdown', pingActivity)
  window.removeEventListener('keydown', pingActivity)
  window.removeEventListener('keydown', onSearchKeydown)
  window.removeEventListener('wheel', pingActivity)
})
</script>

<template>
  <div
    class="vault"
    @dragenter="onDragEnter"
    @dragover="onDragOver"
    @dragleave="onDragLeave"
    @drop.prevent="onDrop"
  >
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
        <button type="button" class="btn btn--primary" @click="onAdd">
          <GfIcon name="plus" :size="15" />
          添加文件
        </button>
        <button
          type="button"
          class="btn btn--ghost"
          :disabled="freeBytes === 0"
          :title="freeBytes === 0 ? '没有可回收的空间' : '把松散空洞压实，真正缩小文件'"
          @click="onCompact"
        >
          整理
        </button>
        <button type="button" class="btn btn--ghost" @click="startPasswordChange">修改密码</button>
        <button type="button" class="btn btn--ghost" @click="settingsOpen = true">设置</button>
        <button type="button" class="btn btn--danger" @click="onLock">
          <GfIcon name="lock" :size="15" />
          锁定
        </button>
      </div>
    </header>

    <div class="body">
      <aside class="rail">
        <section class="rail__block">
          <p class="plate-label">柜内空间</p>
          <div class="gaugebar" role="img" :aria-label="`已占用 ${formatSize(liveBytes)}，可回收 ${formatSize(freeBytes)}`">
            <span class="gaugebar__live" :style="{ width: `${usedPercent}%` }" />
            <span class="gaugebar__free" :style="{ width: `${freePercent}%` }" />
          </div>
          <dl class="stats">
            <div class="stats__row">
              <dt>文件</dt>
              <dd class="mono">{{ files.length }}</dd>
            </div>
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
          <div class="legend">
            <span class="legend__item"><i class="legend__swatch legend__swatch--live" />数据</span>
            <span class="legend__item"><i class="legend__swatch legend__swatch--free" />空洞</span>
          </div>
        </section>

        <section v-if="progress" class="rail__block rail__block--live">
          <p class="plate-label">{{ progressLabel }}</p>
          <div class="progress" role="progressbar" :aria-valuenow="progressPercent" aria-valuemin="0" aria-valuemax="100">
            <span class="progress__fill" :style="{ width: `${progressPercent}%` }" />
          </div>
          <p class="progress__meta mono faint">
            {{ formatSize(progress.done) }} / {{ formatSize(progress.total) }} · {{ progressPercent }}%
          </p>
        </section>

        <p class="rail__note">
          删除只标记空洞，不立刻缩小文件；整理会把空洞压实并截断尾部。
        </p>
      </aside>

      <main class="ledger">
        <div v-if="files.length > 0" class="ledger__tool">
          <label class="search" title="按文件名搜索（Ctrl+F）">
            <GfIcon name="search" :size="14" />
            <input
              ref="searchInput"
              v-model="search"
              class="search__input"
              type="text"
              placeholder="搜索文件名"
              spellcheck="false"
              autocomplete="off"
            />
            <button
              v-if="search"
              type="button"
              class="search__clear"
              aria-label="清空搜索"
              @click="search = ''"
            >
              <GfIcon name="close" :size="12" />
            </button>
          </label>
          <span v-if="query" class="ledger__match mono">
            匹配 {{ filtered.length }} / {{ files.length }}
          </span>
        </div>

        <div class="ledger__head" aria-hidden="true">
          <span class="col-check">
            <input
              type="checkbox"
              class="tick"
              :checked="allSelected"
              :indeterminate.prop="someSelected"
              @change="toggleSelectAll"
            />
          </span>
          <span>文件</span>
          <span>大小</span>
          <span>修改时间</span>
          <span class="ta-r">操作</span>
        </div>

        <div v-if="selected.size > 0" class="bulkbar">
          <span class="bulkbar__count">已选 {{ selected.size }} 项</span>
          <span v-if="hiddenSelected > 0" class="faint">
            （其中 {{ hiddenSelected }} 项不在搜索结果中）
          </span>
          <button type="button" class="link" @click="onExtractSelected">提取所选</button>
          <button type="button" class="link link--danger" @click="askDeleteSelected">删除所选</button>
          <button type="button" class="link bulkbar__clear" @click="clearSelection">取消选择</button>
        </div>

        <div v-if="dragging" class="dropzone" aria-hidden="true">
          <div class="dropzone__card">
            <span class="dropzone__badge"><GfIcon name="plus" :size="18" /></span>
            <strong>松手，存进保险柜</strong>
            <span class="faint">文件会在这里加密后写入磁盘</span>
          </div>
        </div>

        <div v-if="files.length === 0" class="empty">
          <svg class="empty__art" viewBox="0 0 160 160" aria-hidden="true">
            <circle cx="80" cy="80" r="62" fill="none" stroke="var(--line-strong)" />
            <circle
              cx="80"
              cy="80"
              r="55"
              fill="none"
              stroke="var(--brass)"
              stroke-width="1.5"
              stroke-dasharray="1.5 6"
              opacity="0.75"
            />
            <circle cx="80" cy="80" r="44" fill="none" stroke="var(--line)" />
            <g stroke="var(--ink-3)" stroke-width="1.5" fill="none" stroke-linejoin="round">
              <rect x="70" y="74" width="20" height="16" rx="1.5" />
              <path d="M74.5 74v-4a5.5 5.5 0 0 1 11 0v4" />
              <path d="M80 80v4" />
            </g>
            <g fill="var(--line-strong)">
              <circle cx="80" cy="14" r="1.6" />
              <circle cx="80" cy="146" r="1.6" />
              <circle cx="14" cy="80" r="1.6" />
              <circle cx="146" cy="80" r="1.6" />
            </g>
          </svg>
          <h2 class="empty__title">柜子是空的</h2>
          <p class="empty__text">把文件拖进这只柜子，它们会被加密后再写入磁盘。</p>
          <button type="button" class="btn btn--primary" @click="onAdd">
            <GfIcon name="plus" :size="15" />
            添加文件
          </button>
        </div>

        <div v-else-if="filtered.length === 0" class="empty">
          <span class="empty__seal">
            <GfIcon name="search" :size="22" />
          </span>
          <h2 class="empty__title">没有匹配的文件</h2>
          <p class="empty__text">
            在 {{ files.length }} 个文件里没有找到包含「{{ search.trim() }}」的文件名。
          </p>
          <button type="button" class="btn btn--ghost" @click="search = ''">清除搜索</button>
        </div>

        <ul v-else class="rows">
          <li v-for="file in filtered" :key="file.name" class="row" @dblclick="onOpen(file.name)">
            <span class="col-check">
              <input
                type="checkbox"
                class="tick"
                :checked="selected.has(file.name)"
                :aria-label="`选择 ${file.name}`"
                @change="toggleSelected(file.name)"
                @click.stop
              />
            </span>
            <div class="row__name">
              <span
                class="ftype"
                :class="`ftype--${typeOf(file.name).tone}`"
                :title="typeOf(file.name).label"
                aria-hidden="true"
              >
                {{ typeOf(file.name).tag }}
              </span>
              <span class="row__title" :title="file.name">
                <template v-for="(part, index) in segments(file.name)" :key="index">
                  <mark v-if="part.hit" class="hit">{{ part.text }}</mark>
                  <template v-else>{{ part.text }}</template>
                </template>
              </span>
              <span class="sr-only">{{ typeOf(file.name).label }}</span>
            </div>
            <div class="row__size mono">{{ formatSize(file.size) }}</div>
            <div class="row__time mono">{{ formatTime(file.mtime) }}</div>
            <div class="row__acts">
              <button type="button" class="link" @click="onOpen(file.name)">打开</button>
              <button type="button" class="link" @click="onExtract(file.name)">提取</button>
              <button
                type="button"
                class="link link--danger"
                @click="confirm = { names: [file.name], busy: false }"
              >
                删除
              </button>
            </div>
          </li>
        </ul>

        <footer class="ledger__foot">
          <span class="faint">共 {{ files.length }} 个文件</span>
          <span class="faint">拖入文件即可存入 · 双击文件名可直接打开</span>
        </footer>
      </main>
    </div>

    <GfDialog
      v-model="confirmOpen"
      :title="confirm && confirm.names.length > 1 ? '删除所选文件' : '删除文件'"
      subtitle="删除后无法恢复，空间在整理后回收"
      width="420px"
    >
      <p class="confirm-text">
        <template v-if="confirm && confirm.names.length > 1">
          确定删除选中的 <strong>{{ confirm.names.length }}</strong> 个文件吗？
        </template>
        <template v-else-if="confirm">
          确定删除 <strong>{{ confirm.names[0] }}</strong> 吗？
        </template>
      </p>
      <template #footer>
        <button type="button" class="btn btn--ghost" :disabled="confirm?.busy" @click="confirm = null">
          取消
        </button>
        <button
          type="button"
          class="btn btn--danger"
          :disabled="confirm?.busy"
          @click="confirmDelete"
        >
          {{ confirm?.busy ? '删除中…' : '删除' }}
        </button>
      </template>
    </GfDialog>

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
  letter-spacing: 0.02em;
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
  grid-template-columns: 232px minmax(0, 1fr);
  min-height: 0;
}

.rail {
  display: flex;
  flex-direction: column;
  gap: var(--space-4);
  padding: 20px 16px;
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

.legend {
  display: flex;
  gap: var(--space-4);
  font-size: 11px;
  color: var(--ink-3);
}

.legend__item {
  display: inline-flex;
  align-items: center;
  gap: 5px;
}

.legend__swatch {
  width: 10px;
  height: 6px;
  border-radius: 1px;
}

.legend__swatch--live {
  background: var(--brass);
}

.legend__swatch--free {
  background-image: repeating-linear-gradient(-45deg, var(--stamp) 0 1px, transparent 1px 4px);
  border: 1px solid color-mix(in srgb, var(--stamp) 45%, transparent);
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

.rail__note {
  margin-top: auto;
  font-size: 11px;
  line-height: 1.6;
  color: var(--ink-3);
}

/* ---------- ledger ---------- */

.ledger {
  display: flex;
  flex-direction: column;
  min-width: 0;
  min-height: 0;
}

.ledger__head {
  display: grid;
  grid-template-columns: 26px minmax(0, 1fr) 92px 136px 186px;
  gap: var(--space-3);
  padding: 10px 20px;
  font-family: var(--font-display);
  font-size: 10.5px;
  font-weight: 600;
  letter-spacing: 0.14em;
  color: var(--ink-3);
  border-bottom: 1px solid var(--line);
}

.ta-r {
  text-align: right;
}

.rows {
  flex: 1;
  overflow-y: auto;
  list-style: none;
}

.row {
  display: grid;
  grid-template-columns: 26px minmax(0, 1fr) 92px 136px 186px;
  gap: var(--space-3);
  align-items: center;
  padding: 9px 20px;
  border-bottom: 1px solid var(--hair);
  transition: background-color 120ms var(--ease);
}

.row:hover {
  background: var(--panel);
}

.row__name {
  display: flex;
  align-items: center;
  gap: 8px;
  min-width: 0;
}

.row__title {
  font-size: 13px;
  white-space: nowrap;
  overflow: hidden;
  text-overflow: ellipsis;
}

.row__size,
.row__time {
  font-size: 11.5px;
  color: var(--ink-2);
}

.row__acts {
  display: flex;
  justify-content: flex-end;
  gap: 2px;
  opacity: 0.92;
  transition: opacity 120ms var(--ease);
}

.row:hover .row__acts,
.row__acts:focus-within {
  opacity: 1;
}

.link {
  display: inline-flex;
  align-items: center;
  gap: 4px;
  height: 26px;
  padding: 0 7px;
  font-family: var(--font-ui);
  font-size: 11.5px;
  color: var(--ink-2);
  background: none;
  border: 1px solid transparent;
  border-radius: var(--r-1);
  cursor: pointer;
}

.link:hover {
  color: var(--ink);
  background: var(--raised);
  border-color: var(--line);
}

.link:focus-visible {
  outline: none;
  box-shadow: var(--ring);
}

.link--danger {
  color: var(--stamp);
}

.link--danger:hover {
  color: var(--stamp);
  background: var(--stamp-soft);
  border-color: color-mix(in srgb, var(--stamp) 45%, transparent);
}

.ledger__foot {
  display: flex;
  justify-content: space-between;
  padding: 9px 20px;
  font-size: 11px;
  border-top: 1px solid var(--line);
}

/* ---------- empty ---------- */

.empty {
  flex: 1;
  display: flex;
  flex-direction: column;
  align-items: center;
  justify-content: center;
  gap: var(--space-3);
  padding: var(--space-6);
  text-align: center;
}

.empty__art {
  width: 150px;
  opacity: 0.9;
}

.empty__title {
  font-size: 17px;
  letter-spacing: 0.02em;
}

.empty__text {
  max-width: 26em;
  text-align: center;
  font-size: 12.5px;
  color: var(--ink-2);
}

/* ---------- dialogs ---------- */

.vform {
  display: flex;
  flex-direction: column;
  gap: var(--space-4);
}

.confirm-text {
  font-size: 13px;
  color: var(--ink-2);
  overflow-wrap: anywhere;
}

.confirm-text strong {
  color: var(--ink);
  font-weight: 600;
}

/* ---------- selection & drop ---------- */

.col-check {
  display: inline-flex;
  align-items: center;
  justify-content: center;
}

.tick {
  width: 13px;
  height: 13px;
  margin: 0;
  accent-color: var(--brass);
  cursor: pointer;
}

.bulkbar {
  display: flex;
  align-items: center;
  gap: var(--space-3);
  padding: 6px 20px;
  font-size: 11.5px;
  color: var(--ink-2);
  border-bottom: 1px solid var(--line);
  background: color-mix(in srgb, var(--brass) 7%, var(--panel));
}

.bulkbar__count {
  font-family: var(--font-display);
  letter-spacing: 0.06em;
  color: var(--ink);
}

.bulkbar__clear {
  margin-left: auto;
}

.dropzone {
  position: absolute;
  inset: 0;
  display: grid;
  place-items: center;
  background: color-mix(in srgb, var(--room) 72%, transparent);
  backdrop-filter: blur(1.5px);
  z-index: 20;
  pointer-events: none;
}

.dropzone__card {
  display: flex;
  flex-direction: column;
  align-items: center;
  gap: 6px;
  padding: 26px 40px;
  border: 1px dashed var(--brass);
  border-radius: var(--r-2);
  background: var(--panel);
  box-shadow: 0 18px 40px -24px rgba(0, 0, 0, 0.6);
}

.dropzone__badge {
  display: grid;
  place-items: center;
  width: 34px;
  height: 34px;
  margin-bottom: 4px;
  color: var(--brass);
  border: 1px solid var(--line-strong);
  border-radius: 50%;
}

.dropzone__card strong {
  font-size: 14px;
  letter-spacing: 0.02em;
}

/* ---------- search & file type ---------- */

.ledger__tool {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: var(--space-3);
  padding: 8px 20px;
  border-bottom: 1px solid var(--hair);
}

.search {
  display: inline-flex;
  align-items: center;
  gap: 7px;
  width: 240px;
  height: 28px;
  padding: 0 8px;
  color: var(--ink-3);
  background: var(--room);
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

.ledger__match {
  font-size: 10.5px;
  letter-spacing: 0.04em;
  color: var(--ink-3);
}

.ftype {
  display: inline-grid;
  place-items: center;
  min-width: 34px;
  height: 16px;
  padding: 0 4px;
  flex: none;
  font-family: var(--font-mono);
  font-size: 9px;
  letter-spacing: 0.08em;
  color: var(--ink-3);
  border: 1px solid var(--line-strong);
  border-radius: 1px;
}

.ftype--brass {
  color: var(--brass);
  border-color: color-mix(in srgb, var(--brass) 55%, transparent);
}

.ftype--ok {
  color: var(--ok);
  border-color: color-mix(in srgb, var(--ok) 50%, transparent);
}

.ftype--stamp {
  color: var(--stamp);
  border-color: color-mix(in srgb, var(--stamp) 50%, transparent);
}

.hit {
  padding: 0 1px;
  color: var(--ink);
  background: color-mix(in srgb, var(--brass) 38%, transparent);
  border-radius: 1px;
}

.empty__seal {
  display: grid;
  place-items: center;
  width: 62px;
  height: 62px;
  margin-bottom: 4px;
  color: var(--ink-3);
  border: 1px solid var(--line);
  border-radius: 50%;
}
</style>
