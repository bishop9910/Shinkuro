<script setup lang="ts">
import { computed, ref, watch } from 'vue'
import GfDialog from './ui/GfDialog.vue'
import GfIcon from './ui/GfIcon.vue'
import { EditConfig, GetConfigSafe } from '../scripts/ipc/config'
import { GetAppName, GetVersion } from '../scripts/ipc/info'
import type { Config, Palette, Theme } from '../../type'
import { applyTheme, normalizePalette, normalizeTheme } from '../scripts/theme'
import { notify } from '../scripts/toast'

const props = defineProps<{ modelValue: boolean; config?: Config }>()
const emit = defineEmits<{
  'update:modelValue': [value: boolean]
  config: [value: Config]
}>()

const theme = ref<Theme>('light')
const palette = ref<Palette>('steel')
const idle = ref(20)
const version = ref('')
const appName = ref('')

const idleOptions = [5, 10, 15, 20, 30, 60]

const open = computed({
  get: () => props.modelValue,
  set: (value: boolean) => emit('update:modelValue', value),
})

const palettes: { value: Palette; label: string; hint: string }[] = [
  { value: 'steel', label: '钢灰', hint: '黄铜与石墨' },
  { value: 'rose', label: '玫瑰', hint: '粉纸与玫瑰金' },
  { value: 'celadon', label: '青瓷', hint: '青瓷与墨绿' },
]

const modes: { value: Theme; label: string }[] = [
  { value: 'light', label: '浅色' },
  { value: 'dark', label: '深色' },
]

watch(
  () => props.modelValue,
  async (visible) => {
    if (!visible) return
    const config = await GetConfigSafe()
    theme.value = normalizeTheme(config?.theme)
    palette.value = normalizePalette(config?.palette)
    idle.value = typeof config?.idleLockMinutes === 'number' ? config.idleLockMinutes : 20
    version.value = await GetVersion()
    appName.value = await GetAppName()
  },
  { immediate: true },
)

function emitConfig(): void {
  emit('config', {
    ...(props.config ?? {}),
    theme: theme.value,
    palette: palette.value,
    idleLockMinutes: idle.value,
  })
}

async function choosePalette(value: Palette): Promise<void> {
  if (palette.value === value) return
  const previous = palette.value
  palette.value = value
  applyTheme(theme.value, value)
  const result = await EditConfig({ palette: value })
  if (!result.ok) {
    palette.value = previous
    applyTheme(theme.value, previous)
    notify('error', `设置没有保存：${result.error || '配置文件不可写'}`)
    return
  }
  emitConfig()
}

async function chooseMode(value: Theme): Promise<void> {
  if (theme.value === value) return
  const previous = theme.value
  theme.value = value
  applyTheme(value, palette.value)
  const result = await EditConfig({ theme: value })
  if (!result.ok) {
    theme.value = previous
    applyTheme(previous, palette.value)
    notify('error', `设置没有保存：${result.error || '配置文件不可写'}`)
    return
  }
  emitConfig()
}

async function chooseIdle(): Promise<void> {
  const previous = props.config?.idleLockMinutes ?? 20
  const result = await EditConfig({ idleLockMinutes: idle.value })
  if (!result.ok) {
    idle.value = previous
    notify('error', `设置没有保存：${result.error || '配置文件不可写'}`)
    return
  }
  emitConfig()
}
</script>

<template>
  <GfDialog v-model="open" title="设置" subtitle="只影响这台机器的显示与存储" width="500px">
    <section class="set">
      <div class="set__head">
        <h3 class="set__title">面板</h3>
        <p class="set__hint">选定金属与纸面，明暗再单独切换</p>
      </div>
      <div class="palettes" role="radiogroup" aria-label="配色面板">
        <button
          v-for="option in palettes"
          :key="option.value"
          type="button"
          class="palette"
          role="radio"
          :aria-checked="palette === option.value"
          :class="{ 'is-active': palette === option.value }"
          @click="choosePalette(option.value)"
        >
          <span
            class="palette__swatch"
            :class="[`palette__swatch--${option.value}`, { 'is-dark': theme === 'dark' }]"
            aria-hidden="true"
          >
            <i />
            <i />
          </span>
          <span class="palette__text">
            <span class="palette__label">{{ option.label }}</span>
            <span class="palette__hint">{{ option.hint }}</span>
          </span>
          <GfIcon v-if="palette === option.value" name="check" :size="14" class="palette__check" />
        </button>
      </div>

      <div class="field">
        <span class="field__label">明暗</span>
        <div class="seg" role="radiogroup" aria-label="明暗模式">
          <button
            v-for="mode in modes"
            :key="mode.value"
            type="button"
            class="seg__item"
            role="radio"
            :aria-checked="theme === mode.value"
            :class="{ 'is-active': theme === mode.value }"
            @click="chooseMode(mode.value)"
          >
            {{ mode.label }}
          </button>
        </div>
      </div>
    </section>

    <section class="set set--sec">
      <div class="set__head">
        <h3 class="set__title">安全</h3>
        <p class="set__hint">离开工位也不用记得手动锁</p>
      </div>
      <label class="field">
        <span class="field__label">闲置自动锁定</span>
        <select v-model.number="idle" class="input" @change="chooseIdle">
          <option :value="0">不自动锁定</option>
          <option v-for="minutes in idleOptions" :key="minutes" :value="minutes">
            {{ minutes }} 分钟
          </option>
        </select>
      </label>
      <p class="set__note">超时后自动锁定并清除内存中的密钥，需要密码才能再次打开。</p>
    </section>

    <section class="set set--about">
      <div class="set__head">
        <h3 class="set__title">关于</h3>
      </div>
      <dl class="about">
        <div class="about__row">
          <dt>应用</dt>
          <dd>{{ appName || 'Shinkuro' }}</dd>
        </div>
        <div class="about__row">
          <dt>版本</dt>
          <dd class="mono">{{ version || '—' }}</dd>
        </div>
      </dl>
    </section>

    <template #footer>
      <button type="button" class="btn" @click="open = false">完成</button>
    </template>
  </GfDialog>
