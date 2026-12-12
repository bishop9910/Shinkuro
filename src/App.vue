<script setup lang="ts">
import { onMounted, ref } from 'vue'
import VaultHome from './components/VaultHome.vue'
import VaultBrowser from './components/VaultBrowser.vue'
import GfToasts from './components/ui/GfToasts.vue'
import { isOpen } from './scripts/ipc/vault'
import { GetConfigSafe } from './scripts/ipc/config'
import { applyTheme } from './scripts/theme'

const vaultOpen = ref(false)
const vaultPath = ref('')
const ready = ref(false)

onMounted(async () => {
  try {
    const config = await GetConfigSafe()
    applyTheme(config?.theme === 'dark' ? 'dark' : 'light')
  } catch {
    applyTheme('light')
  }

  try {
    const state = await isOpen()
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
</script>

<template>
  <div class="app">
    <Transition name="view" mode="out-in">
      <VaultHome v-if="!vaultOpen" key="home" @opened="onOpened" />
      <VaultBrowser v-else key="vault" :path="vaultPath" @locked="onLocked" />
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
