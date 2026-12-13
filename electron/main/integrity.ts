import { execFileSync } from 'node:child_process'

/** Windows 进程令牌的完整性级别，例：Low / Medium / High。 */
export function integrityLevel(): string {
  if (process.platform !== 'win32') return 'n/a'
  try {
    const out = execFileSync('whoami', ['/groups'], { encoding: 'utf8', windowsHide: true })
    const m = /Mandatory Label\\(\w+) Mandatory Level/.exec(out)
    return m ? m[1] : 'unknown'
  } catch {
    return 'unknown'
  }
}

/**
 * 低完整性进程（沙箱里的 pnpm dev）能读但写不了 Medium 级的桌面/文档目录，
 * 原生保存对话框会直接拒绝——启动时把这件事说清楚，比让用户猜权限强。
 */
export function isLowIntegrity(): boolean {
  const level = integrityLevel()
  return level === 'Low' || level === 'Untrusted'
}
