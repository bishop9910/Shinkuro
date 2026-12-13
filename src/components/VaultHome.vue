<script setup lang="ts">
import { computed, onMounted, reactive, ref } from 'vue'
import GfDialog from './ui/GfDialog.vue'
import GfIcon from './ui/GfIcon.vue'
import SettingsDialog from './SettingsDialog.vue'
import { createVault, openVault, pickOpen, pickSave } from '../scripts/ipc/vault'
import { GetEnv } from '../scripts/ipc/env'
import { GetVersion } from '../scripts/ipc/info'
import type { Config } from '../../type'

const emit = defineEmits<{ opened: [path: string]; config: [value: Config] }>()

type Mode = 'create' | 'open'

const mode = ref<Mode>('create')
const dialogOpen = ref(false)
const settingsOpen = ref(false)
const version = ref('')
const lowIntegrity = ref(false)
const busy = ref(false)
const form = reactive({ path: '', password: '', confirm: '' })
const error = ref('')
const reveal = ref(false)

const isCreate = computed(() => mode.value === 'create')
const title = computed(() => (isCreate.value ? '新建保险柜' : '打开保险柜'))
const submitLabel = computed(() => (isCreate.value ? '创建' : '解锁'))

/* Dial geometry: 100 divisions, engraved numerals every ten. */
const TICKS = Array.from({ length: 100 }, (_, i) => ({
  angle: (i * 360) / 100,
  major: i % 10 === 0,
}))
const NUMERALS = Array.from({ length: 10 }, (_, i) => ({
  value: i === 0 ? 0 : i * 10,
  angle: (i * 360) / 10,
}))
const KNURL = Array.from({ length: 72 }, (_, i) => (i * 360) / 72)

function polar(angleDeg: number, radius: number): { x: number; y: number } {
  const rad = ((angleDeg - 90) * Math.PI) / 180
  return { x: 150 + radius * Math.cos(rad), y: 150 + radius * Math.sin(rad) }
}

function tickLine(angle: number, inner: number, outer: number): string {
  const a = polar(angle, inner)
  const b = polar(angle, outer)
  return `M${a.x.toFixed(2)} ${a.y.toFixed(2)}L${b.x.toFixed(2)} ${b.y.toFixed(2)}`
}

function numeralPos(angle: number): { x: number; y: number } {
  return polar(angle, 103)
}

onMounted(async () => {
  version.value = await GetVersion()
  try {
    lowIntegrity.value = (await GetEnv()).lowIntegrity
  } catch {
    /* 旧主进程没有 get-env，忽略 */
  }
})

function reset(): void {
  form.password = ''
  form.confirm = ''
  error.value = ''
  reveal.value = false
}

async function startCreate(): Promise<void> {
  const path = await pickSave()
  if (!path) return
  mode.value = 'create'
  form.path = path
  reset()
  dialogOpen.value = true
}

async function startOpen(): Promise<void> {
  const path = await pickOpen()
  if (!path) return
  mode.value = 'open'
  form.path = path
  reset()
  dialogOpen.value = true
}

async function submit(): Promise<void> {
  error.value = ''
  if (form.password.length === 0) {
    error.value = '请输入密码'
    return
  }
  if (isCreate.value && form.password !== form.confirm) {
    error.value = '两次输入的密码不一致'
    return
  }
  busy.value = true
  try {
    const result = isCreate.value
      ? await createVault(form.path, form.password)
      : await openVault(form.path, form.password)
    dialogOpen.value = false
    emit('opened', result.path)
  } catch (err) {
    error.value = err instanceof Error ? err.message : String(err)
  } finally {
    busy.value = false
  }
}
</script>

