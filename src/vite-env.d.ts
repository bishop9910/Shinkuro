/// <reference types="vite/client" />

declare module '*.vue' {
  import type { DefineComponent } from 'vue'
  const component: DefineComponent<{}, {}, any>
  export default component
}

interface Window {
  // expose in the `electron/preload/index.ts`
  ipcRenderer: import('electron').IpcRenderer & {
    onVaultEvent(channel: 'vault:progress' | 'vault:auto-locked', listener: (payload: unknown) => void): () => void
    pathForFile(file: unknown): string
  }
}
