<script setup lang="ts">
import { computed, ref, watch } from 'vue'
import GfDialog from './ui/GfDialog.vue'
import GfIcon from './ui/GfIcon.vue'
import { EditConfig, GetConfigSafe } from '../scripts/ipc/config'
import { GetAppName, GetVersion } from '../scripts/ipc/info'
import { applyTheme } from '../scripts/theme'
import { notify } from '../scripts/toast'

const props = defineProps<{ modelValue: boolean }>()
const emit = defineEmits<{ 'update:modelValue': [value: boolean] }>()

type Theme = 'light' | 'dark'

const theme = ref<Theme>('light')
const version = ref('')
const appName = ref('')

const open = computed({
  get: () => props.modelValue,
  set: (value: boolean) => emit('update:modelValue', value),
})

const options: { value: Theme; label: string; hint: string }[] = [
  { value: 'light', label: '亮色', hint: '图纸纸面' },
  { value: 'dark', label: '深色', hint: '石墨钢材' },
]

watch(
  () => props.modelValue,
  async (visible) => {
    if (!visible) return
    const config = await GetConfigSafe()
    theme.value = config?.theme === 'dark' ? 'dark' : 'light'
    version.value = await GetVersion()
    appName.value = await GetAppName()
  },
  { immediate: true },
)

async function choose(value: Theme): Promise<void> {
  if (theme.value === value) return
  const previous = theme.value
  theme.value = value
  applyTheme(value)
  const result = await EditConfig({ theme: value })
  if (!result.ok) {
    theme.value = previous
    applyTheme(previous)
    notify('error', `设置没有保存：${result.error || '配置文件不可写'}`)
  }
}
</script>

<template>
  <GfDialog v-model="open" title="设置" subtitle="只影响这台机器上的显示与存储" width="460px">
    <section class="set">
      <div class="set__head">
        <h3 class="set__title">外观</h3>
        <p class="set__hint">选择柜子所在的房间光线</p>
      </div>
      <div class="themes" role="radiogroup" aria-label="外观主题">
        <button
          v-for="option in options"
          :key="option.value"
          type="button"
          class="theme"
          role="radio"
          :aria-checked="theme === option.value"
          :class="{ 'is-active': theme === option.value }"
          @click="choose(option.value)"
        >
          <span class="theme__swatch" :class="`theme__swatch--${option.value}`" aria-hidden="true">
            <i />
            <i />
          </span>
          <span class="theme__text">
            <span class="theme__label">{{ option.label }}</span>
            <span class="theme__hint">{{ option.hint }}</span>
          </span>
          <GfIcon v-if="theme === option.value" name="check" :size="15" class="theme__check" />
        </button>
      </div>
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
        <div class="about__row">
          <dt>存储</dt>
          <dd>本地磁盘，加密后写入</dd>
        </div>
      </dl>
      <p class="set__foot">保险柜引擎用 C++ 独立进程运行，界面只负责显示与指令。</p>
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

.set__foot {
  margin-top: var(--space-3);
  font-size: 11.5px;
  color: var(--ink-3);
}

.themes {
  display: grid;
  grid-template-columns: 1fr 1fr;
  gap: var(--space-3);
}

.theme {
  display: flex;
  align-items: center;
  gap: 10px;
  padding: 10px;
  text-align: left;
  background: var(--room);
  border: 1px solid var(--line);
  border-radius: var(--r-2);
  cursor: pointer;
  transition:
    border-color var(--dur) var(--ease),
    background-color var(--dur) var(--ease);
}

.theme:hover {
  border-color: var(--line-strong);
}

.theme.is-active {
  border-color: var(--brass);
  background: var(--brass-soft);
}

.theme:focus-visible {
  outline: none;
  box-shadow: var(--ring);
}

.theme__swatch {
  display: flex;
  flex-direction: column;
  gap: 3px;
  width: 34px;
  height: 26px;
  flex: none;
  padding: 4px;
  border-radius: var(--r-1);
  border: 1px solid var(--line-strong);
}

.theme__swatch i {
  display: block;
  height: 5px;
  border-radius: 1px;
}

.theme__swatch--light {
  background: #e4e2da;
}
.theme__swatch--light i:first-child {
  background: #866526;
  width: 60%;
}
.theme__swatch--light i:last-child {
  background: #b2ad9f;
  width: 85%;
}

.theme__swatch--dark {
  background: #0d0f12;
}
.theme__swatch--dark i:first-child {
  background: #c9a05a;
  width: 60%;
}
.theme__swatch--dark i:last-child {
  background: #3a424d;
  width: 85%;
}

.theme__text {
  display: flex;
  flex-direction: column;
  min-width: 0;
}

.theme__label {
  font-family: var(--font-display);
  font-size: 12.5px;
  font-weight: 600;
  color: var(--ink);
}

.theme__hint {
  font-size: 11px;
  color: var(--ink-3);
}

.theme__check {
  margin-left: auto;
  color: var(--brass);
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