<template>
  <div class="home">
    <div class="home__frame" aria-hidden="true" />

    <div class="home__inner">
      <section class="stage">
        <header class="brand">
          <span class="brand__mark" aria-hidden="true" />
          <span class="brand__name">SHINKURO</span>
          <span class="brand__sep" aria-hidden="true">/</span>
          <span class="brand__sub">本地保险柜</span>
          <button
            type="button"
            class="btn btn--ghost btn--sm brand__settings"
            title="设置"
            @click="settingsOpen = true"
          >
            设置
          </button>
        </header>

        <p v-if="lowIntegrity" class="low-il">
          当前进程运行在低权限沙箱里，系统的保存/打开对话框会拒绝桌面等目录。
          请改用普通 PowerShell 启动 <span class="mono">pnpm dev</span>。
        </p>

        <div class="dial-row">
          <div class="dial" aria-hidden="true">
            <svg viewBox="0 0 300 300" class="dial__svg">
              <circle cx="150" cy="150" r="140" fill="none" stroke="var(--line)" />
              <circle cx="150" cy="150" r="132" fill="none" stroke="var(--line)" />
              <polygon points="150,7 143,19 157,19" fill="var(--brass)" />
              <g class="dial__rotor">
                <path
                  :d="TICKS.map((t) => tickLine(t.angle, t.major ? 112 : 121, 128)).join(' ')"
                  stroke="var(--line-strong)"
                  :stroke-width="1"
                />
                <path
                  :d="TICKS.filter((t) => t.major).map((t) => tickLine(t.angle, 106, 112)).join(' ')"
                  stroke="var(--brass)"
                  stroke-width="1.6"
                />
                <text
                  v-for="n in NUMERALS"
                  :key="n.value"
                  :x="numeralPos(n.angle).x"
                  :y="numeralPos(n.angle).y + 3"
                  text-anchor="middle"
                  class="dial__numeral"
                >
                  {{ n.value }}
                </text>
                <path
                  :d="KNURL.map((a) => tickLine(a, 54, 62)).join(' ')"
                  stroke="var(--line-strong)"
                  stroke-width="1"
                />
                <circle cx="150" cy="150" r="62" fill="var(--panel)" stroke="var(--line-strong)" />
                <circle cx="150" cy="150" r="48" fill="none" stroke="var(--line)" />
                <path
                  d="M12 3.5l7 2.8v6c0 4.3-3 7.2-7 8.2-4-1-7-3.9-7-8.2v-6z"
                  transform="translate(128 120) scale(1.9)"
                  fill="none"
                  stroke="var(--brass)"
                  stroke-width="1.1"
                  stroke-linejoin="round"
                />
                <text x="150" y="182" text-anchor="middle" class="dial__monogram">SEALED</text>
              </g>
            </svg>
          </div>

          <div class="intro">
            <h1 class="intro__title">东西锁进柜子，<br />钥匙只留在你手里。</h1>
            <p class="intro__lede">
              文件在本机被切成加密数据块，索引与数据互相校验。没有密码，任何人都打不开这只柜子。
            </p>
            <p class="intro__hint">
              <span class="pill pill--safe"><span class="pill__dot" />未解锁</span>
            </p>
          </div>
        </div>

        <div class="actions">
          <button type="button" class="btn btn--primary btn--lg" @click="startCreate">
            <GfIcon name="plus" :size="16" />
            新建保险柜
          </button>
          <button type="button" class="btn btn--lg" @click="startOpen">
            <GfIcon name="folder" :size="16" />
            打开已有保险柜
          </button>
        </div>

        <footer class="stage__foot">
          <span class="mono faint">v{{ version || '—' }}</span>
          <span class="stage__dot" aria-hidden="true" />
          <span class="faint">AES-256-GCM · PBKDF2 600k</span>
        </footer>
      </section>
    </div>

    <GfDialog
      v-model="dialogOpen"
      :title="title"
      :subtitle="isCreate ? '密码无法找回，请妥善保存' : '输入主密码解锁保险柜'"
      width="440px"
    >
      <form class="vform" @submit.prevent="submit">
        <label class="field">
          <span class="field__label">保险柜文件</span>
          <input class="input input--mono input--readonly" :value="form.path" readonly :title="form.path" />
        </label>
        <label class="field">
          <span class="field__label">主密码</span>
          <span class="pwd">
            <input
              v-model="form.password"
              class="input"
              :type="reveal ? 'text' : 'password'"
              placeholder="输入主密码"
              autocomplete="current-password"
              data-autofocus
            />
            <button type="button" class="btn btn--ghost btn--sm pwd__toggle" @click="reveal = !reveal">
              {{ reveal ? '隐藏' : '显示' }}
            </button>
          </span>
        </label>
        <label v-if="isCreate" class="field">
          <span class="field__label">确认密码</span>
          <input
            v-model="form.confirm"
            class="input"
            :type="reveal ? 'text' : 'password'"
            placeholder="再输入一次"
            autocomplete="new-password"
          />
        </label>
        <p v-if="error" class="field__error" role="alert">{{ error }}</p>
      </form>

      <template #footer>
        <button type="button" class="btn btn--ghost" @click="dialogOpen = false">取消</button>
        <button type="button" class="btn btn--primary" :disabled="busy" @click="submit">
          {{ busy ? '处理中…' : submitLabel }}
        </button>
      </template>
    </GfDialog>

    <SettingsDialog v-model="settingsOpen" @config="emit('config', $event)" />
  </div>
