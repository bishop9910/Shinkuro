// pnpm exec vite build, then pnpm exec electron electron/tests/vault-ipc.cjs --browser
const { ipcMain, dialog } = require('electron')
const fs = require('node:fs')
const path = require('node:path')
const assert = require('node:assert/strict')
const crypto = require('node:crypto')
const pause = ms => new Promise(resolve => setTimeout(resolve, ms))

module.exports = async function testBrowser(win, root, temp) {
  const out = path.join(root, '.tmp', 'directory-ui')
  fs.mkdirSync(out, { recursive: true })
  const run = js => win.webContents.executeJavaScript(js)
  async function wait(js) {
    for (let n = 0; n < 100; n++) {
      if (await run("Boolean(" + js + ")")) return
      await pause(50)
    }
    throw Error(js + ' timed out: ' + await run('document.body.innerText.slice(0,500)'))
  }
  const shots = []
  async function capture(name) {
    await run('document.getAnimations().forEach(a => { if (a.effect?.getTiming().iterations === 1) a.finish() })')
    await pause(360)
    win.webContents.invalidate()
    await win.capturePage()
    await pause(650)
    const shot = await win.capturePage()
    fs.writeFileSync(path.join(out, name + '.png'), shot.toPNG())
    shots.push({ name, size: shot.getSize() })
  }
  ipcMain.handle('get-env', () => ({}))
  ipcMain.handle('get-config', () => ({ theme: 'light', palette: 'steel', idleLockMinutes: 20 }))
  ipcMain.handle('get-version', () => 'test')
  ipcMain.handle('get-app-name', () => 'Shinkuro')
  const vault = path.join(temp, '个人资料.vault')
  const sources = ['工作文档', '旅行计划', '私人照片', '银行对账单.pdf', '年度预算.xlsx', '备忘录.txt', '合同.pdf']
    .map((name, i) => {
      const file = path.join(temp, name)
      if (i < 3) fs.mkdirSync(file)
      else fs.writeFileSync(file, Buffer.alloc(i * 13575))
      return file
    })
  fs.writeFileSync(path.join(sources[0], '合同.pdf'), 'other')
  for (let i = 0; i < 130; i++) fs.writeFileSync(path.join(sources[2], i + '.png'), 'demo')
  const seed = await run(`(async () => {
    const api = window.ipcRenderer
    await api.invoke('vault:create', { path: ${JSON.stringify(vault)}, password: 'test' })
    return api.invoke('vault:importPaths', { parent: '1', paths: ${JSON.stringify(sources)} })
  })()`)
  assert.equal(seed.ok, true, JSON.stringify(seed))
  win.setContentSize(884, 590)
  await win.loadFile(path.join(root, 'dist', 'index.html'))
  await win.webContents.insertCSS('* { transition: none !important; animation: none !important; }')
  await wait("document.querySelectorAll('.row').length === 7 && !document.querySelector('.view-enter-active')")
  await run(`
    window.$ = selector => document.querySelector(selector)
    window.button = (text, scope='body') => Array.from($(scope).querySelectorAll('button')).find(b => b.textContent.trim() === text).click()
    window.input = (sel, text) => { $(sel).value=text; $(sel).dispatchEvent(new Event('input',{bubbles:true})) }
    window.key = (key, ctrlKey=false) => window.dispatchEvent(new KeyboardEvent('keydown',{key,ctrlKey}))
    window.row = name => Array.from(document.querySelectorAll('.row')).find(r => r.querySelector('.title span').textContent.trim() === name)
    window.enter = name => row(name).dispatchEvent(new MouseEvent('dblclick',{bubbles:true})); void 0
  `)
  await wait("$('.bar__name').textContent === '个人资料.vault'")
  await capture('root')
  await run("button('新建文件夹','.tools')")
  await wait("$('.gf-dlg input')")
  await run("input('.gf-dlg input','新项目')")
  await run("button('创建','.gf-dlg')")
  await wait("row('新项目') && !$('.gf-dlg')")
  await run("row('新项目').click(); key('F2')")
  await wait("$('.gf-dlg input')")
  await run("input('.gf-dlg input','归档')")
  await run("button('保存','.gf-dlg')")
  await wait("row('归档') && !$('.gf-dlg')")
  await run("row('备忘录.txt').click(); key('x',true); enter('归档')")
  await wait("$('.crumbs').textContent.includes('归档')")
  await run("key('v',true)")
  await wait("row('备忘录.txt')")
  await run("$('.search select').selectedIndex=1; $('.search select').dispatchEvent(new Event('change')); input('.search input','合同')")
  await wait("document.querySelectorAll('.location').length === 2")
  await run("document.documentElement.classList.add('dark'); document.documentElement.dataset.palette='celadon'")
  win.setContentSize(1152, 720)
  await wait("$('.branch.active')?.textContent.includes('归档')")
  await capture('search')
  await run("key('Escape'); button('根目录','.crumbs')")
  await wait("row('私人照片')")
  await run("enter('私人照片')")
  await wait("row('0.png')")
  assert(await run("document.querySelectorAll('.row').length < 40"))
  await run("$('.rows').scrollTop = 10000")
  await wait("row('129.png')")
  await run("button('根目录','.crumbs')")
  await wait("row('归档')")
  await run("row('银行对账单.pdf').click()")
  await run("button('移动到','.tools')")
  await wait("$('.destination') && $('.destination').textContent.includes('旅行计划')")
  await run("button('旅行计划','.destination')")
  await capture('move')
  await run("button('移动','.gf-dlg')")
  await wait("row('归档') && !row('银行对账单.pdf') && !$('.gf-dlg')")
  await run(`{
    const dataTransfer = new DataTransfer()
    for (const [name, type] of [['年度预算.xlsx','dragstart'],['旅行计划','dragover'],['旅行计划','drop']])
      row(name).dispatchEvent(new DragEvent(type,{bubbles:true,cancelable:true,dataTransfer}))
  }`)
  await wait("row('归档') && !row('年度预算.xlsx')")
  await run("enter('旅行计划')")
  await wait("row('银行对账单.pdf') && row('年度预算.xlsx')")
  await run("button('根目录','.crumbs')")
  await wait("row('归档')")
  await run("row('归档').dispatchEvent(new MouseEvent('contextmenu',{bubbles:true,clientX:400,clientY:300}))")
  await wait("$('.popup')")
  await run("button('删除','.popup')")
  await wait("$('.gf-dlg')")
  await run("button('删除','.gf-dlg')")
  await wait("row('合同.pdf') && !row('归档') && !$('.gf-dlg')")
  const sample = path.join(temp, '项目资料')
  fs.mkdirSync(sample)
  fs.writeFileSync(path.join(sample, 'notes.txt'), 'round trip')
  const dest = fs.mkdtempSync(path.join(temp, 'export-'))
  dialog.showOpenDialog = async () => ({ canceled: false, filePaths: [sample] })
  await run("button('导入文件夹','.tools')")
  await wait("row('项目资料')")
  dialog.showOpenDialog = async () => ({ canceled: false, filePaths: [dest] })
  await run("row('项目资料').querySelector('[title=提取]').click()")
  await wait("!$('.body').inert")
  assert.equal(fs.readFileSync(path.join(dest, '项目资料', 'notes.txt'), 'utf8'), 'round trip')
  await run("button('锁定','.bar')")
  await wait("!$('.vault')")
  const hashes = {}
  for (const file of ['src/components/VaultBrowser.vue','src/components/VaultActions.vue','src/components/FolderTree.vue',
    'src/components/VaultRows.vue','src/components/ui/GfIcon.vue','src/scripts/useDirectory.ts',
    'src/scripts/file-format.ts','src/assets/style/base.css']) {
    hashes[file] = crypto.createHash('sha256').update(fs.readFileSync(path.join(root,file))).digest('hex')
  }
  fs.writeFileSync(path.join(out,'checks.json'), JSON.stringify({ shots, hashes, electron:process.versions.electron,
    baseline:'Shinkuro tokens', passed:['mkdir','rename','cut-paste','search duplicates','virtual scrolling','move dialog','drag-and-drop','folder import/export','delete','lock'] }, null, 2))
  console.log('Vault browser PASS')
}
