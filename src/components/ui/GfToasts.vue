<script setup lang="ts">
import { dismissToast, toasts, type ToastKind } from '../../scripts/toast'
import GfIcon from './GfIcon.vue'

const icons: Record<ToastKind, 'check' | 'alert' | 'shield'> = {
  success: 'check',
  warning: 'alert',
  error: 'alert',
  info: 'shield',
}
</script>

<template>
  <div class="gf-toasts" role="status" aria-live="polite">
    <TransitionGroup name="gf-toast">
      <div
        v-for="toast in toasts"
        :key="toast.id"
        class="gf-toast"
        :class="`gf-toast--${toast.kind}`"
        @click="dismissToast(toast.id)"
      >
        <GfIcon :name="icons[toast.kind]" :size="15" />
        <p class="gf-toast__text">{{ toast.text }}</p>
      </div>
    </TransitionGroup>
  </div>
</template>

<style scoped>
.gf-toasts {
  position: fixed;
  left: 50%;
  bottom: var(--space-5);
  z-index: 80;
  display: flex;
  flex-direction: column;
  align-items: center;
  gap: var(--space-2);
  transform: translateX(-50%);
  pointer-events: none;
}

.gf-toast {
  display: flex;
  align-items: flex-start;
  gap: var(--space-2);
  max-width: 460px;
  padding: 9px 13px 9px 11px;
  color: var(--ink);
  background: var(--raised);
  border: 1px solid var(--line-strong);
  border-left: 2px solid var(--ink-3);
  border-radius: var(--r-1);
  box-shadow: var(--shadow);
  pointer-events: auto;
  cursor: default;
}

.gf-toast__text {
  font-size: 12.5px;
  line-height: 1.45;
  overflow-wrap: anywhere;
}

.gf-toast :deep(svg) {
  margin-top: 2px;
  flex: none;
}

.gf-toast--success {
  border-left-color: var(--safe);
  color: var(--ink);
}
.gf-toast--success :deep(svg) {
  color: var(--safe);
}

.gf-toast--warning,
.gf-toast--error {
  border-left-color: var(--stamp);
}
.gf-toast--warning :deep(svg),
.gf-toast--error :deep(svg) {
  color: var(--stamp);
}

.gf-toast--info {
  border-left-color: var(--brass);
}
.gf-toast--info :deep(svg) {
  color: var(--brass);
}

.gf-toast-enter-active,
.gf-toast-leave-active {
  transition:
    opacity 160ms var(--ease),
    transform 180ms var(--ease);
}
.gf-toast-enter-from,
.gf-toast-leave-to {
  opacity: 0;
  transform: translateY(6px);
}
</style>
