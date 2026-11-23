import * as signalR from '@microsoft/signalr'
import type { PairTick } from './types'
import { useConnection } from '../stores/connection'
import { useMarket } from '../stores/market'

/**
 * Tek SignalR bağlantısı. Sunucu mesajları:
 *   "pairs" (PairTick[])            → market store
 *   "evt"   (type: string, json)    → olay dinleyicileri (OMS/pozisyon panelleri sonraki fazlarda)
 */
type EventHandler = (data: unknown) => void
const eventHandlers = new Map<string, Set<EventHandler>>()

let connection: signalR.HubConnection | null = null

export function onServerEvent(type: string, handler: EventHandler): () => void {
  let set = eventHandlers.get(type)
  if (!set) eventHandlers.set(type, (set = new Set()))
  set.add(handler)
  return () => set!.delete(handler)
}

export async function startHub() {
  if (connection) return
  const setStatus = useConnection.getState().setStatus

  connection = new signalR.HubConnectionBuilder()
    .withUrl('/hub')
    // Kopmada süresiz yeniden dene: 0, 1, 2, 5, sonra 10 sn aralıklarla
    .withAutomaticReconnect({
      nextRetryDelayInMilliseconds: (ctx) => [0, 1000, 2000, 5000][ctx.previousRetryCount] ?? 10000,
    })
    .configureLogging(signalR.LogLevel.Warning)
    .build()

  connection.on('pairs', (batch: PairTick[]) => useMarket.getState().applyTicks(batch))

  connection.on('evt', (type: string, json: string) => {
    const set = eventHandlers.get(type)
    if (type === 'MarketTime') {
      try {
        const t = JSON.parse(json)
        useConnection.getState().setMarketTime(t.Ticks ?? null)
      } catch {
        /* yoksay */
      }
    }
    if (!set?.size) return
    let data: unknown
    try {
      data = JSON.parse(json)
    } catch {
      return
    }
    set.forEach((h) => h(data))
  })

  connection.onreconnecting(() => setStatus('reconnecting'))
  connection.onreconnected(() => {
    setStatus('connected')
    // Kopukluk sırasında kaçan değerler için tam liste yeniden çekilir
    void useMarket.getState().loadPairs()
  })
  connection.onclose(() => setStatus('disconnected'))

  setStatus('connecting')
  // İlk bağlantı başarısız olursa (sunucu kapalı vs.) periyodik dene
  for (;;) {
    try {
      await connection.start()
      setStatus('connected')
      return
    } catch {
      if (!connection) return // stopHub çağrıldı
      setStatus('disconnected')
      await new Promise((r) => setTimeout(r, 3000))
    }
  }
}

export async function stopHub() {
  const c = connection
  connection = null
  if (c) await c.stop()
  useConnection.getState().setStatus('disconnected')
}
