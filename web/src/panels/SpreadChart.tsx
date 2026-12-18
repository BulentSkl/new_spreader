import { useCallback, useEffect, useMemo, useRef, useState, type MouseEvent as ReactMouseEvent } from 'react'
import type { IDockviewPanelProps } from 'dockview-react'
import {
  CandlestickSeries,
  createChart,
  CrosshairMode,
  LineSeries,
  LineStyle,
  type CandlestickData,
  type IChartApi,
  type IPriceLine,
  type ISeriesApi,
  type LineData,
  type UTCTimestamp,
} from 'lightweight-charts'
import { http } from '../api/http'
import { onServerEvent, subscribeChart, unsubscribeChart } from '../api/hub'
import { commands } from '../api/commands'
import type { ChartBar, ChartFrame, PairRow, Ticket } from '../api/types'
import { pairDisplayName, useMarket } from '../stores/market'
import { DONE_TICKET, useSelectedAccountData } from '../stores/account'
import { useTheme } from '../stores/theme'
import { notify } from '../stores/notify'
import { confirmDialog } from '../components/Dialogs'
import { fmtNumber } from '../utils/format'
import { hasPairDrag, pairFromDrop } from '../utils/pairDrag'

/**
 * Spread Chart (eski ucSpreadChart): pair'in bid/ask spread mumları, getiri çizgisi (sol eksen),
 * seçili hesabın açık ticket'ları (sürükle → fiyat düzelt, ✕ → iptal) ve hatalı bar silme.
 * Geçmiş: GET /api/market/chart/{pairId}; canlı: SignalR "chartBar".
 */

type Side = 'bid' | 'ask'

interface SpreadChartParams {
  pairId?: number
  frame?: ChartFrame
  side?: Side
  showYield?: boolean
  showTickets?: boolean
}

const FRAMES: [ChartFrame, string][] = [
  ['m1', 'M1'],
  ['m5', 'M5'],
  ['m15', 'M15'],
  ['m30', 'M30'],
  ['h1', 'H1'],
  ['d1', 'D1'],
]
const FRAME_LABEL = Object.fromEntries(FRAMES) as Record<ChartFrame, string>

const toCandle = (b: ChartBar, side: Side): CandlestickData<UTCTimestamp> =>
  side === 'bid'
    ? { time: b.time as UTCTimestamp, open: b.bo, high: b.bh, low: b.bl, close: b.bc }
    : { time: b.time as UTCTimestamp, open: b.ao, high: b.ah, low: b.al, close: b.ac }
const toYield = (b: ChartBar, side: Side): LineData<UTCTimestamp> => ({
  time: b.time as UTCTimestamp,
  value: side === 'bid' ? b.by : b.ay,
})

/** Bar zamanı yerel saatin UTC gibi yazılmış hâli: UTC alanlarıyla okunur. */
function fmtBarTime(t: number, frame: ChartFrame) {
  const d = new Date(t * 1000)
  const p = (n: number) => String(n).padStart(2, '0')
  const day = `${p(d.getUTCDate())}.${p(d.getUTCMonth() + 1)}.${d.getUTCFullYear()}`
  return frame === 'd1' ? day : `${day} ${p(d.getUTCHours())}:${p(d.getUTCMinutes())}`
}

/** Tema token'ları (tt-themes.css; hex). Pop-out pencerede de doğru olsun diye elemanın kendisinden okunur. */
function themeColors(el: HTMLElement) {
  const cs = getComputedStyle(el)
  const v = (name: string, fallback: string) => cs.getPropertyValue(name).trim() || fallback
  return {
    bg: v('--pn', '#3A3A3A'),
    text: v('--t3', '#A8A8A8'),
    grid: v('--b1', '#323232'),
    border: v('--b2', '#565656'),
    cross: v('--t4', '#7A7A7A'),
    up: v('--ok', '#8CCB5E'),
    down: v('--er', '#FF7B7B'),
    buy: v('--bc', '#2A93D6'),
    sell: v('--ac', '#DA3738'),
    yld: v('--hg', '#F28C28'),
  }
}

const isWorking = (t: Ticket) => !DONE_TICKET.has(t.status) && t.leavesQty > 0

