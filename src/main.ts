import { createApp } from 'vue'
import App from './App.vue'
import './assets/style/base.css'
import { Init } from './scripts/ipc'
import { GetConfigSafe } from './scripts/ipc/config'
import { applyTheme } from './scripts/theme'

async function bootstrap(): Promise<void> {
  // 先定主题，再挂载，避免首帧闪白；读取失败时退回浅色，保证界面能挂载
  let theme: 'light' | 'dark' = 'light'
  try {
    const config = await GetConfigSafe()
    theme = config?.theme === 'dark' ? 'dark' : 'light'
  } catch {
    theme = 'light'
  }
  applyTheme(theme)

  createApp(App).mount('#app')
  Init()
  document.getElementById('boot')?.remove()
}

void bootstrap()
