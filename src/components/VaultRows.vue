<script setup lang="ts">
import { computed, onBeforeUnmount, onMounted, shallowRef, useTemplateRef, watch } from 'vue'
import type { Entry } from '../scripts/useDirectory'
import { formatSize, formatTime } from '../scripts/file-format'
import { fileTypeOf } from '../scripts/file-type'
import GfIcon from './ui/GfIcon.vue'

const props = defineProps<{
  rows: Entry[]
  query: string
  target?: string
  cut: string[]
}>()
const selected = defineModel<Set<string>>('selected', { required: true })
const sort = defineModel<'name' | 'size' | 'mtime'>('sort', { required: true })
const ascending = defineModel<boolean>('ascending', { required: true })
const emit = defineEmits<{
  open: [node: Entry]
  menu: [event: MouseEvent, node: Entry]
  drag: [event: DragEvent, node: Entry]
  locate: [id: string]
  extract: [node: Entry]
}>()
const columns = { name: '名称', size: '大小', mtime: '修改时间' }
const scroller = useTemplateRef('scroller')
const height = 48
const top = shallowRef(0)
const viewport = shallowRef(480)
const start = computed(() => Math.max(0, Math.floor(top.value / height) - 5))
const visible = computed(() => props.rows.slice(start.value, start.value + Math.ceil(viewport.value / height) + 10))
const all = computed(() => props.rows.length > 0 && selected.value.size === props.rows.length)
let anchor = 0
let cursor = 0
const observer = new ResizeObserver(([entry]) => { viewport.value = entry.contentRect.height })
onMounted(() => { if (scroller.value) observer.observe(scroller.value) })
onBeforeUnmount(() => observer.disconnect())
watch(() => props.rows, () => {
  anchor = cursor = top.value = 0
  scroller.value?.scrollTo(0, 0)
})

function pick(i: number, event: MouseEvent | KeyboardEvent, toggle = false) {
  const next = toggle || event.ctrlKey || event.metaKey ? new Set(selected.value) : new Set<string>()
  const id = props.rows[i].id
  if (event.shiftKey) {
    for (let n = Math.min(i, anchor); n <= Math.max(i, anchor); n++) next.add(props.rows[n].id)
  } else {
    anchor = i
    if (next.has(id)) next.delete(id)
    else next.add(id)
  }
  cursor = i
  selected.value = next
}
function onKey(event: KeyboardEvent) {
  const el = scroller.value
  if (!el || !props.rows.length || event.target !== el) return
  const last = props.rows.length - 1
  if (event.key === ' ') {
    event.preventDefault()
    pick(cursor, event, true)
    return
  }
  if (!['ArrowUp', 'ArrowDown', 'Home', 'End'].includes(event.key)) return
  event.preventDefault()
  const i = event.key === 'End' ? last : event.key === 'Home' || !selected.value.size ? 0 :
    Math.max(0, Math.min(last, cursor + (event.key === 'ArrowDown' ? 1 : -1)))
  pick(i, event)
  if (i * height < el.scrollTop) el.scrollTop = i * height
  if ((i + 1) * height > el.scrollTop + el.clientHeight) el.scrollTop = (i + 1) * height - el.clientHeight
}

