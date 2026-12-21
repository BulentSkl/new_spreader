import { create } from 'zustand'
import { http } from '../api/http'
import { onReconnected, onServerEvent } from '../api/hub'
import type { AccountSnapshot, Margin, Order, PairPosition, StopOrder, SymbolPosition, Ticket } from '../api/types'
import { notify } from './notify'

/** Bir hesabın canlı durumu. Map'ler her değişimde yeni nesneyle değiştirilir (React seçicileri için). */
export interface AccountData {
  loaded: boolean
  loading: boolean
  error: string | null
  tickets: Map<number, Ticket>
  orders: Map<string, Order>
  pairPositions: Map<number, PairPosition>
  symbolPositions: Map<string, SymbolPosition>
  margins: Map<string, Margin>
  stopOrders: Map<number, StopOrder>
}

const empty = (): AccountData => ({
  loaded: false,
  loading: false,
  error: null,
  tickets: new Map(),
  orders: new Map(),
  pairPositions: new Map(),
  symbolPositions: new Map(),
  margins: new Map(),
  stopOrders: new Map(),
})

export const symKey = (p: Pick<SymbolPosition, 'symbol' | 'market'>) => `${p.market}|${p.symbol}`

export const DONE_TICKET = new Set(['Filled', 'Canceled', 'Cancelled', 'Rejected', 'Done'])
export const isOrderDone = (o: Order) => o.leavesQty <= 0
/** Emir zinciri anahtarı: düzeltmede orderToken değişir, origOrderToken sabit kalır (DB de bununla tutuyor). */
export const orderKey = (o: Pick<Order, 'orderToken' | 'origOrderToken'>) => o.origOrderToken || o.orderToken

interface AccountState {
  userId: number | null
  selectedId: number | null
  data: Record<number, AccountData>
  init: (userId: number, accountIds: number[]) => void
  select: (id: number) => void
  load: (id: number) => Promise<void>
}

const storageKey = (uid: number) => `sp.account.${uid}`

export const useAccounts = create<AccountState>((set, get) => {
  /** Yüklenmiş bir hesabın verisini günceller; yüklenmemişse yoksayar (snapshot zaten içerecek). */
  function patch(accountId: number, fn: (d: AccountData) => Partial<AccountData>) {
    const d = get().data[accountId]
    if (!d?.loaded) return
    set({ data: { ...get().data, [accountId]: { ...d, ...fn(d) } } })
  }

  function upsert<K, V>(m: Map<K, V>, k: K, v: V) {
    const n = new Map(m)
    n.set(k, v)
    return n
  }

  // ---- canlı olaylar ----
  onServerEvent('ticket', (t) => {
    const prev = get().data[t.accountId]?.tickets.get(t.ticketId)
    patch(t.accountId, (d) => ({ tickets: upsert(d.tickets, t.ticketId, t) }))
    if (t.status === 'Rejected' && prev?.status !== 'Rejected')
      notify('error', `Ticket reddedildi: ${t.ticker} ${t.side} ${t.quantity}`, t.reason)
  })
  onServerEvent('order', (o) => patch(o.accountId, (d) => ({ orders: upsert(d.orders, orderKey(o), o) })))
  onServerEvent('pairPosition', (p) => patch(p.accountId, (d) => ({ pairPositions: upsert(d.pairPositions, p.pairId, p) })))
  onServerEvent('symbolPositions', (list) => {
    if (!list.length) return
    patch(list[0].accountId, (d) => {
      const m = new Map(d.symbolPositions)
      for (const s of list) {
        if (s.openQty === 0) m.delete(symKey(s))
        else m.set(symKey(s), s)
      }
      return { symbolPositions: m }
    })
  })
  onServerEvent('margin', (m) => patch(m.accountID, (d) => ({ margins: upsert(d.margins, m.channelName, m) })))
  onServerEvent('stopOrder', (s) => patch(s.accountId, (d) => ({ stopOrders: upsert(d.stopOrders, s.stopOrderId, s) })))
  onServerEvent('positionsReloaded', (accountId) => void get().load(accountId))
  onReconnected(() => {
    for (const id of Object.keys(get().data)) void get().load(Number(id))
  })

  return {
    userId: null,
    selectedId: null,
    data: {},

    init: (userId, accountIds) => {
      let saved: number | null = null
      try {
        saved = Number(localStorage.getItem(storageKey(userId))) || null
      } catch {
        /* yoksay */
      }
      const selectedId = saved && accountIds.includes(saved) ? saved : (accountIds[0] ?? null)
      set({ userId, selectedId, data: {} })
      if (selectedId != null) void get().load(selectedId)
    },

    select: (id) => {
      set({ selectedId: id })
      const uid = get().userId
      try {
        if (uid != null) localStorage.setItem(storageKey(uid), String(id))
      } catch {
        /* yoksay */
      }
      if (!get().data[id]?.loaded) void get().load(id)
    },

    load: async (id) => {
      const cur = get().data[id] ?? empty()
      set({ data: { ...get().data, [id]: { ...cur, loading: true } } })
      try {
        const s = await http.get<AccountSnapshot>(`/api/accounts/${id}/snapshot`)
        const d: AccountData = {
          loaded: true,
          loading: false,
          error: null,
          tickets: new Map(s.tickets.map((t) => [t.ticketId, t])),
          orders: new Map(s.orders.map((o) => [orderKey(o), o])),
          pairPositions: new Map(s.pairPositions.map((p) => [p.pairId, p])),
          symbolPositions: new Map(s.symbolPositions.filter((p) => p.openQty !== 0).map((p) => [symKey(p), p])),
          margins: new Map(s.margins.map((m) => [m.channelName, m])),
          stopOrders: new Map(s.stopOrders.map((x) => [x.stopOrderId, x])),
        }
        set({ data: { ...get().data, [id]: d } })
      } catch (e) {
        set({ data: { ...get().data, [id]: { ...cur, loading: false, error: (e as Error).message } } })
      }
    },
  }
})

/** Seçili hesabın verisi (yoksa boş). */
export function useSelectedAccountData(): [number | null, AccountData] {
  const id = useAccounts((s) => s.selectedId)
  const d = useAccounts((s) => (id != null ? s.data[id] : undefined))
  return [id, d ?? EMPTY]
}
const EMPTY = empty()
