import { useEffect, useRef } from 'react'
import type { BestQuote } from '../utils/useBestQuote'
import { fmtNumber } from '../utils/format'

export interface TickLevel {
  price: number
  kind: 'avg' | 'tp' | 'sl'
}

interface Props {
  /** Canlı en iyi alış/satış; her değişiklik bir tick */
  quote: BestQuote | null
  /** Değişince tick geçmişi sıfırlanır (kontrat değişimi) */
  resetKey: unknown
  digits: number
  /** Aktif tıklamaların ort./TP/SL seviyeleri (kesikli yatay çizgi) */
  levels?: TickLevel[]
}

const STEP = 4 // px / tick
const MAX_POINTS = 2000
const AXIS_W = 56
const GAP = 32 // son tick ile sağ eksen arasındaki boşluk (uç çizgileri burada)

/**
 * Basit tick grafiği: bid/ask her değiştiğinde bir nokta, yalnızca görünen alan çizilir.
 * Kaydırma/ölçekleme yok; dikey eksen görünen tick'lere (ve seviyelere) göre otomatik.
 */
export function TickChart({ quote, resetKey, digits, levels }: Props) {
  const wrapRef = useRef<HTMLDivElement>(null)
  const canvasRef = useRef<HTMLCanvasElement>(null)
  const pts = useRef<BestQuote[]>([])
  const levelsRef = useRef<TickLevel[] | undefined>(levels)
  const raf = useRef(0)
  const drawRef = useRef<() => void>(() => {})

  levelsRef.current = levels

  const schedule = () => {
    if (raf.current) return
    raf.current = requestAnimationFrame(() => {
      raf.current = 0
      drawRef.current()
    })
  }

  drawRef.current = () => {
    const wrap = wrapRef.current
    const cv = canvasRef.current
    if (!wrap || !cv) return
    const w = wrap.clientWidth
    const h = wrap.clientHeight
    if (w <= 0 || h <= 0) return
    const dpr = window.devicePixelRatio || 1
    if (cv.width !== Math.round(w * dpr) || cv.height !== Math.round(h * dpr)) {
      cv.width = Math.round(w * dpr)
      cv.height = Math.round(h * dpr)
      cv.style.width = `${w}px`
      cv.style.height = `${h}px`
    }
    const ctx = cv.getContext('2d')
    if (!ctx) return
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0)
    ctx.clearRect(0, 0, w, h)

    const cs = getComputedStyle(wrap)
    const col = (n: string, d: string) => cs.getPropertyValue(n).trim() || d
    const cBuy = col('--sp-buy', '#2e7d32')
    const cSell = col('--sp-sell', '#c62828')
    // Zemin her temada siyah: yazı/ızgara/ortalama renkleri temadan bağımsız
    const cDim = '#9a9a9a'
    const cGrid = '#262626'
    const cWarn = '#efe765'
    ctx.font = `10px ${cs.fontFamily || 'sans-serif'}`
    ctx.textBaseline = 'middle'

    const plotW = Math.max(10, w - AXIS_W)
    const n = Math.max(2, Math.floor((plotW - GAP) / STEP) + 1)
    const all = pts.current
    const vis = all.slice(Math.max(0, all.length - n)).filter((p) => p.bid > 0 || p.ask > 0)
    if (vis.length === 0) {
      ctx.fillStyle = cDim
      ctx.textAlign = 'center'
      ctx.fillText('Fiyat bekleniyor…', w / 2, h / 2)
      return
    }

    let lo = Infinity
    let hi = -Infinity
    for (const p of vis) {
      if (p.bid > 0) (lo = Math.min(lo, p.bid)), (hi = Math.max(hi, p.bid))
      if (p.ask > 0) (lo = Math.min(lo, p.ask)), (hi = Math.max(hi, p.ask))
    }
    for (const l of levelsRef.current ?? []) {
      if (l.price > 0) (lo = Math.min(lo, l.price)), (hi = Math.max(hi, l.price))
    }
    const pad = Math.max((hi - lo) * 0.08, hi * 0.0002, 10 ** -digits)
    lo -= pad
    hi += pad
    const padY = 6
    const y = (v: number) => padY + ((hi - v) / (hi - lo)) * (h - 2 * padY)
    // en yeni tick sağ eksenden GAP kadar içeride
    const lastX = plotW - GAP
    const x = (i: number) => lastX - (vis.length - 1 - i) * STEP

    // yatay ızgara + eksen etiketleri
    ctx.strokeStyle = cGrid
    ctx.lineWidth = 1
    ctx.fillStyle = cDim
    ctx.textAlign = 'left'
    const gridN = Math.max(2, Math.min(5, Math.floor(h / 28)))
    for (let k = 0; k <= gridN; k++) {
      const v = lo + ((hi - lo) * k) / gridN
      const yy = Math.round(y(v)) + 0.5
      ctx.beginPath()
      ctx.moveTo(0, yy)
      ctx.lineTo(plotW, yy)
      ctx.stroke()
      ctx.fillText(fmtNumber(v, digits), plotW + 4, yy)
    }

    // seviyeler
    ctx.setLineDash([4, 3])
    for (const l of levelsRef.current ?? []) {
      if (!(l.price > 0)) continue
      const yy = Math.round(y(l.price)) + 0.5
      ctx.strokeStyle = l.kind === 'tp' ? cBuy : l.kind === 'sl' ? cSell : cWarn
      ctx.beginPath()
      ctx.moveTo(0, yy)
      ctx.lineTo(plotW, yy)
      ctx.stroke()
    }
    ctx.setLineDash([])

    // basamaklı bid/ask çizgileri
    const line = (get: (p: BestQuote) => number, color: string) => {
      ctx.strokeStyle = color
      ctx.lineWidth = 1
      ctx.beginPath()
      let started = false
      let prevY = 0
      vis.forEach((p, i) => {
        const v = get(p)
        if (!(v > 0)) {
          started = false
          return
        }
        // yarım piksel: 1 px çizgi net çıksın
        const xx = Math.round(x(i)) + 0.5
        const yy = Math.round(y(v)) + 0.5
        if (!started) {
          ctx.moveTo(xx, yy)
          started = true
        } else {
          ctx.lineTo(xx, prevY)
          ctx.lineTo(xx, yy)
        }
        prevY = yy
      })
      ctx.stroke()
    }
    line((p) => p.ask, cSell)
    line((p) => p.bid, cBuy)

    // son fiyat etiketleri (sağ eksende) ve etiketten son çizilen noktaya uzanan uç çizgisi
    const last = vis[vis.length - 1]
    const tag = (v: number, color: string, other: number) => {
      if (!(v > 0)) return
      let yy = Math.min(h - 7, Math.max(7, y(v)))
      // Spread daralınca etiketler üst üste binmez: iki fiyatın ortasında bitişik dururlar
      if (other > 0 && Math.abs(y(other) - y(v)) < 13) {
        const mid = Math.min(h - 13.5, Math.max(13.5, (y(v) + y(other)) / 2))
        yy = mid + (v > other ? -6.5 : 6.5)
      }
      ctx.strokeStyle = color
      ctx.lineWidth = 1
      ctx.beginPath()
      ctx.moveTo(Math.round(lastX) + 0.5, Math.round(y(v)) + 0.5)
      ctx.lineTo(plotW + 1, Math.round(y(v)) + 0.5) // hep yatay; etiket kaysa da kendi fiyatında
      ctx.stroke()
      ctx.fillStyle = color
      ctx.fillRect(plotW + 1, yy - 6.5, AXIS_W - 1, 13)
      ctx.fillStyle = '#fff'
      ctx.textAlign = 'left'
      ctx.fillText(fmtNumber(v, digits), plotW + 4, yy)
    }
    tag(last.ask, cSell, last.bid)
    tag(last.bid, cBuy, last.ask)
  }

  // kontrat değişince geçmişi sil
  useEffect(() => {
    pts.current = []
    schedule()
  }, [resetKey])

  // her yeni bid/ask bir tick
  useEffect(() => {
    if (!quote) return
    const a = pts.current
    const prev = a[a.length - 1]
    if (prev && prev.bid === quote.bid && prev.ask === quote.ask) return
    a.push({ bid: quote.bid, ask: quote.ask })
    if (a.length > MAX_POINTS) a.splice(0, a.length - MAX_POINTS)
    schedule()
  }, [quote])

  // seviyeler değişince yeniden çiz
  const levelKey = (levels ?? []).map((l) => `${l.kind}${l.price}`).join(',')
  useEffect(() => schedule(), [levelKey])

  useEffect(() => {
    const wrap = wrapRef.current
    if (!wrap) return
    const ro = new ResizeObserver(() => schedule())
    ro.observe(wrap)
    return () => {
      ro.disconnect()
      if (raf.current) cancelAnimationFrame(raf.current)
      raf.current = 0
    }
  }, [])

  return (
    <div ref={wrapRef} className="tick-chart">
      <canvas ref={canvasRef} />
    </div>
  )
}