</template>

<style scoped>
.home {
  position: relative;
  height: 100%;
  overflow: hidden;
  background:
    radial-gradient(1200px 620px at 18% 12%, var(--brass-soft), transparent 60%),
    var(--room);
}

.home__frame {
  position: absolute;
  inset: 14px;
  border: 1px solid var(--line);
  pointer-events: none;
}

.home__inner {
  position: relative;
  height: 100%;
  display: flex;
  flex-direction: column;
  justify-content: center;
  max-width: 860px;
  margin: 0 auto;
  padding: 40px 48px 36px;
}

.stage {
  display: flex;
  flex-direction: column;
  gap: var(--space-4);
  min-width: 0;
}

/* ---------- brand row ---------- */

.brand {
  display: flex;
  align-items: center;
  gap: 10px;
}

.brand__mark {
  width: 18px;
  height: 1px;
  background: var(--brass);
}

.brand__name {
  font-family: var(--font-display);
  font-size: 13px;
  font-weight: 600;
  letter-spacing: 0.3em;
}

.brand__sep {
  color: var(--ink-3);
}

.brand__sub {
  font-size: 12.5px;
  color: var(--ink-2);
  letter-spacing: 0.06em;
}

.brand__settings {
  margin-left: auto;
}

.low-il {
  margin: var(--space-4) 0 0;
  padding: 8px 12px;
  font-size: 12px;
  line-height: 1.6;
  color: var(--ink);
  background: color-mix(in srgb, var(--brass) 12%, transparent);
  border: 1px solid color-mix(in srgb, var(--brass) 40%, var(--line));
  border-left: 2px solid var(--brass);
  border-radius: var(--r-1);
  max-width: 620px;
}

/* ---------- dial + intro ---------- */

.dial-row {
  display: flex;
  align-items: center;
  gap: clamp(28px, 5vw, 64px);
  min-width: 0;
  margin: var(--space-6) 0;
}

.dial {
  flex: none;
  width: clamp(184px, 20vw, 224px);
  aspect-ratio: 1;
}

.dial__svg {
  width: 100%;
  height: 100%;
  display: block;
}

.dial__rotor {
  transform-origin: 150px 150px;
  animation: dial-set 1500ms cubic-bezier(0.16, 1, 0.3, 1) both;
}

@keyframes dial-set {
  from {
    transform: rotate(-16deg);
  }
  to {
    transform: rotate(0deg);
  }
}

.dial__numeral {
  font-family: var(--font-mono);
  font-size: 9.5px;
  fill: var(--ink-2);
  font-variant-numeric: tabular-nums;
}

.dial__monogram {
  font-family: var(--font-display);
  font-size: 7px;
  font-weight: 600;
  letter-spacing: 0.3em;
  fill: var(--ink-3);
}

.intro {
  min-width: 0;
}

.intro__title {
  font-size: clamp(26px, 2.8vw, 34px);
  line-height: 1.3;
  letter-spacing: 0.01em;
}

.intro__lede {
  margin-top: var(--space-3);
  max-width: 34ch;
  font-size: 13px;
  line-height: 1.75;
  color: var(--ink-2);
}

.intro__hint {
  display: flex;
  align-items: center;
  gap: 10px;
  margin-top: var(--space-4);
  font-size: 12px;
}

/* ---------- actions ---------- */

.actions {
  display: flex;
  gap: var(--space-3);
  flex-wrap: wrap;
}

.stage__foot {
  display: flex;
  align-items: center;
  gap: 10px;
  font-size: 11.5px;
  letter-spacing: 0.04em;
}

.stage__dot {
  width: 3px;
  height: 3px;
  border-radius: 50%;
  background: var(--line-strong);
}

/* ---------- dialog form ---------- */

.vform {
  display: flex;
  flex-direction: column;
  gap: var(--space-4);
}

.pwd {
  position: relative;
  display: block;
}

.pwd .input {
  padding-right: 58px;
}

.pwd__toggle {
  position: absolute;
  top: 3px;
  right: 3px;
  height: 32px;
  padding: 0 9px;
  font-size: 11.5px;
}
</style>
