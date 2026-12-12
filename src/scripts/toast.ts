import { reactive } from 'vue'

export type ToastKind = 'success' | 'warning' | 'error' | 'info'

export interface Toast {
  id: number
  kind: ToastKind
  text: string
}

export const toasts = reactive<Toast[]>([])

let seq = 0

export function dismissToast(id: number): void {
  const index = toasts.findIndex((t) => t.id === id)
  if (index !== -1) toasts.splice(index, 1)
}

/** Show a transient notice. Notices are the only thing that floats over the panel. */
export function notify(kind: ToastKind, text: string, ttl = 4200): void {
  const id = ++seq
  toasts.push({ id, kind, text })
  window.setTimeout(() => dismissToast(id), ttl)
}
