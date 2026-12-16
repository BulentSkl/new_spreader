import { create } from 'zustand'
import { http } from '../api/http'
import { onReconnected, onServerEvent } from '../api/hub'
import type { BotJob } from '../api/types'

/** Hesap başına botlar (iptal edilmemiş). Canlı 'job' olaylarıyla güncellenir. */
interface BotsState {
  byAccount: Record<number, Map<number, BotJob>>
  loading: Record<number, boolean>
  error: Record<number, string | null>
  load: (accountId: number) => Promise<void>
}

export const useBots = create<BotsState>((set, get) => {
  onServerEvent('job', (j) => {
    const m = get().byAccount[j.accountID]
    if (!m) return // hesap yüklenmemiş: yüklenince DB'den gelecek
    const n = new Map(m)
    if (j.status === 'canceled') n.delete(j.jobID)
    else n.set(j.jobID, { ...m.get(j.jobID), ...j })
    set({ byAccount: { ...get().byAccount, [j.accountID]: n } })
  })
  onReconnected(() => {
    for (const id of Object.keys(get().byAccount)) void get().load(Number(id))
  })

  return {
    byAccount: {},
    loading: {},
    error: {},
    load: async (accountId) => {
      set({ loading: { ...get().loading, [accountId]: true } })
      try {
        const list = await http.get<BotJob[]>(`/api/accounts/${accountId}/bots`)
        // Yükleme sırasında gelen canlı güncellemeler (DB'ye henüz yazılmamış olabilir) korunur
        const live = get().byAccount[accountId]
        const m = new Map(list.map((b) => [b.jobID, b]))
        live?.forEach((b, id) => {
          const db = m.get(id)
          if (!db || (b.report ?? '') !== (db.report ?? '')) m.set(id, { ...db, ...b })
        })
        set({
          byAccount: { ...get().byAccount, [accountId]: m },
          error: { ...get().error, [accountId]: null },
        })
      } catch (e) {
        set({ error: { ...get().error, [accountId]: (e as Error).message } })
      } finally {
        set({ loading: { ...get().loading, [accountId]: false } })
      }
    },
  }
})
