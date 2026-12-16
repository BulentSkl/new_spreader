import { create } from 'zustand'
import { http } from '../api/http'

/**
 * Görünüm teması (tt-themes.css). Seçim kullanıcı ayarı olarak sunucuda (settings/theme) saklanır;
 * giriş ekranı ve ilk boyama için son seçim cihazda da tutulur.
 */
export const THEMES = [
  { id: 'ttklasik', label: 'TT Klasik', dark: false },
  { id: 'ttdark', label: 'TT Dark', dark: true },
  { id: 'siyah', label: 'Siyah', dark: true },
  { id: 'beyaz', label: 'Beyaz', dark: false },
  { id: 'koyu', label: 'Gece', dark: true },
  { id: 'kontrast', label: 'Yüksek kontrast', dark: true },
] as const

export type ThemeId = (typeof THEMES)[number]['id']

export const DEFAULT_THEME: ThemeId = 'ttdark'
const LOCAL_KEY = 'spread.theme'

const isTheme = (v: unknown): v is ThemeId => THEMES.some((t) => t.id === v)
export const isDarkTheme = (id: ThemeId) => THEMES.find((t) => t.id === id)!.dark

/**
 * Bir belgenin kök elemanına tema sınıfını ve AG Grid'in açık/koyu modunu uygular.
 * Pop-out pencereler ayrı belgedir: dockview stil sayfalarını kopyalar ama kök sınıfını kopyalamaz,
 * bu yüzden onlara da ayrıca uygulanır (Workspace).
 */
export function applyThemeTo(doc: Document, id: ThemeId) {
  const root = doc.documentElement
  for (const t of THEMES) root.classList.remove(`th-${t.id}`)
  root.classList.add(`th-${id}`)
  // AG Grid colorSchemeVariable bu özniteliği okur
  doc.body.dataset.agThemeMode = isDarkTheme(id) ? 'dark' : 'light'
}

function apply(id: ThemeId) {
  applyThemeTo(document, id)
  try {
    localStorage.setItem(LOCAL_KEY, id)
  } catch {
    /* depolama kapalı olabilir */
  }
}

function initial(): ThemeId {
  try {
    const v = localStorage.getItem(LOCAL_KEY)
    if (isTheme(v)) return v
  } catch {
    /* yok say */
  }
  return DEFAULT_THEME
}

interface ThemeState {
  theme: ThemeId
  /** Sunucudaki kullanıcı ayarını yükler (oturum açılınca). */
  load: () => Promise<void>
  set: (id: ThemeId) => void
}

export const useTheme = create<ThemeState>((set) => {
  const first = initial()
  apply(first)
  return {
    theme: first,

    load: async () => {
      try {
        const v = await http.get<unknown>('/api/settings/theme')
        const id = isTheme(v) ? v : DEFAULT_THEME
        apply(id)
        set({ theme: id })
      } catch (e) {
        console.warn('Tema ayarı alınamadı', e)
      }
    },

    set: (id) => {
      apply(id)
      set({ theme: id })
      void fetch('/api/settings/theme', {
        method: 'PUT',
        credentials: 'same-origin',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(id),
      }).catch((e) => console.warn('Tema kaydedilemedi', e))
    },
  }
})