export function SpreadChart({ api, params }: IDockviewPanelProps<SpreadChartParams>) {
  const rows = useMarket((s) => s.rows)
  const loaded = useMarket((s) => s.loaded)
  const loadPairs = useMarket((s) => s.loadPairs)
  const theme = useTheme((s) => s.theme)
  const [accountId, accData] = useSelectedAccountData()

  const [pairId, setPairId] = useState<number | null>(params.pairId ?? null)
  const [frame, setFrame] = useState<ChartFrame>(params.frame ?? 'm5')
  const [side, setSide] = useState<Side>(params.side ?? 'bid')
  const [showYield, setShowYield] = useState(params.showYield ?? true)
  const [showTickets, setShowTickets] = useState(params.showTickets ?? true)
  const [status, setStatus] = useState<'idle' | 'loading' | 'ok' | 'empty' | 'error'>('idle')
  const [error, setError] = useState('')
  const [reloadKey, setReloadKey] = useState(0)
  const [hoverBar, setHoverBar] = useState<ChartBar | null>(null)
  const [lastBar, setLastBar] = useState<ChartBar | null>(null)
  const [dropping, setDropping] = useState(false)
  const [ctxMenu, setCtxMenu] = useState<{ x: number; y: number; time: number | null } | null>(null)
  /** Sürüklenen ticket'ın anlık fiyatı */
  const [drag, setDrag] = useState<{ ticketId: number; price: number } | null>(null)
  /** Gönderilmiş, sunucudan onay (ticket güncellemesi) bekleyen fiyatlar */
  const [pending, setPending] = useState<Map<number, number>>(new Map())

  const hostRef = useRef<HTMLDivElement>(null)
  const chartRef = useRef<IChartApi | null>(null)
  const candleRef = useRef<ISeriesApi<'Candlestick'> | null>(null)
  const yieldRef = useRef<ISeriesApi<'Line'> | null>(null)
  /** Son bar'ın bid ve ask kapanışı: mumlar hangi taraftan çizilirse çizilsin ikisi de gösterilir */
  const quoteLines = useRef<{ bid: IPriceLine; ask: IPriceLine } | null>(null)
  const barsRef = useRef<ChartBar[]>([])
  const barIndex = useRef<Map<number, ChartBar>>(new Map())
  const sideRef = useRef(side)
  const hoverTimeRef = useRef<number | null>(null)
  const linesRef = useRef<Map<number, IPriceLine>>(new Map())
  const labelEls = useRef<Map<number, HTMLDivElement>>(new Map())
  const shownTicketsRef = useRef<Ticket[]>([])
  const priceOfRef = useRef<(t: Ticket) => number>((t) => t.spread)
  /** Ölçeği en son sıfırlanan pair: pair değişince yeni veride ölçek sıfırlanır */
  const scaledPairRef = useRef<number | null>(null)

  const persist = useCallback(
    (p: Partial<SpreadChartParams>) => api.updateParameters({ ...api.getParameters(), ...p }),
    [api],
  )

  useEffect(() => {
    if (!loaded) void loadPairs()
  }, [loaded, loadPairs])

  const row = useMemo(() => rows.find((r) => r.pairId === pairId), [rows, pairId])
  const name = row ? pairDisplayName(row) : pairId ? `#${pairId}` : ''

  useEffect(() => {
    api.setTitle(name ? `Chart · ${name}` : 'Spread Chart')
  }, [api, name])

  const choosePair = useCallback(
    (id: number) => {
      setPairId(id)
      persist({ pairId: id })
    },
    [persist],
  )

  // ---------------- grafik nesnesi ----------------
  useEffect(() => {
    const el = hostRef.current!
    const chart = createChart(el, {
      autoSize: true,
      layout: { fontFamily: 'Roboto, system-ui, sans-serif', fontSize: 11 },
      leftPriceScale: { visible: true, borderVisible: true },
      rightPriceScale: { borderVisible: true },
      timeScale: { timeVisible: true, secondsVisible: false, rightOffset: 5, borderVisible: true },
      crosshair: { mode: CrosshairMode.Normal },
      localization: { locale: 'tr-TR' },
    })
    const candles = chart.addSeries(CandlestickSeries, {
      priceFormat: { type: 'price', precision: 0, minMove: 1 },
      // Son değer çizgisi yerine aşağıdaki Bid / Ask çizgileri kullanılır
      priceLineVisible: false,
      lastValueVisible: false,
    })
    const quoteLine = (title: string) =>
      candles.createPriceLine({ price: 0, title, lineWidth: 1, lineStyle: LineStyle.Solid, lineVisible: false, axisLabelVisible: false })
    quoteLines.current = { bid: quoteLine('Bid'), ask: quoteLine('Ask') }
    const yld = chart.addSeries(LineSeries, {
      priceScaleId: 'left',
      lineWidth: 1,
      priceFormat: { type: 'price', precision: 2, minMove: 0.01 },
      crosshairMarkerVisible: false,
      priceLineVisible: false,
    })
    chart.subscribeCrosshairMove((p) => {
      const t = typeof p.time === 'number' ? p.time : null
      hoverTimeRef.current = t
      setHoverBar(t != null ? (barIndex.current.get(t) ?? null) : null)
    })
    chartRef.current = chart
    candleRef.current = candles
    yieldRef.current = yld
    const lines = linesRef.current
    return () => {
      chart.remove()
      chartRef.current = candleRef.current = yieldRef.current = null
      quoteLines.current = null
      lines.clear()
    }
  }, [])

  // Tema renkleri
  useEffect(() => {
    const el = hostRef.current
    const chart = chartRef.current
    if (!el || !chart) return
    // Tema sınıfı kök elemana uygulandıktan sonra oku
    const id = requestAnimationFrame(() => {
      const c = themeColors(el)
      chart.applyOptions({
        layout: { background: { color: c.bg }, textColor: c.text },
        grid: { vertLines: { color: c.grid }, horzLines: { color: c.grid } },
        leftPriceScale: { borderColor: c.border },
        rightPriceScale: { borderColor: c.border },
        timeScale: { borderColor: c.border },
        crosshair: { vertLine: { color: c.cross, labelBackgroundColor: c.border }, horzLine: { color: c.cross, labelBackgroundColor: c.border } },
      })
      candleRef.current?.applyOptions({
        upColor: c.up,
        downColor: c.down,
        borderUpColor: c.up,
        borderDownColor: c.down,
        wickUpColor: c.up,
        wickDownColor: c.down,
      })
      yieldRef.current?.applyOptions({ color: c.yld })
      quoteLines.current?.bid.applyOptions({ color: c.buy })
      quoteLines.current?.ask.applyOptions({ color: c.sell })
      for (const [tid, line] of linesRef.current) {
        const t = shownTicketsRef.current.find((x) => x.ticketId === tid)
        if (t) line.applyOptions({ color: t.side === 'Buy' ? c.buy : c.sell })
      }
    })
    return () => cancelAnimationFrame(id)
  }, [theme])

  // Getiri çizgisi görünürlüğü
  useEffect(() => {
    yieldRef.current?.applyOptions({ visible: showYield })
    chartRef.current?.applyOptions({ leftPriceScale: { visible: showYield } })
  }, [showYield])

  useEffect(() => {
    chartRef.current?.applyOptions({ timeScale: { timeVisible: frame !== 'd1' } })
  }, [frame])

  /** Fiyat eksenlerini otomatik ölçeğe, zaman eksenini varsayılan bar aralığına ve en son bar'a döndür */
  const resetScale = useCallback(() => {
    const chart = chartRef.current
    if (!chart) return
    chart.priceScale('right').applyOptions({ autoScale: true })
    chart.priceScale('left').applyOptions({ autoScale: true })
    chart.timeScale().resetTimeScale()
  }, [])

  const redraw = useCallback(() => {
    const s = sideRef.current
    const bars = barsRef.current
    candleRef.current?.setData(bars.map((b) => toCandle(b, s)))
    yieldRef.current?.setData(bars.map((b) => toYield(b, s)))
    setLastBar(bars.at(-1) ?? null)
  }, [])

  // Son bar'ın bid ve ask kapanış çizgileri
  useEffect(() => {
    const q = quoteLines.current
    if (!q) return
    const show = lastBar != null
    q.bid.applyOptions({ price: lastBar?.bc ?? 0, lineVisible: show, axisLabelVisible: show })
    q.ask.applyOptions({ price: lastBar?.ac ?? 0, lineVisible: show, axisLabelVisible: show })
  }, [lastBar])

  // Bid / Ask değişimi: yeniden çekmeden çiz
  useEffect(() => {
    sideRef.current = side
    redraw()
  }, [side, redraw])

  // ---------------- veri: geçmiş + canlı ----------------
  useEffect(() => {
    barsRef.current = []
    barIndex.current = new Map()
    redraw()
    if (pairId == null) {
      setStatus('idle')
      return
    }
    let cancelled = false
    let ready = false
    setStatus('loading')

    const offLive = onServerEvent('chartBar', (u) => {
      if (!ready || u.pairId !== pairId || u.frame !== frame) return
      const b = u.bar
      const bars = barsRef.current
      const last = bars.at(-1)
      if (last && b.time < last.time) return
      if (last && b.time === last.time) bars[bars.length - 1] = b
      else bars.push(b)
      barIndex.current.set(b.time, b)
      candleRef.current?.update(toCandle(b, sideRef.current))
      yieldRef.current?.update(toYield(b, sideRef.current))
      setLastBar(b)
      if (hoverTimeRef.current === b.time) setHoverBar(b)
      setStatus('ok')
    })
    void subscribeChart(pairId, frame)

    http
      .get<ChartBar[]>(`/api/market/chart/${pairId}?frame=${frame}&limit=2000`)
      .then((bars) => {
        if (cancelled) return
        barsRef.current = bars
        barIndex.current = new Map(bars.map((b) => [b.time, b]))
        redraw()
        if (scaledPairRef.current !== pairId) {
          scaledPairRef.current = pairId
          resetScale()
        } else chartRef.current?.timeScale().scrollToRealTime()
        ready = true
        setStatus(bars.length ? 'ok' : 'empty')
      })
      .catch((e: Error) => {
        if (cancelled) return
        setError(e.message)
        setStatus('error')
      })

    return () => {
      cancelled = true
      offLive()
      void unsubscribeChart(pairId, frame)
    }
  }, [pairId, frame, reloadKey, redraw, resetScale])

  // ---------------- ticket çizgileri ----------------
  const shownTickets = useMemo(
    () => (showTickets && pairId != null ? [...accData.tickets.values()].filter((t) => t.pairId === pairId && isWorking(t)) : []),
    [accData.tickets, pairId, showTickets],
  )

  // Onay bekleyen fiyat, ticket güncellenince (veya ticket kapanınca) düşer
  useEffect(() => {
    setPending((prev) => {
      if (prev.size === 0) return prev
      const next = new Map(prev)
      for (const [id, px] of prev) {
        const t = accData.tickets.get(id)
        if (!t || !isWorking(t) || t.spread === px) next.delete(id)
      }
      return next.size === prev.size ? prev : next
    })
  }, [accData.tickets])

  const priceOf = useCallback(
    (t: Ticket) => (drag?.ticketId === t.ticketId ? drag.price : (pending.get(t.ticketId) ?? t.spread)),
    [drag, pending],
  )

  useEffect(() => {
    shownTicketsRef.current = shownTickets
    priceOfRef.current = priceOf
    const series = candleRef.current
    const el = hostRef.current
    if (!series || !el) return
    const c = themeColors(el)
    const lines = linesRef.current
    const keep = new Set<number>()
    for (const t of shownTickets) {
      keep.add(t.ticketId)
      const opts = {
        price: priceOf(t),
        color: t.side === 'Buy' ? c.buy : c.sell,
        lineWidth: 1 as const,
        lineStyle: LineStyle.Dashed,
        axisLabelVisible: true,
        // Yön/miktar HTML etiketinde; eksende yalnızca fiyat
        title: '',
      }
      const line = lines.get(t.ticketId)
      if (line) line.applyOptions(opts)
      else lines.set(t.ticketId, series.createPriceLine(opts))
    }
    for (const [id, line] of lines)
      if (!keep.has(id)) {
        series.removePriceLine(line)
        lines.delete(id)
      }
  }, [shownTickets, priceOf])

  // Ticket etiketlerini çizgi hizasında tut (eksen ölçeği her an değişebilir)
  useEffect(() => {
    let raf = 0
    const loop = () => {
      const series = candleRef.current
      const chart = chartRef.current
      if (series && chart) {
        // Sol kenarda (getiri ekseninin yanında): en yeni mumların üstünü kapatmasın
        const left = (chart.priceScale('left').options().visible ? chart.priceScale('left').width() : 0) + 6
        for (const t of shownTicketsRef.current) {
          const el = labelEls.current.get(t.ticketId)
          if (!el) continue
          const y = series.priceToCoordinate(priceOfRef.current(t))
          if (y == null) el.style.display = 'none'
          else {
            el.style.display = ''
            el.style.left = `${left}px`
            el.style.transform = `translateY(${Math.round(y) - 9}px)`
          }
        }
      }
      raf = requestAnimationFrame(loop)
    }
    loop()
    return () => cancelAnimationFrame(raf)
  }, [])

  const startDrag = (e: ReactMouseEvent, t: Ticket) => {
    if (e.button !== 0 || accountId == null) return
    e.preventDefault()
    e.stopPropagation()
    const host = hostRef.current!
    let price = priceOf(t)
    setDrag({ ticketId: t.ticketId, price })
    const move = (ev: MouseEvent) => {
      const y = ev.clientY - host.getBoundingClientRect().top
      const p = candleRef.current?.coordinateToPrice(y)
      if (p == null) return
      price = Math.round(p)
      setDrag({ ticketId: t.ticketId, price })
    }
    const end = (commit: boolean) => {
      window.removeEventListener('mousemove', move)
      window.removeEventListener('mouseup', up)
      window.removeEventListener('keydown', key)
      setDrag(null)
      if (!commit || price === t.spread) return
      const id = t.ticketId
      setPending((m) => new Map(m).set(id, price))
      void commands.replaceTicket(accountId, id, price).then((r) => {
        if (!r.ok)
          setPending((m) => {
            const n = new Map(m)
            n.delete(id)
            return n
          })
      })
    }
    const up = () => end(true)
    const key = (ev: KeyboardEvent) => ev.key === 'Escape' && end(false)
    window.addEventListener('mousemove', move)
    window.addEventListener('mouseup', up)
    window.addEventListener('keydown', key)
  }

  const cancelTicket = async (t: Ticket) => {
    if (accountId == null) return
    if (await confirmDialog({ title: 'Ticket iptal', body: `${t.ticker} ${t.side} ${t.leavesQty} @ ${t.spread} (#${t.ticketId}) iptal edilsin mi?`, okText: 'İptal et', danger: true }))
      await commands.cancelTicket(accountId, t.ticketId)
  }

  // ---------------- hatalı bar silme ----------------
  const deleteBar = async (time: number) => {
    if (pairId == null) return
    const b = barIndex.current.get(time)
    if (!b) return
    const c = toCandle(b, side)
    const ok = await confirmDialog({
      title: 'Bar sil',
      body: `${name} ${FRAME_LABEL[frame]} — ${fmtBarTime(time, frame)} bar'ı veritabanından silinsin mi? (${side === 'bid' ? 'Bid' : 'Ask'} O ${c.open} Y ${c.high} D ${c.low} K ${c.close})`,
      okText: 'Sil',
      danger: true,
    })
    if (!ok) return
    try {
      await http.del(`/api/market/chart/${pairId}/${frame}/${time}`)
      barsRef.current = barsRef.current.filter((x) => x.time !== time)
      barIndex.current.delete(time)
      redraw()
      notify('success', 'Bar silindi', fmtBarTime(time, frame))
    } catch (e) {
      notify('error', 'Bar silinemedi', (e as Error).message)
    }
  }

  useEffect(() => {
    if (!ctxMenu) return
    const close = () => setCtxMenu(null)
    const key = (e: KeyboardEvent) => e.key === 'Escape' && close()
    window.addEventListener('mousedown', close)
    window.addEventListener('keydown', key)
    return () => {
      window.removeEventListener('mousedown', close)
      window.removeEventListener('keydown', key)
    }
  }, [ctxMenu])

  // ---------------- görünüm ----------------
  const legend = hoverBar ?? lastBar
  const lc = legend ? toCandle(legend, side) : null
  const ly = legend ? (side === 'bid' ? legend.by : legend.ay) : null

  return (
    <div className="panel">
      <div className="panel-toolbar">
        <PairPicker rows={rows} value={name} onChoose={choosePair} />
        <div className="seg" role="group" title="Zaman dilimi">
          {FRAMES.map(([f, label]) => (
            <button
              key={f}
              className={`sp-btn ${frame === f ? 'primary' : ''}`}
              onClick={() => {
                setFrame(f)
                persist({ frame: f })
              }}
            >
              {label}
            </button>
          ))}
        </div>
        <div className="seg" role="group" title="Gösterilen spread">
          {(['bid', 'ask'] as const).map((s) => (
            <button
              key={s}
              className={`sp-btn ${side === s ? 'primary' : ''}`}
              onClick={() => {
                setSide(s)
                persist({ side: s })
              }}
            >
              {s === 'bid' ? 'Bid' : 'Ask'}
            </button>
          ))}
        </div>
        <div style={{ flex: 1 }} />
        <label className="check hide-narrow" title="Getiri çizgisi (sol eksen)">
          <input
            type="checkbox"
            checked={showYield}
            onChange={(e) => {
              setShowYield(e.target.checked)
              persist({ showYield: e.target.checked })
            }}
          />
          Getiri
        </label>
        <label className="check hide-narrow" title="Seçili hesabın açık ticket'ları">
          <input
            type="checkbox"
            checked={showTickets}
            onChange={(e) => {
              setShowTickets(e.target.checked)
              persist({ showTickets: e.target.checked })
            }}
          />
          Ticket
        </label>
        <button className="sp-btn ghost" title="Sunucudan yeniden yükle" disabled={pairId == null} onClick={() => setReloadKey((k) => k + 1)}>
          Yenile
        </button>
      </div>
      <div
        className={`panel-body sc-body ${dropping ? 'dropping' : ''}`}
        onDragOver={(e) => {
          if (!hasPairDrag(e)) return
          e.preventDefault()
          e.dataTransfer.dropEffect = 'copy'
          setDropping(true)
        }}
        onDragLeave={() => setDropping(false)}
        onDrop={(e) => {
          setDropping(false)
          const id = pairFromDrop(e)
          if (id == null) return
          e.preventDefault()
          choosePair(id)
        }}
      >
        <div
          ref={hostRef}
          className="sc-host"
          tabIndex={0}
          title="Sağ tık: ölçeği sıfırla / bar'ı sil · Ctrl+Del: üzerindeki bar'ı sil"
          onKeyDown={(e) => {
            if (e.key === 'Delete' && (e.ctrlKey || e.metaKey) && hoverTimeRef.current != null) {
              e.preventDefault()
              void deleteBar(hoverTimeRef.current)
            }
          }}
          onContextMenu={(e) => {
            e.preventDefault()
            if (pairId == null) return
            const h = hoverTimeRef.current
            const t = h != null && barIndex.current.has(h) ? h : null
            const r = e.currentTarget.getBoundingClientRect()
            setCtxMenu({ x: e.clientX - r.left, y: e.clientY - r.top, time: t })
          }}
        />

        {legend && lc && (
          <div className="sc-legend">
            <b>{name}</b> <span className="muted">{FRAME_LABEL[frame]} · {side === 'bid' ? 'Bid' : 'Ask'}</span>{' '}
            <span className="muted">{fmtBarTime(legend.time, frame)}</span> O <span className="num">{fmtNumber(lc.open, 0)}</span> Y{' '}
            <span className="num">{fmtNumber(lc.high, 0)}</span> D <span className="num">{fmtNumber(lc.low, 0)}</span> K{' '}
            <span className="num">{fmtNumber(lc.close, 0)}</span>
            {showYield && ly != null && (
              <>
                {' '}
                · Getiri <span className="num sc-yld">{fmtNumber(ly, 2)}</span>
              </>
            )}
          </div>
        )}

        {shownTickets.map((t) => (
          <div
            key={t.ticketId}
            ref={(el) => {
              if (el) labelEls.current.set(t.ticketId, el)
              else labelEls.current.delete(t.ticketId)
            }}
            className={`sc-tk ${t.side === 'Buy' ? 'buy' : 'sell'} ${drag?.ticketId === t.ticketId ? 'dragging' : ''} ${pending.has(t.ticketId) ? 'pending' : ''}`}
            style={{ display: 'none' }}
            title="Sürükleyerek fiyatı düzelt (Esc: vazgeç)"
            onMouseDown={(e) => startDrag(e, t)}
          >
            <span>
              {t.side === 'Buy' ? 'B' : 'S'} {t.leavesQty} @ <span className="num">{fmtNumber(priceOf(t), 0)}</span>
            </span>
            <button
              className="sc-tk-x"
              title="Ticket iptal"
              onMouseDown={(e) => e.stopPropagation()}
              onClick={() => void cancelTicket(t)}
            >
              ✕
            </button>
          </div>
        ))}

        {ctxMenu && (
          <div className="sp-menu sc-ctx" style={{ left: ctxMenu.x, top: ctxMenu.y }} onMouseDown={(e) => e.stopPropagation()}>
            <button
              className="sp-menu-item"
              onClick={() => {
                setCtxMenu(null)
                resetScale()
              }}
            >
              Ölçeği sıfırla
            </button>
            {ctxMenu.time != null && (
              <button
                className="sp-menu-item"
                onClick={() => {
                  const t = ctxMenu.time!
                  setCtxMenu(null)
                  void deleteBar(t)
                }}
              >
                Bar'ı sil — {fmtBarTime(ctxMenu.time, frame)}
              </button>
            )}
          </div>
        )}

        {status !== 'ok' && (
          <div className="sc-overlay">
            {status === 'idle' && 'Pair seçin ya da Market View / Pairs listesinden sürükleyip bırakın.'}
            {status === 'loading' && 'Yükleniyor…'}
            {status === 'empty' && 'Bu pair için bu zaman diliminde veri yok.'}
            {status === 'error' && <span className="down">Veri alınamadı: {error}</span>}
          </div>
        )}
      </div>
    </div>
  )
}