function segments(name: string): { text: string; hit: boolean }[] {
  const q = props.query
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


</script>

<template>
  <div class="grid head">
    <input type="checkbox" aria-label="全选" :checked="all" :indeterminate.prop="!!selected.size && !all"
      @change="selected = all ? new Set() : new Set(rows.map(e => e.id))" />
    <button v-for="(label, key) in columns" :key="key"
      @click="ascending = sort === key ? !ascending : key === 'name'; sort = key">
      {{ label }} <GfIcon v-if="sort === key" name="up" :size="13" :class="{ desc: !ascending }" />
    </button>
    <span>操作</span>
  </div>
  <div ref="scroller" class="rows" tabindex="0" aria-label="目录内容" @keydown="onKey"
    @scroll="top = scroller?.scrollTop ?? 0" @click.self="selected = new Set()">
    <div :style="{ height: rows.length * height + 'px' }">
      <div :style="{ transform: 'translateY(' + start * height + 'px)' }">
        <div v-for="(e, i) in visible" :key="e.id" class="grid row" :style="{ height: height + 'px' }"
          :class="{ picked: selected.has(e.id), over: target === e.id, cut: cut.includes(e.id) }"
          :data-folder="e.type === 'directory' ? e.id : undefined"
          draggable="true" @dragstart="emit('drag', $event, e)"
          @click="scroller?.focus({ preventScroll: true }); pick(start + i, $event)"
          @dblclick="emit('open', e)" @contextmenu.prevent.stop="emit('menu', $event, e)">
          <input type="checkbox" :aria-label="'选择 ' + e.name" :checked="selected.has(e.id)"
            @dblclick.stop @click.stop="pick(start + i, $event, true)" />
          <div class="name">
            <span v-if="e.type === 'directory'" class="folder"><GfIcon name="folder" :size="24" /></span>
            <span v-else class="ftype" :class="'ftype--' + fileTypeOf(e.name).tone"
              :title="fileTypeOf(e.name).label">{{ fileTypeOf(e.name).tag }}</span>
            <div class="title">
              <span :title="e.name">
                <template v-for="(part, n) in segments(e.name)" :key="n">
                  <mark v-if="part.hit" class="hit">{{ part.text }}</mark>
                  <template v-else>{{ part.text }}</template>
                </template>
              </span>
              <button v-if="e.path" class="location" @dblclick.stop @click.stop="emit('locate', e.parent)"
                :title="e.path.slice(0,-1).map(n => n.name || '根目录').join(' / ')">
                {{ e.path.slice(0,-1).map(n => n.name || '根目录').join(' / ') }}
              </button>
            </div>
          </div>
          <span class="mono">{{ e.type === 'file' ? formatSize(e.size) : '—' }}</span>
          <span class="mono">{{ formatTime(e.mtime) }}</span>
          <div class="acts" @click.stop @dblclick.stop>
            <button title="打开" :aria-label="'打开 ' + e.name" @click="emit('open', e)"><GfIcon name="external" :size="16" /></button>
            <button title="提取" :aria-label="'提取 ' + e.name" @click="emit('extract', e)"><GfIcon name="extract" :size="16" /></button>
            <button title="更多操作" :aria-label="'更多操作 ' + e.name" @click="emit('menu', $event, e)">
              <GfIcon name="more" :size="17" :stroke-width="3" />
            </button>
          </div>
        </div>
      </div>
    </div>
    <slot v-if="!rows.length" />
  </div>
</template>

<style scoped>
.grid { display:grid; grid-template-columns: 18px minmax(0,1fr) 82px 125px 90px; align-items:center; gap:12px; padding:0 18px; }
.head { height:36px; flex:none; padding-right:28px; color:var(--ink-2); font-size:12px; border-block:1px solid var(--line); }
.head > span { text-align:center; }
.rows { flex:1; min-height:0; overflow:auto; scrollbar-gutter:stable; outline:none; }
.rows:focus-visible { box-shadow:inset 0 0 0 1px var(--brass); }
.row { border-bottom:1px solid var(--hair); user-select:none; }
.row:hover, button:hover { background:var(--raised); color:var(--ink); }
.row.picked { background:color-mix(in srgb,var(--brass) 12%,var(--panel)); }
.row.over { outline:1px solid var(--brass); outline-offset:-1px; }
.cut .name { opacity:.55; }
input { accent-color:var(--brass); width:14px; height:14px; cursor:pointer; }
button { background:none; border:0; font:inherit; color:inherit; display:flex; align-items:center; gap:4px; cursor:pointer; }
button:focus-visible { outline:1px solid var(--brass); }
.desc { transform:rotate(180deg); }
.acts, .name { display:flex; align-items:center; min-width:0; }
.acts button { width:30px; height:29px; justify-content:center; color:var(--ink-2); border-radius:var(--r-1); }
.acts button:hover { color:var(--brass); background:var(--panel); }
.name { gap:9px; font-size:13px; }
.folder { display:grid; place-items:center; flex:none; width:34px; color:var(--brass); }
.folder svg { fill:color-mix(in srgb,var(--brass) 17%,transparent); }
.title { min-width:0; }
.title span, .location { display:block; white-space:nowrap; overflow:hidden; text-overflow:ellipsis; max-width:100%; }
.location { font-size:11px; color:var(--ink-2); }
.location:hover { text-decoration:underline; }
.mono { font-size:11.5px; color:var(--ink-2); }
.ftype {
  display: inline-grid;
  place-items: center;
  min-width: 34px;
  height: 16px;
  padding: 0 4px;
  flex: none;
  font-family: var(--font-mono);
  font-size: 9px;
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


</style>
