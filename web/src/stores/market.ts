import { create } from 'zustand'
import { http } from '../api/http'
import type { PairRow, PairTick } from '../api/types'

type TickListener = (ticks: PairTick[]) => void

interface MarketState {
  /** İlk yüklemedeki pair listesi (yapısal değişimde güncellenir; tick'lerde değil). */
  rows: PairRow[]
  loaded: boolean
  error: string | null
  loadPairs: () => Promise<void>
  /**
   * Tick'ler React state'ine yazılmaz (her 200 ms'de yüzlerce satırın yeniden
   * render edilmesini önlemek için). Grid'ler subscribeTicks ile doğrudan dinler.
   */
  applyTicks: (ticks: PairTick[]) => void
  subscribeTicks: (fn: TickListener) => () => void
  /** Bir pair'in en güncel değeri (panel açılışında başlangıç değeri için). */
  getLast: (pairId: number) => PairTick | undefined
}

const last = new Map<number, PairTick>()
const listeners = new Set<TickListener>()

export const useMarket = create<MarketState>((set) => ({
  rows: [],
  loaded: false,
  error: null,

  loadPairs: async () => {
    try {
      const rows = await http.get<PairRow[]>('/api/market/pairs')
      for (const r of rows) last.set(r.pairId, r.last)
      set({ rows, loaded: true, error: null })
    } catch (e) {
      set({ error: (e as Error).message, loaded: true })
    }
  },

  applyTicks: (ticks) => {
    for (const t of ticks) last.set(t.pairId, t)
    listeners.forEach((fn) => fn(ticks))
  },

  subscribeTicks: (fn) => {
    listeners.add(fn)
    return () => listeners.delete(fn)
  },

  getLast: (pairId) => last.get(pairId),
}))
