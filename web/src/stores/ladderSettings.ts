import { create } from 'zustand'
import { http } from '../api/http'

/**
 * Ladder kullanıcı ayarları (sunucuda, user_settings):
 *  - ladderQty: sembol başına 4 hazır miktar
 *  - ladderRecent: son kullanılan semboller (en yeni başta)
 */
export const DEFAULT_QTYS = [1, 5, 10, 50]
const MAX_RECENT = 15

interface LadderSettingsState {
  qtys: Record<string, number[]>
  recent: string[]
  loaded: boolean
  load: () => Promise<void>
  setQtys: (symbol: string, q: number[]) => void
  touchRecent: (symbol: string) => void
}

function save(key: string, value: unknown) {
  http.put(`/api/settings/${key}`, value).catch((e) => console.warn(`${key} kaydedilemedi`, e))
}

export const useLadderSettings = create<LadderSettingsState>((set, get) => ({
  qtys: {},
  recent: [],
  loaded: false,

  load: async () => {
    if (get().loaded) return
    set({ loaded: true })
    const [q, r] = await Promise.all([
      http.get<Record<string, number[]> | undefined>('/api/settings/ladderQty').catch(() => undefined),
      http.get<string[] | undefined>('/api/settings/ladderRecent').catch(() => undefined),
    ])
    set({ qtys: q && typeof q === 'object' ? q : {}, recent: Array.isArray(r) ? r : [] })
  },

  setQtys: (symbol, q) => {
    const qtys = { ...get().qtys, [symbol]: q }
    set({ qtys })
    save('ladderQty', qtys)
  },

  touchRecent: (symbol) => {
    const cur = get().recent
    if (cur[0] === symbol) return
    const recent = [symbol, ...cur.filter((s) => s !== symbol)].slice(0, MAX_RECENT)
    set({ recent })
    save('ladderRecent', recent)
  },
}))
