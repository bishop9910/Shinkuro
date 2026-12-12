<script setup lang="ts">
import { computed, onMounted, reactive, ref } from 'vue'
import GfDialog from './ui/GfDialog.vue'
import GfIcon from './ui/GfIcon.vue'
import SettingsDialog from './SettingsDialog.vue'
import { createVault, openVault, pickOpen, pickSave } from '../scripts/ipc/vault'
import { GetVersion } from '../scripts/ipc/info'

const emit = defineEmits<{ opened: [path: string] }>()

type Mode = 'create' | 'open'

const mode = ref<Mode>('create')
const dialogOpen = ref(false)
const settingsOpen = ref(false)
const version = ref('')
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
              <span class="faint">数据不出本机</span>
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

      <aside class="plate">
        <header class="plate__head">
          <span class="plate-label">型号铭牌</span>
          <span class="plate__no mono">SK-001</span>
        </header>
        <dl class="plate__rows">
          <div class="plate__row">
            <dt>加密</dt>
            <dd class="mono">AES-256-GCM</dd>
          </div>
          <div class="plate__row">
            <dt>密钥派生</dt>
            <dd class="mono">PBKDF2-SHA512 · 600k</dd>
          </div>
          <div class="plate__row">
            <dt>密钥分离</dt>
            <dd class="mono">HKDF-SHA256</dd>
          </div>
          <div class="plate__row">
            <dt>索引</dt>
            <dd class="mono">加密 B+ 树 · 双槽提交</dd>
          </div>
          <div class="plate__row">
            <dt>配对</dt>
            <dd class="mono">.vault + .vault.idx</dd>
          </div>
        </dl>
        <footer class="plate__foot">防篡改 · 防截断 · 断电可恢复</footer>
      </aside>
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

    <SettingsDialog v-model="settingsOpen" />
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
  display: grid;
  grid-template-columns: minmax(0, 1fr) 292px;
  gap: var(--space-7);
  align-items: center;
  padding: 40px 48px 32px;
}

.stage {
  display: flex;
  flex-direction: column;
  gap: var(--space-6);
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

/* ---------- dial + intro ---------- */

.dial-row {
  display: flex;
  align-items: center;
  gap: clamp(24px, 4vw, 52px);
  min-width: 0;
}

.dial {
  flex: none;
  width: clamp(196px, 22vw, 252px);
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
  font-size: clamp(24px, 2.6vw, 32px);
  line-height: 1.28;
  letter-spacing: 0.01em;
}

.intro__lede {
  margin-top: var(--space-3);
  max-width: 30ch;
  font-size: 13px;
  line-height: 1.7;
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

/* ---------- nameplate ---------- */

.plate {
  align-self: center;
  background: var(--panel);
  border: 1px solid var(--line);
  border-radius: var(--r-2);
  box-shadow: var(--shadow);
}

.plate__head {
  display: flex;
  align-items: baseline;
  justify-content: space-between;
  padding: var(--space-3) var(--space-4);
  border-bottom: 1px solid var(--line);
}

.plate__no {
  font-size: 10.5px;
  color: var(--ink-3);
}

.plate__rows {
  padding: var(--space-1) var(--space-4);
}

.plate__row {
  display: grid;
  grid-template-columns: 68px minmax(0, 1fr);
  gap: var(--space-2);
  align-items: baseline;
  padding: 9px 0;
  border-bottom: 1px solid var(--hair);
}

.plate__row:last-child {
  border-bottom: 0;
}

.plate__row dt {
  font-family: var(--font-display);
  font-size: 11px;
  letter-spacing: 0.08em;
  color: var(--ink-3);
}

.plate__row dd {
  font-size: 11.5px;
  color: var(--ink-2);
  overflow-wrap: anywhere;
}

.plate__foot {
  padding: 10px var(--space-4) 12px;
  font-size: 11px;
  letter-spacing: 0.06em;
  color: var(--ink-3);
  border-top: 1px solid var(--line);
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
