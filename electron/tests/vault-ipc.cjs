// Run with pnpm exec electron electron/tests/vault-ipc.cjs after building the backend.
const { app, BrowserWindow } = require('electron')
const ts = require('typescript')
const fs = require('node:fs')
const path = require('node:path')
const os = require('node:os')
const assert = require('node:assert/strict')

const root = path.resolve(__dirname, '../..')
const temp = fs.mkdtempSync(path.join(os.tmpdir(), 'shinkuro-ipc-'))
app.setPath('userData', temp)
app.disableHardwareAcceleration()
process.env.APP_ROOT = root
process.env.SHINKURO_TEMP_DIR = temp
delete process.env.VAULT_BACKEND_PATH

function compile(file, module = ts.ModuleKind.CommonJS) {
  return ts.transpileModule(fs.readFileSync(path.join(root, file), 'utf8'), {
    compilerOptions: { module, target: ts.ScriptTarget.ES2022, esModuleInterop: true },
  }).outputText
}

async function test() {
  for (const name of ['vault', 'autolock', 'config', 'io']) {
    fs.writeFileSync(path.join(temp, name + '.js'), compile('electron/main/' + name + '.ts'))
  }
  const preload = path.join(temp, 'preload.cjs')
  fs.writeFileSync(preload, compile('electron/preload/index.ts'))
  const backend = require(path.join(temp, 'vault.js'))
  backend.registerVaultIpc()
  const win = new BrowserWindow({ show: false, webPreferences: { sandbox: true, backgroundThrottling: false, preload } })
  try {
    await win.loadURL('about:blank')
    const api = compile('src/scripts/ipc/vault.ts', ts.ModuleKind.ESNext)
    const url = 'data:text/javascript;base64,' + Buffer.from(api).toString('base64')
    const vault = JSON.stringify(path.join(temp, 'test.vault'))
    const result = await win.webContents.executeJavaScript(`(async () => {
      const api = await import('${url}')
      await api.createVault(${vault}, 'test')
      const folder = await api.mkdir(api.ROOT_ID, '测试目录')
      const sub = await api.mkdir(folder.id, 'nested')
      await api.renameNode(sub.id, 'child')
      await api.moveNodes([sub.id], api.ROOT_ID)
      const listing = await api.listDirectory()
      const matches = await api.searchNodes({ parent: api.ROOT_ID, query: 'CHILD', recursive: true })
      await api.deleteNodes([folder.id])
      await api.lockVault()
      return [listing.entries.length, matches[0].id === sub.id, (await api.isOpen()).open]
    })()`)
    assert.deepEqual(result, [2, true, false])
    console.log('Electron directory IPC PASS')
    if (process.argv.includes('--browser')) {
      await require('./vault-browser.cjs')(win, root, temp)
    }
  } finally {
    backend.shutdownBackend()
    win.destroy()
  }
}

app.whenReady().then(test).then(() => app.exit(0), err => {
  console.error(err)
  app.exit(1)
})