</template>

<style scoped>
.set {
  display: flex;
  flex-direction: column;
  gap: var(--space-3);
}

.set--about {
  margin-top: var(--space-5);
  padding-top: var(--space-4);
  border-top: 1px solid var(--line);
}

.set--sec {
  margin-top: var(--space-5);
  padding-top: var(--space-4);
  border-top: 1px solid var(--line);
}

.field {
  display: flex;
  flex-direction: row;
  align-items: center;
  justify-content: space-between;
  gap: var(--space-3);
}

.field__label {
  font-size: 12.5px;
  color: var(--ink);
}

.field .input {
  width: 148px;
}

.set__note {
  font-size: 11.5px;
  line-height: 1.55;
  color: var(--ink-3);
}

.set__head {
  display: flex;
  align-items: baseline;
  justify-content: space-between;
  gap: var(--space-3);
}

.set__title {
  font-size: 13px;
  letter-spacing: 0.06em;
}

.set__hint {
  font-size: 11.5px;
  color: var(--ink-3);
}

.palettes {
  display: grid;
  grid-template-columns: repeat(3, 1fr);
  gap: var(--space-2);
}

.palette {
  display: flex;
  align-items: center;
  gap: 8px;
  padding: 8px;
  text-align: left;
  background: var(--room);
  border: 1px solid var(--line);
  border-radius: var(--r-2);
  cursor: pointer;
  transition:
    border-color var(--dur) var(--ease),
    background-color var(--dur) var(--ease);
}

.palette:hover {
  border-color: var(--line-strong);
}

.palette.is-active {
  border-color: var(--brass);
  background: var(--brass-soft);
}

.palette:focus-visible {
  outline: none;
  box-shadow: var(--ring);
}

.palette__swatch {
  position: relative;
  display: flex;
  flex-direction: column;
  justify-content: flex-end;
  gap: 3px;
  width: 34px;
  height: 28px;
  flex: none;
  padding: 4px;
  border-radius: var(--r-1);
  border: 1px solid var(--line-strong);
}

.palette__swatch i {
  display: block;
  height: 4px;
  border-radius: 1px;
}

.palette__swatch i:first-child {
  width: 58%;
}

.palette__swatch i:last-child {
  width: 86%;
}

.palette__swatch--steel {
  background: #e4e2da;
}
.palette__swatch--steel i:first-child {
  background: #866526;
}
.palette__swatch--steel i:last-child {
  background: #b2ad9f;
}
.palette__swatch--steel.is-dark {
  background: #0d0f12;
}
.palette__swatch--steel.is-dark i:first-child {
  background: #c9a05a;
}
.palette__swatch--steel.is-dark i:last-child {
  background: #3a424d;
}

.palette__swatch--rose {
  background: #efe7e9;
}
.palette__swatch--rose i:first-child {
  background: #a8466b;
}
.palette__swatch--rose i:last-child {
  background: #c0a9af;
}
.palette__swatch--rose.is-dark {
  background: #120d10;
}
.palette__swatch--rose.is-dark i:first-child {
  background: #e08ba8;
}
.palette__swatch--rose.is-dark i:last-child {
  background: #4f3643;
}

.palette__swatch--celadon {
  background: #e3e7e2;
}
.palette__swatch--celadon i:first-child {
  background: #2f6b60;
}
.palette__swatch--celadon i:last-child {
  background: #a8b4a7;
}
.palette__swatch--celadon.is-dark {
  background: #0b100f;
}
.palette__swatch--celadon.is-dark i:first-child {
  background: #7fc0ae;
}
.palette__swatch--celadon.is-dark i:last-child {
  background: #354740;
}

.palette__text {
  display: flex;
  flex-direction: column;
  min-width: 0;
}

.palette__label {
  font-family: var(--font-display);
  font-size: 12.5px;
  font-weight: 600;
  color: var(--ink);
}

.palette__hint {
  font-size: 10.5px;
  color: var(--ink-3);
  white-space: nowrap;
  overflow: hidden;
  text-overflow: ellipsis;
}

.palette__check {
  margin-left: auto;
  color: var(--brass);
}

.seg {
  display: flex;
  border: 1px solid var(--line);
  border-radius: var(--r-2);
  overflow: hidden;
}

.seg__item {
  min-width: 64px;
  height: 30px;
  font-size: 12.5px;
  color: var(--ink-2);
  background: var(--room);
  border: 0;
  cursor: pointer;
  transition:
    background-color var(--dur) var(--ease),
    color var(--dur) var(--ease);
}

.seg__item + .seg__item {
  border-left: 1px solid var(--line);
}

.seg__item:hover {
  color: var(--ink);
}

.seg__item.is-active {
  color: var(--ink-inverse);
  background: var(--brass);
}

.seg__item:focus-visible {
  outline: none;
  box-shadow: inset var(--ring);
}

.about {
  display: flex;
  flex-direction: column;
}

.about__row {
  display: flex;
  align-items: baseline;
  justify-content: space-between;
  gap: var(--space-3);
  padding: 7px 0;
  border-bottom: 1px solid var(--hair);
}

.about__row:last-child {
  border-bottom: 0;
}

.about__row dt {
  font-size: 12px;
  color: var(--ink-2);
}

.about__row dd {
  font-size: 12px;
  color: var(--ink);
}
</style>