/** Aranabilir pair seçici (Kontrat adı, spot veya vadeli sembolüyle). */
function PairPicker({ rows, value, onChoose }: { rows: PairRow[]; value: string; onChoose: (pairId: number) => void }) {
  const [open, setOpen] = useState(false)
  const [q, setQ] = useState('')
  const [hi, setHi] = useState(0)
  const ref = useRef<HTMLDivElement>(null)

  const items = useMemo(
    () =>
      rows
        .map((r) => ({ id: r.pairId, name: pairDisplayName(r), key: `${pairDisplayName(r)} ${r.spotSymbol} ${r.futureSymbol}`.toUpperCase() }))
        .sort((a, b) => a.name.localeCompare(b.name)),
    [rows],
  )
  const list = useMemo(() => {
    const term = q.trim().toUpperCase()
    if (!term) return items.slice(0, 50)
    const starts = items.filter((i) => i.name.toUpperCase().startsWith(term))
    const contains = items.filter((i) => !i.name.toUpperCase().startsWith(term) && i.key.includes(term))
    return [...starts, ...contains].slice(0, 50)
  }, [q, items])

  useEffect(() => {
    if (!open) return
    const off = (e: MouseEvent) => !ref.current?.contains(e.target as Node) && setOpen(false)
    document.addEventListener('mousedown', off)
    return () => document.removeEventListener('mousedown', off)
  }, [open])

  const pick = (id: number) => {
    onChoose(id)
    setOpen(false)
    setQ('')
  }

  return (
    <div className="ld-picker sc-picker" ref={ref}>
      <input
        className="sp-input"
        placeholder={value || 'Pair ara…'}
        value={open ? q : value}
        onFocus={() => (setOpen(true), setHi(0))}
        onChange={(e) => (setQ(e.target.value), setHi(0), setOpen(true))}
        onKeyDown={(e) => {
          if (e.key === 'ArrowDown') {
            e.preventDefault()
            setHi((h) => Math.min(h + 1, list.length - 1))
          } else if (e.key === 'ArrowUp') {
            e.preventDefault()
            setHi((h) => Math.max(h - 1, 0))
          } else if (e.key === 'Enter' && list[hi]) pick(list[hi].id)
          else if (e.key === 'Escape') {
            setOpen(false)
            ;(e.target as HTMLInputElement).blur()
          }
        }}
      />
      {open && list.length > 0 && (
        <div className="sp-menu ld-picker-menu">
          {list.map((i, idx) => (
            <button key={i.id} className={`sp-menu-item ${idx === hi ? 'on' : ''}`} onMouseDown={(e) => (e.preventDefault(), pick(i.id))}>
              {i.name}
            </button>
          ))}
        </div>
      )}
    </div>
  )
}
