import assert from 'node:assert/strict'
import { spawnSync } from 'node:child_process'
import { mkdtempSync, readFileSync, writeFileSync, rmSync, renameSync, existsSync, readdirSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { fileURLToPath } from 'node:url'

const exe = fileURLToPath(new URL('../build/vault_backend' + (process.platform === 'win32' ? '.exe' : ''), import.meta.url))
const dir = mkdtempSync(join(tmpdir(), 'shinkuro-storage-'))
const path = join(dir, 'test.vault')
function run(...commands) {
  const input = commands.map(([method, params], id) => JSON.stringify({ id, method, params })).join('\n') + '\n'
  const p = spawnSync(exe, { input, encoding: 'utf8', env: { ...process.env, SHINKURO_TEMP_DIR: dir } })
  assert.equal(p.status, 0, p.error?.message ?? p.stderr)
  const results = p.stdout.trim().split('\n').map(line => JSON.parse(line)).filter(r => !r.progress)
  assert.equal(results.length, commands.length)
  results.forEach(({ id, ok, error }, i) => {
    assert.equal(id, i)
    assert.equal(ok ? 'OK' : error.code, commands[i][2] ?? 'OK', commands[i][0] + ' ' + JSON.stringify(error))
  })
  return results.map(r => r.result)
}

try {
  const names = ['a.txt', 'b.txt', 'c.txt', 'd.txt']
  const add = names.map((name, i) => {
    const src = join(dir, name)
    writeFileSync(src, Buffer.alloc([0, 100, 1048900, 48][i], i))
    return ['add', { src }]
  })
  const open = ['open', { path, password: 'new' }]
  const extract = name => ['extract_to', { name, dest: join(dir, 'out-' + name) }]
  run(['create', { path, password: 'old' }], ...add.slice(0, 3), ['delete', { name: names[1] }], add[3],
    ['change_password', { old_password: 'old', new_password: 'new' }], extract(names[2]))
  const kept = [names[0], names[2], names[3]]
  const [, , list] = run(['open', { path, password: 'old' }, 'WRONG_PASSWORD'], open, ['list'], ...kept.map(extract))
  assert.equal(list.free_bytes, 0)
  for (const name of kept) assert.deepEqual(readFileSync(join(dir, 'out-' + name)), readFileSync(join(dir, name)))
  console.log('Fragmented password change PASS')

  const idx = path + '.idx'
  const previous = [readFileSync(path), readFileSync(idx)]
  assert.equal(previous[1].subarray(0, 8).toString(), 'SKIDX003')
  run(open, ['change_password', { old_password: 'new', new_password: 'next' }])
  const updated = [readFileSync(path), readFileSync(idx)]
  const renames = [[path, path + '.old'], [idx, idx + '.old'], [path + '.tmp', path], [idx + '.tmp', idx]]
  for (let step = 0; step <= renames.length; step++) {
    for (const [i, target] of [path, idx].entries()) {
      writeFileSync(target, previous[i])
      writeFileSync(target + '.tmp', updated[i])
    }
    for (const [src, dst] of renames.slice(0, step)) renameSync(src, dst)
    run(step === 4 ? ['open', { path, password: 'next' }] : open, ...kept.map(extract))
    for (const name of kept) assert.deepEqual(readFileSync(join(dir, 'out-' + name)), readFileSync(join(dir, name)))
    for (const file of [path, idx]) {
      assert.equal(existsSync(file + '.old'), false)
      assert.equal(existsSync(file + '.tmp'), false)
    }
  }
  console.log('Pair replacement recovery PASS')

  const damaged = Buffer.from(previous[0])
  damaged[damaged.length - 1] ^= 1
  writeFileSync(path, damaged)
  writeFileSync(idx, previous[1])
  const dest = join(dir, 'existing.txt')
  writeFileSync(dest, 'keep me')
  run(open, ['extract_to', { name: names[3], dest }, 'CORRUPT'],
    ['extract_to', { name: names[0], dest: idx }, 'INVALID'])
  assert.equal(readFileSync(dest, 'utf8'), 'keep me')
  assert(!readdirSync(dir).some(file => file.endsWith('.tmp')))
  console.log('Failed export preserves destination PASS')
} finally {
  rmSync(dir, { recursive: true, force: true })
}
