<script setup lang="ts">
import { onMounted, ref } from 'vue'
import VaultHome from './components/VaultHome.vue'
import VaultBrowser from './components/VaultBrowser.vue'
import GfToasts from './components/ui/GfToasts.vue'
import { isOpen } from './scripts/ipc/vault'
import { GetConfigSafe } from './scripts/ipc/config'
import { applyTheme, normalizePalette, normalizeTheme } from './scripts/theme'
import type { Config } from '../type'

const vaultOpen = ref(false)
const vaultPath = ref('')
const config = ref<Config>({ theme: 'light', palette: 'steel', idleLockMinutes: 20 })
const ready = ref(false)

onMounted(async () => {
  try {
    const loaded = await GetConfigSafe()
    if (loaded) config.value = loaded
    applyTheme(normalizeTheme(loaded?.theme), normalizePalette(loaded?.palette))
  } catch {
    applyTheme('light')
  }

  try {
    const state = await isOpen()
    vaultPath.value = state.path ?? ''
    vaultOpen.value = state.open
  } catch {
    vaultOpen.value = false
  }

  ready.value = true
  document.getElementById('boot')?.remove()
})

function onOpened(path: string): void {
  vaultPath.value = path
  vaultOpen.value = true
}

function onLocked(): void {
  vaultPath.value = ''
  vaultOpen.value = false
}

function onConfig(next: Config): void {
  config.value = next
  applyTheme(normalizeTheme(next.theme), normalizePalette(next.palette))
}
</script>

<template>
  <div class="app">
    <Transition name="view" mode="out-in">
      <VaultHome v-if="!vaultOpen" key="home" @opened="onOpened" @config="onConfig" />
      <VaultBrowser
        v-else
        key="vault"
        :path="vaultPath"
        :config="config"
        @locked="onLocked"
        @config="onConfig"
      />
    </Transition>
    <GfToasts />
  </div>
</template>

<style scoped>
.app {
  height: 100%;
}

.view-enter-active,
.view-leave-active {
  transition:
    opacity 180ms var(--ease),
    transform 180ms var(--ease);
}

.view-enter-from {
  opacity: 0;
  transform: translateY(4px);
}

.view-leave-to {
  opacity: 0;
  transform: translateY(-4px);
}
</style>
