import type { Palette, Theme } from '../../type'

const PALETTES: Palette[] = ['steel', 'rose', 'celadon']

export function normalizePalette(value: unknown): Palette {
  return PALETTES.includes(value as Palette) ? (value as Palette) : 'steel'
}

export function normalizeTheme(value: unknown): Theme {
  return value === 'dark' ? 'dark' : 'light'
}

/** Switches <html> between paper/steel modes and applies the colour palette. */
export function applyTheme(theme: Theme, palette: Palette = 'steel'): void {
  const root = document.documentElement
  root.classList.toggle('dark', normalizeTheme(theme) === 'dark')
  root.dataset.palette = normalizePalette(palette)
}
