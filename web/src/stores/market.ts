import { useSyncExternalStore } from 'react'
import { create } from 'zustand'
import { http } from '../api/http'
import type { PairRow, PairTick, SymbolInfo } from '../api/types'

type TickListener = (ticks: PairTick[]) => void

interface MarketState {
  /** İlk yüklemedeki pair listesi (yapısal değişimde güncellenir; tick'lerde değil). */
  rows: PairRow[]
  loaded: boolean
  error: string | null
  /** orderbookId → sembol tanımı (kontrat büyüklüğü, fiyat çarpanı) */
  symbols: Map<number, SymbolInfo>
  loadPairs: () => Promise<void>
  loadSymbols: () => Promise<void>
  /**
   * Tick'ler React state'ine yazılmaz (her 200 ms'de yüzlerce satırın yeniden
   * render edilmesini önlemek için). Grid'ler subscribeTicks, tekil bileşenler usePairTick ile dinler.
   */
  applyTicks: (ticks: PairTick[]) => void
  subscribeTicks: (fn: TickListener) => () => void
  /** Bir pair'in en güncel değeri */
  getLast: (pairId: number) => PairTick | undefined
}

const last = new Map<number, PairTick>()
const listeners = new Set<TickListener>()
const pairListeners = new Map<number, Set<() => void>>()

export const useMarket = create<MarketState>((set) => ({
  rows: [],
  loaded: false,
  error: null,
  symbols: new Map(),

  loadPairs: async () => {
    try {
      const rows = await http.get<PairRow[]>('/api/market/pairs')
      for (const r of rows) last.set(r.pairId, r.last)
      set({ rows, loaded: true, error: null })
      pairListeners.forEach((set) => set.forEach((fn) => fn()))
    } catch (e) {
      set({ error: (e as Error).message, loaded: true })
    }
  },

  loadSymbols: async () => {
    try {
      const list = await http.get<SymbolInfo[]>('/api/market/symbols')
      set({ symbols: new Map(list.map((s) => [s.orderbookId, s])) })
    } catch (e) {
      console.warn('Sembol listesi alınamadı', e)
    }
  },

  applyTicks: (ticks) => {
    for (const t of ticks) {
      last.set(t.pairId, t)
      pairListeners.get(t.pairId)?.forEach((fn) => fn())
    }
    listeners.forEach((fn) => fn(ticks))
  },

  subscribeTicks: (fn) => {
    listeners.add(fn)
    return () => listeners.delete(fn)
  },

  getLast: (pairId) => last.get(pairId),
}))

/** Tek bir pair'in son tick'ine abone olur; yalnızca o pair değişince yeniden render eder. */
export function usePairTick(pairId: number | undefined): PairTick | undefined {
  return useSyncExternalStore(
    (cb) => {
      if (pairId == null) return () => {}
      let s = pairListeners.get(pairId)
      if (!s) pairListeners.set(pairId, (s = new Set()))
      s.add(cb)
      return () => s!.delete(cb)
    },
    () => (pairId == null ? undefined : last.get(pairId)),
  )
}

/** Pair görüntü adı: "AKBNK 12" (spot sembolü + vade ayı) — eski client ile aynı biçim. */
export function pairDisplayName(r: Pick<PairRow, 'spotSymbol' | 'futureExpireDate'>) {
  const sym = r.spotSymbol.replace(/\.E$/, '').replace(/^F_/, '')
  if (!r.futureExpireDate) return sym
  const m = new Date(r.futureExpireDate).getMonth() + 1
  return `${sym} ${String(m).padStart(2, '0')}`
}

/** Spot sembol adlarını emir/pozisyon kayıtlarıyla eşleştirmek için normalize eder (".E" eki atılır). */
export const normSymbol = (s: string) => s.replace(/\.E$/, '')
