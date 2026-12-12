<script setup lang="ts">
import { computed, onBeforeUnmount, onMounted, reactive, ref } from 'vue'
import GfDialog from './ui/GfDialog.vue'
import GfIcon from './ui/GfIcon.vue'
import SettingsDialog from './SettingsDialog.vue'
import { notify } from '../scripts/toast'
import {
  addFiles,
  changePassword,
  compactVault,
  deleteFile,
  extractTo,
  listFiles,
  lockVault,
  openFile,
} from '../scripts/ipc/vault'
import type { VaultEntry } from '../../type'

const props = defineProps<{ path: string }>()
const emit = defineEmits<{ locked: [] }>()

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
const deleteTarget = ref<string | null>(null)
const deleting = ref(false)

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

const deleteDialogOpen = computed({
  get: () => deleteTarget.value !== null,
  set: (open: boolean) => {
    if (!open) deleteTarget.value = null
  },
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
    if (r.errors.length > 0) notify('warning', r.errors.join('；'))
    if (r.added.length > 0) notify('success', `已存入 ${r.added.length} 个文件`)
    await load()
  } catch (err) {
    notify('error', err instanceof Error ? err.message : String(err))
  }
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
  const name = deleteTarget.value
  if (!name) return
  deleting.value = true
  try {
    await deleteFile(name)
    deleteTarget.value = null
    notify('success', `已删除 ${name}`)
    await load()
  } catch (err) {
    notify('error', err instanceof Error ? err.message : String(err))
  } finally {
    deleting.value = false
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

onMounted(() => {
  window.ipcRenderer.on('vault:progress', onProgressEvent)
  void load()
})

onBeforeUnmount(() => {
  window.ipcRenderer.off('vault:progress', onProgressEvent)
})
</script>

<template>
  <div class="vault">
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
        <div class="ledger__head" aria-hidden="true">
          <span>文件</span>
          <span>大小</span>
          <span>修改时间</span>
          <span class="ta-r">操作</span>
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

        <ul v-else class="rows">
          <li v-for="file in files" :key="file.name" class="row" @dblclick="onOpen(file.name)">
            <div class="row__name">
              <svg class="row__file" viewBox="0 0 24 24" aria-hidden="true">
                <path
                  d="M6.5 3.5h7l4 4v13h-11zM13.5 3.5v4h4"
                  fill="none"
                  stroke="currentColor"
                  stroke-width="1.5"
                  stroke-linejoin="round"
                />
              </svg>
              <span class="row__title" :title="file.name">{{ file.name }}</span>
            </div>
            <div class="row__size mono">{{ formatSize(file.size) }}</div>
            <div class="row__time mono">{{ formatTime(file.mtime) }}</div>
            <div class="row__acts">
              <button type="button" class="link" @click="onOpen(file.name)">打开</button>
              <button type="button" class="link" @click="onExtract(file.name)">提取</button>
              <button
                type="button"
                class="link link--danger"
                @click="(deleteTarget = file.name)"
              >
                删除
              </button>
            </div>
          </li>
        </ul>

        <footer class="ledger__foot">
          <span class="faint">共 {{ files.length }} 个文件</span>
          <span class="faint">双击文件名可直接打开</span>
        </footer>
      </main>
    </div>

    <GfDialog
      v-model="deleteDialogOpen"
      title="删除文件"
      subtitle="删除后无法恢复，空间在整理后回收"
      width="400px"
    >
      <p class="confirm-text">
        确定删除 <strong>{{ deleteTarget }}</strong> 吗？
      </p>
      <template #footer>
        <button type="button" class="btn btn--ghost" @click="deleteTarget = null">取消</button>
        <button type="button" class="btn btn--danger" :disabled="deleting" @click="confirmDelete">
          {{ deleting ? '删除中…' : '删除' }}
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

    <SettingsDialog v-model="settingsOpen" />
  </div>
</template>

<style scoped>
.vault {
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
  grid-template-columns: minmax(0, 1fr) 92px 136px 186px;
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
  grid-template-columns: minmax(0, 1fr) 92px 136px 186px;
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

.row__file {
  width: 15px;
  height: 15px;
  flex: none;
  color: var(--ink-3);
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
</style>
