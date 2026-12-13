<script setup lang="ts">
type IconName =
  | 'lock'
  | 'unlock'
  | 'plus'
  | 'folder'
  | 'key'
  | 'sliders'
  | 'trash'
  | 'extract'
  | 'external'
  | 'close'
  | 'sun'
  | 'moon'
  | 'alert'
  | 'check'
  | 'gauge'
  | 'shield'
  | 'chevron'
  | 'search'

withDefaults(
  defineProps<{
    name: IconName
    size?: number
    strokeWidth?: number
  }>(),
  { size: 18, strokeWidth: 1.5 },
)

/** Every icon is a 24×24 stroked drawing: same weight, same finish, no emoji. */
const paths: Record<IconName, string> = {
  lock: 'M7 10V7.5A5 5 0 0 1 17 7.5V10M5.5 10h13v9.5h-13zM12 13.4v2.8',
  unlock: 'M7 10V7.5A5 5 0 0 1 16.4 5.6M5.5 10h13v9.5h-13zM12 13.4v2.8',
  plus: 'M12 5v14M5 12h14',
  folder: 'M3.5 6.5h6l2 2.5h9v9h-17z',
  key: 'M7.5 8.7a3.3 3.3 0 1 0 0 6.6a3.3 3.3 0 1 0 0-6.6M10.8 12h10.2M18 12v3.4M14.8 12v2.4',
  sliders:
    'M4 7h9.2M16.8 7H20M4 12h2.2M9.8 12H20M4 17h9.2M16.8 17H20M13.2 7a1.8 1.8 0 1 0 3.6 0a1.8 1.8 0 1 0-3.6 0M5.2 12a1.8 1.8 0 1 0 3.6 0a1.8 1.8 0 1 0-3.6 0M13.2 17a1.8 1.8 0 1 0 3.6 0a1.8 1.8 0 1 0-3.6 0',
  trash: 'M4.5 7h15M9.5 7V4.5h5V7M6.5 7l.8 12.5h9.4L17.5 7M10 10.5v6M14 10.5v6',
  extract: 'M12 3.5v11M7.5 10.5l4.5 4 4.5-4M4.5 19.5h15',
  external: 'M13.5 4.5H20v6.5M20 4.5l-8.5 8.5M17 14v5.5H4.5V7H10',
  close: 'M6 6l12 12M18 6L6 18',
  sun: 'M12 8a4 4 0 1 0 0 8 4 4 0 0 0 0-8zM12 2.5v2M12 19.5v2M2.5 12h2M19.5 12h2M5.3 5.3l1.4 1.4M17.3 17.3l1.4 1.4M18.7 5.3l-1.4 1.4M6.7 17.3l-1.4 1.4',
  moon: 'M20 14.5A8.5 8.5 0 0 1 9.5 4a8.5 8.5 0 1 0 10.5 10.5z',
  alert: 'M12 4.5l8.5 15h-17zM12 10v4.5M12 17.2v.1',
  check: 'M4.5 12.5l5 5 10-11',
  gauge: 'M4 17a8 8 0 1 1 16 0M12 13l4-3.5',
  shield: 'M12 3.5l7 2.8v6c0 4.3-3 7.2-7 8.2-4-1-7-3.9-7-8.2v-6z',
  chevron: 'M9 6l6 6-6 6',
  search: 'M10.5 4.5a6 6 0 1 0 0 12a6 6 0 1 0 0-12M15 15l4.5 4.5',
}
</script>

<template>
  <svg
    :width="size"
    :height="size"
    viewBox="0 0 24 24"
    fill="none"
    stroke="currentColor"
    :stroke-width="strokeWidth"
    stroke-linecap="round"
    stroke-linejoin="round"
    aria-hidden="true"
    focusable="false"
  >
    <path :d="paths[name]" />
  </svg>
</template>
