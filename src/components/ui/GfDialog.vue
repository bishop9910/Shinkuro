<script setup lang="ts">
import { nextTick, onBeforeUnmount, ref, useId, watch } from 'vue'
import GfIcon from './GfIcon.vue'

const props = withDefaults(
  defineProps<{
    modelValue: boolean
    title: string
    subtitle?: string
    width?: string
    dismissible?: boolean
  }>(),
  { width: '420px', dismissible: true, subtitle: '' },
)

const emit = defineEmits<{ 'update:modelValue': [value: boolean] }>()

const titleId = useId()
const panel = ref<HTMLElement | null>(null)
let returnFocus: HTMLElement | null = null

function close(): void {
  emit('update:modelValue', false)
}

const FOCUSABLE =
  'button:not([disabled]), input:not([disabled]), select, textarea, a[href], [tabindex]:not([tabindex="-1"])'

function onKeydown(event: KeyboardEvent): void {
  if (event.key === 'Escape') {
    event.stopPropagation()
    close()
    return
  }
  if (event.key !== 'Tab' || !panel.value) return
  const items = Array.from(panel.value.querySelectorAll<HTMLElement>(FOCUSABLE))
  if (items.length === 0) return
  const first = items[0]
  const last = items[items.length - 1]
  if (event.shiftKey && document.activeElement === first) {
    event.preventDefault()
    last.focus()
  } else if (!event.shiftKey && document.activeElement === last) {
    event.preventDefault()
    first.focus()
  }
}

watch(
  () => props.modelValue,
  async (open) => {
    if (open) {
      returnFocus = document.activeElement as HTMLElement | null
      await nextTick()
      const target =
        panel.value?.querySelector<HTMLElement>('[data-autofocus]') ??
        panel.value?.querySelector<HTMLElement>('input, button')
      target?.focus()
      window.addEventListener('keydown', onKeydown, true)
    } else {
      window.removeEventListener('keydown', onKeydown, true)
      returnFocus?.focus?.()
      returnFocus = null
    }
  },
)

onBeforeUnmount(() => window.removeEventListener('keydown', onKeydown, true))
</script>

<template>
  <Teleport to="body">
    <Transition name="gf-dlg">
      <div v-if="modelValue" class="gf-dlg-root" @mousedown.self="dismissible && close()">
        <div
          ref="panel"
          class="gf-dlg"
          role="dialog"
          aria-modal="true"
          :aria-labelledby="titleId"
          :style="{ width }"
        >
          <header class="gf-dlg__head">
            <div class="gf-dlg__heading">
              <h2 :id="titleId" class="gf-dlg__title">{{ title }}</h2>
              <p v-if="subtitle" class="gf-dlg__sub">{{ subtitle }}</p>
            </div>
            <button
              v-if="dismissible"
              type="button"
              class="btn btn--ghost btn--icon"
              aria-label="关闭"
              @click="close"
            >
              <GfIcon name="close" :size="16" />
            </button>
          </header>
          <div class="gf-dlg__body">
            <slot />
          </div>
          <footer v-if="$slots.footer" class="gf-dlg__foot">
            <slot name="footer" />
          </footer>
        </div>
      </div>
    </Transition>
  </Teleport>
</template>

<style scoped>
.gf-dlg-root {
  position: fixed;
  inset: 0;
  z-index: 60;
  display: grid;
  place-items: center;
  padding: var(--space-5);
  background: color-mix(in srgb, var(--room) 68%, transparent);
  backdrop-filter: blur(3px);
}

html.dark .gf-dlg-root {
  background: rgba(5, 6, 8, 0.62);
}

.gf-dlg {
  max-width: calc(100vw - 48px);
  max-height: calc(100vh - 48px);
  display: flex;
  flex-direction: column;
  background: var(--panel);
  border: 1px solid var(--line-strong);
  border-radius: var(--r-2);
  box-shadow: var(--shadow);
}

/* engraved top edge, the way a plate sits on a steel door */
.gf-dlg::before {
  content: '';
  position: absolute;
  inset: 0 0 auto 0;
  height: 1px;
  background: linear-gradient(90deg, transparent, var(--brass), transparent);
  opacity: 0.55;
}

.gf-dlg__head {
  display: flex;
  align-items: flex-start;
  justify-content: space-between;
  gap: var(--space-3);
  padding: var(--space-4) var(--space-4) var(--space-3);
  border-bottom: 1px solid var(--line);
}

.gf-dlg__title {
  font-size: 16px;
  letter-spacing: 0.02em;
}

.gf-dlg__sub {
  margin-top: 2px;
  font-size: 12px;
  color: var(--ink-2);
}

.gf-dlg__body {
  padding: var(--space-4);
  overflow-y: auto;
}

.gf-dlg__foot {
  display: flex;
  justify-content: flex-end;
  gap: var(--space-2);
  padding: var(--space-3) var(--space-4) var(--space-4);
  border-top: 1px solid var(--line);
}

.gf-dlg-enter-active,
.gf-dlg-leave-active {
  transition: opacity 140ms var(--ease);
}
.gf-dlg-enter-active .gf-dlg,
.gf-dlg-leave-active .gf-dlg {
  transition:
    transform 180ms var(--ease),
    opacity 140ms var(--ease);
}
.gf-dlg-enter-from,
.gf-dlg-leave-to {
  opacity: 0;
}
.gf-dlg-enter-from .gf-dlg,
.gf-dlg-leave-to .gf-dlg {
  opacity: 0;
  transform: translateY(-8px) scale(0.99);
}
</style>
