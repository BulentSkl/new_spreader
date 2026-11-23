import { create } from 'zustand'
import { http } from '../api/http'

/**
 * Kullanıcı ayarları sunucuda (user_settings) saklanır; her lokasyonda aynıdır.
 * Anahtar başına bir JSON değer.
 */

/** Pair bazlı emir limitleri (eski client'taki "order_prop_defaults"). */
export interface OrderProps {
  /** Maks. vadeli alış miktarı (mbfq) */
  maxFutBuy: number
  /** Maks. vadeli satış miktarı (msfq) */
  maxFutSell: number
  /** MM time-in-force (mmtif) */
  mmTif: number
}

interface SettingsState {
  orderProps: Record<number, OrderProps>
  loaded: boolean
  load: () => Promise<void>
  setOrderProps: (pairId: number, p: OrderProps) => Promise<void>
}

export const useSettings = create<SettingsState>((set, get) => ({
  orderProps: {},
  loaded: false,

  load: async () => {
    try {
      const v = await http.get<Record<number, OrderProps> | undefined>('/api/settings/orderProps')
      set({ orderProps: v ?? {}, loaded: true })
    } catch (e) {
      console.warn('Ayarlar alınamadı', e)
      set({ loaded: true })
    }
  },

  setOrderProps: async (pairId, p) => {
    const next = { ...get().orderProps, [pairId]: p }
    set({ orderProps: next })
    await fetch('/api/settings/orderProps', {
      method: 'PUT',
      credentials: 'same-origin',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(next),
    })
  },
}))
