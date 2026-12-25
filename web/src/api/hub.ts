import * as signalR from '@microsoft/signalr'
import type {
  BotJob,
  ChartBarUpdate,
  ChartFrame,
  CommandResult,
  IndexValue,
  LadderDelta,
  LadderSnapshot,
  Margin,
  Order,
  PairPosition,
  PairTick,
  StopOrder,
  SymbolPosition,
  SymbolPrice,
  Ticket,
} from './types'
import { useConnection } from '../stores/connection'
import { useMarket } from '../stores/market'

/**
 * Tek SignalR bağlantısı.
 * Sunucu olay adları spread_gw/SpreadGW/Web/WebBridge.cs → HubEvents ile aynıdır.
 */
export interface ServerEvents {
  pairs: PairTick[]
  marketTime: number
  ticket: Ticket
  order: Order
  pairPosition: PairPosition
  symbolPositions: SymbolPosition[]
  /** Hesabın açık pozisyonlarındaki sembollerin fiyatları (saniyede bir) */
  symbolPrices: SymbolPrice[]
  positionsReloaded: number
  margin: Margin
  job: BotJob
  stopOrder: StopOrder
  backOfficePositions: { accountId: number; market: string; items: unknown[] }
  ladderSnapshot: LadderSnapshot
  ladderDelta: LadderDelta
  /** Pair tanımları değişti (admin ekledi/sildi) */
  pairsChanged: string
  /** Değişen endeks değerleri (engine) */
  indexValues: IndexValue[]
  /** Spread grafiği canlı bar'ı (yalnızca abone olunan pair/zaman dilimi) */
  chartBar: ChartBarUpdate
}
type EventName = keyof ServerEvents
const EVENT_NAMES: EventName[] = [
  'pairs', 'marketTime', 'ticket', 'order', 'pairPosition', 'symbolPositions', 'positionsReloaded',
  'margin', 'job', 'stopOrder', 'backOfficePositions', 'ladderSnapshot', 'ladderDelta', 'pairsChanged',
  'indexValues', 'chartBar', 'symbolPrices',
]

const handlers = new Map<EventName, Set<(data: never) => void>>()
/** Yeniden bağlanınca tekrar abone olunacak ladder'lar (orderbookId → abone sayısı) */
const ladderRefs = new Map<number, number>()
const reconnectHandlers = new Set<() => void>()
/** Yeniden bağlanınca tekrar abone olunacak grafikler ("pairId:frame" → abone sayısı) */
const chartRefs = new Map<string, number>()

let connection: signalR.HubConnection | null = null

export function onServerEvent<E extends EventName>(event: E, handler: (data: ServerEvents[E]) => void): () => void {
  let set = handlers.get(event)
  if (!set) handlers.set(event, (set = new Set()))
  set.add(handler as (data: never) => void)
  return () => set!.delete(handler as (data: never) => void)
}

/** Bağlantı koptuktan sonra yeniden kurulunca çağrılır (paneller kaçırdıkları durumu yeniden çekmeli). */
export function onReconnected(fn: () => void): () => void {
  reconnectHandlers.add(fn)
  return () => reconnectHandlers.delete(fn)
}

function dispatch(event: EventName, data: unknown) {
  handlers.get(event)?.forEach((h) => {
    try {
      h(data as never)
    } catch (e) {
      console.error(`"${event}" işleyicisi hata verdi`, e)
    }
  })
}

/** Sunucu komutu çağırır; bağlantı yoksa anlamlı bir hata döner. */
export async function invoke<T = CommandResult>(method: string, ...args: unknown[]): Promise<T> {
  if (!connection || connection.state !== signalR.HubConnectionState.Connected)
    return { ok: false, error: 'Sunucu bağlantısı yok.', id: null } as T
  return connection.invoke<T>(method, ...args)
}

export async function subscribeLadder(orderbookId: number) {
  ladderRefs.set(orderbookId, (ladderRefs.get(orderbookId) ?? 0) + 1)
  if (connection?.state === signalR.HubConnectionState.Connected) await connection.invoke('SubscribeLadder', orderbookId)
}

export async function unsubscribeLadder(orderbookId: number) {
  const n = (ladderRefs.get(orderbookId) ?? 1) - 1
  if (n > 0) return void ladderRefs.set(orderbookId, n)
  ladderRefs.delete(orderbookId)
  if (connection?.state === signalR.HubConnectionState.Connected) await connection.invoke('UnsubscribeLadder', orderbookId)
}

export async function subscribeChart(pairId: number, frame: ChartFrame) {
  const key = `${pairId}:${frame}`
  chartRefs.set(key, (chartRefs.get(key) ?? 0) + 1)
  if (connection?.state === signalR.HubConnectionState.Connected) await connection.invoke('SubscribeChart', pairId, frame)
}

export async function unsubscribeChart(pairId: number, frame: ChartFrame) {
  const key = `${pairId}:${frame}`
  const n = (chartRefs.get(key) ?? 1) - 1
  if (n > 0) return void chartRefs.set(key, n)
  chartRefs.delete(key)
  if (connection?.state === signalR.HubConnectionState.Connected) await connection.invoke('UnsubscribeChart', pairId, frame)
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

  for (const name of EVENT_NAMES) connection.on(name, (data: unknown) => dispatch(name, data))

  const afterConnect = async () => {
    setStatus('connected')
    for (const id of ladderRefs.keys()) await connection?.invoke('SubscribeLadder', id).catch(() => {})
    for (const key of chartRefs.keys()) {
      const [pid, frame] = key.split(':')
      await connection?.invoke('SubscribeChart', Number(pid), frame).catch(() => {})
    }
  }

  connection.onreconnecting(() => setStatus('reconnecting'))
  connection.onreconnected(async () => {
    await afterConnect()
    // Kopukluk sırasında kaçan değerler için tam liste yeniden çekilir
    void useMarket.getState().loadPairs()
    reconnectHandlers.forEach((fn) => fn())
  })
  connection.onclose(() => setStatus('disconnected'))

  setStatus('connecting')
  // İlk bağlantı başarısız olursa (sunucu kapalı vs.) periyodik dene
  for (;;) {
    try {
      await connection.start()
      await afterConnect()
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

// Çekirdek abonelikler
onServerEvent('pairs', (batch) => useMarket.getState().applyTicks(batch))
onServerEvent('marketTime', (t) => useConnection.getState().setMarketTime(t))
onServerEvent('pairsChanged', () => void useMarket.getState().loadPairs())
