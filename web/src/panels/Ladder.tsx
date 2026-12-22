import { useCallback, useEffect, useLayoutEffect, useMemo, useRef, useState } from 'react'
import type { IDockviewPanelProps } from 'dockview-react'
import { useSelectedAccountData } from '../stores/account'
import { useMarket } from '../stores/market'
import { DEFAULT_QTYS, useLadderSettings } from '../stores/ladderSettings'
import { http } from '../api/http'
import { commands } from '../api/commands'
import { confirmDialog } from '../components/Dialogs'
import { notify } from '../stores/notify'
import { fmtNumber } from '../utils/format'
import { buildPriceGrid, useLadder, type TickBand } from '../utils/useLadder'
import type { Order, SymbolInfo } from '../api/types'

/**
 * Ladder (fiyat merdiveni): tavandan tabana bütün fiyat kademeleri, canlı derinlik ve hesabın kendi emirleri.
 *  - Sağ tık: alış tarafı sütunları (Alışım / Alış) → o fiyattan alış, satış tarafı (Satış / Satışım) → satış
 *  - Kendi emir hücresindeki × → o seviyedeki emirleri iptal; hücreyi sürükleyip bırakmak → fiyat düzeltme
 *  - Otomatik ortalama: kullanıcı kaydırınca/tıklayınca 10 sn durur
 *  - "Boş kademeleri göster" kapalıyken yalnız dolu (derinlik veya kendi emrim olan) fiyatlar listelenir
 * Görünüm TT (B4): fiyat kolonu ortada açık gri, en iyi kademe dolu, diğerleri koyu + büyüklük şeridi,
 * iç piyasa çizgisi en iyi satışın altında, kendi emirlerim rozet, fareyle gelinen satırda "+miktar" önizlemesi.
 */

interface LadderParams {
  symbol?: string
  /** Onay sormadan gönder */
  noConfirm?: boolean
  qty?: number
  /** Boş fiyat kademelerini göster (varsayılan açık) */
  showEmpty?: boolean
}

/** Satır yüksekliği: tt-themes.css --row-ladder ile aynı */
const ROW_H = 19
const PAUSE_SEC = 10
const OVERSCAN = 10

const isBuy = (side: string) => side === 'B' || side === 'Buy'
const marketOf = (s: SymbolInfo): 'S' | 'V' => (s.productType === 3 || s.productType === 1 ? 'V' : 'S')

/**
 * Vadesi geçmiş kontrat mı? Spot sembollerde (productType 5) vade alanı sabit eski bir tarih
 * (1988) olduğu için yalnızca vadeli ürünlere bakılır. Vade günü hâlâ işlem görür.
 */
function isExpired(s: SymbolInfo, today: Date): boolean {
  if (s.productType === 5 || !s.expireDate) return false
  const d = new Date(s.expireDate)
  return !Number.isNaN(d.getTime()) && d.getFullYear() > 2000 && d < today
}
const decimalsOf = (mult: number) => Math.max(0, Math.round(Math.log10(mult || 1)))

/** Bir fiyat seviyesindeki (taraf başına) kendi açık emirlerim */
interface OwnLevel {
  qty: number
  orders: Order[]
}

export function Ladder({ api, params }: IDockviewPanelProps<LadderParams>) {
  const [accountId, data] = useSelectedAccountData()
  const symbols = useMarket((s) => s.symbols)
  const settings = useLadderSettings()
  const [code, setCode] = useState(params.symbol ?? '')
  const [noConfirm, setNoConfirm] = useState(!!params.noConfirm)
  const [qtyText, setQtyText] = useState(String(params.qty ?? ''))
  const [bands, setBands] = useState<TickBand[] | null>(null)
  const [showEmpty, setShowEmpty] = useState(params.showEmpty ?? true)
  const [hover, setHover] = useState<{ k: number; side: 'B' | 'S' | null } | null>(null)

  const persist = useCallback((p: Partial<LadderParams>) => api.updateParameters({ ...api.getParameters(), ...p }), [api])

  useEffect(() => void settings.load(), [settings])

  const sym = useMemo(() => [...symbols.values()].find((s) => s.code === code), [symbols, code])
  const mult = sym?.priceMultiplier && sym.priceMultiplier > 0 ? sym.priceMultiplier : 0
  const digits = decimalsOf(mult)
  const book = useLadder(sym?.orderbookId, mult)

  useEffect(() => {
    api.setTitle(code ? `Ladder · ${code}` : 'Ladder')
  }, [api, code])

  // Kademe tablosu
  useEffect(() => {
    setBands(null)
    if (!sym) return
    let alive = true
    http
      .get<TickBand[]>(`/api/market/symbols/${sym.orderbookId}/ticks`)
      .then((b) => alive && setBands(b))
      .catch(() => alive && setBands([]))
    return () => {
      alive = false
    }
  }, [sym])

  // Kendi emirlerim: fiyat → taraf
  const own = useMemo(() => {
    const buy = new Map<number, OwnLevel>()
    const sell = new Map<number, OwnLevel>()
    if (!sym || !mult) return { buy, sell }
    for (const o of data.orders.values()) {
      if (o.orderBookId !== sym.orderbookId || o.leavesQty <= 0) continue
      const m = isBuy(o.side) ? buy : sell
      const k = Math.round(o.price * mult)
      const l = m.get(k) ?? { qty: 0, orders: [] }
      l.qty += o.leavesQty
      l.orders.push(o)
      m.set(k, l)
    }
    return { buy, sell }
  }, [data.orders, sym, mult])

  // Fiyat ızgarası (tam sayı, büyükten küçüğe). Boş kademeler kapalıysa ya da kademe tablosu yoksa
  // yalnızca dolu seviyeler (derinlik + kendi emirlerim).
  const fullGrid = showEmpty && !!bands?.length && !!book && book.lower > 0 && book.upper > 0
  const grid = useMemo(() => {
    if (!book || !mult) return []
    if (fullGrid) return buildPriceGrid(book.lower, book.upper, bands!, mult, 0)
    const set = new Set<number>([...book.bids.keys(), ...book.asks.keys(), ...own.buy.keys(), ...own.sell.keys()])
    return [...set].sort((a, b) => b - a)
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [book?.orderbookId, book?.lower, book?.upper, bands, mult, fullGrid, fullGrid ? 0 : book?.version, fullGrid ? null : own])
  const rowOf = useMemo(() => new Map(grid.map((p, i) => [p, i])), [grid])

  // ---------------- Kaydırma / otomatik ortalama ----------------
  const scrollRef = useRef<HTMLDivElement>(null)
  const [scrollTop, setScrollTop] = useState(0)
  const [viewH, setViewH] = useState(400)
  const [pause, setPause] = useState(0) // kalan saniye
  const pauseRef = useRef(0)
  const programmaticAt = useRef(0)

  const hasView = !!code && !!sym && !!book
  useLayoutEffect(() => {
    const el = scrollRef.current
    if (!el) return
    const ro = new ResizeObserver(() => setViewH(el.clientHeight))
    ro.observe(el)
    setViewH(el.clientHeight)
    setScrollTop(el.scrollTop)
    return () => ro.disconnect()
    // Kaydırma alanı derinlik gelince oluşur: o zaman bağlan
  }, [hasView])

  const setPauseBoth = useCallback((n: number) => {
    pauseRef.current = n
    setPause(n)
  }, [])
  const pauseAuto = useCallback(() => setPauseBoth(PAUSE_SEC), [setPauseBoth])

  const center = useCallback(() => {
    const el = scrollRef.current
    if (!el || !book || !grid.length) return
    const bid = Math.round(book.bestBid * mult)
    const ask = Math.round(book.bestAsk * mult)
    const ref = bid && ask ? (rowOf.get(bid)! + rowOf.get(ask)!) / 2 : (rowOf.get(bid || ask) ?? grid.length / 2)
    if (!Number.isFinite(ref)) return
    const top = Math.max(0, ref * ROW_H - (el.clientHeight - ROW_H) / 2)
    if (Math.abs(el.scrollTop - top) < ROW_H / 2) return
    programmaticAt.current = performance.now()
    el.scrollTop = top
  }, [book, grid, rowOf, mult])

  // İlk görüntüde ve her saniye (duraklatılmamışsa) ortala
  const centeredFor = useRef<string>('')
  useEffect(() => {
    if (!book || !grid.length) return
    const key = fullGrid ? `${book.orderbookId}|${grid.length}` : `${book.orderbookId}|dolu`
    if (centeredFor.current !== key) {
      centeredFor.current = key
      center()
    }
  }, [book, grid, center, fullGrid])
  const centerRef = useRef(center)
  useEffect(() => {
    centerRef.current = center
  }, [center])
  useEffect(() => {
    const t = setInterval(() => {
      if (pauseRef.current > 0) setPauseBoth(pauseRef.current - 1)
      else centerRef.current()
    }, 1000)
    return () => clearInterval(t)
  }, [setPauseBoth])

  const onScroll = () => {
    const el = scrollRef.current
    if (!el) return
    setScrollTop(el.scrollTop)
    // Kendi ortalamamızın tetiklediği kaydırma olayı kullanıcı etkileşimi sayılmaz
    if (performance.now() - programmaticAt.current > 150) pauseAuto()
  }

  const first = Math.max(0, Math.floor(scrollTop / ROW_H) - OVERSCAN)
  const last = Math.min(grid.length, Math.ceil((scrollTop + viewH) / ROW_H) + OVERSCAN)

  // ---------------- Emir işlemleri ----------------
  const qty = Number(qtyText)
  const qtyOk = Number.isInteger(qty) && qty > 0
  const px = (k: number) => k / mult
  const pxText = (k: number) => fmtNumber(k / mult, digits)

  const sendOrder = async (side: 'B' | 'S', k: number) => {
    pauseAuto()
    if (accountId == null || !sym) return
    if (!qtyOk) return notify('error', 'Miktar girin', 'Geçerli bir emir miktarı seçin.')
    const text = `${side === 'B' ? 'ALIŞ' : 'SATIŞ'} ${fmtNumber(qty, 0)} ${sym.code} @ ${pxText(k)}`
    if (!noConfirm && !(await confirmDialog({ title: 'Emir gönder', body: text, okText: side === 'B' ? 'Al' : 'Sat', danger: side === 'S' }))) return
    await commands.manualOrder({ accountId, market: marketOf(sym), orderbookId: sym.orderbookId, pairId: 0, side, price: px(k), qty, offHours: false })
  }

  const cancelOrders = async (orders: Order[]) => {
    pauseAuto()
    if (accountId == null) return
    for (const o of orders) await commands.cancelOrder(accountId, o.orderToken, o.channel)
  }

  const cancelSide = async (side: 'B' | 'S' | null) => {
    const list = [...(side !== 'S' ? own.buy.values() : []), ...(side !== 'B' ? own.sell.values() : [])].flatMap((l) => l.orders)
    if (!list.length) return
    const what = side === 'B' ? 'alış' : side === 'S' ? 'satış' : 'bütün'
    if (!(await confirmDialog({ title: 'Emirleri iptal et', body: `${sym?.code} ${what} emirleri (${list.length}) iptal edilsin mi?`, okText: 'İptal et', danger: true })))
      return
    await cancelOrders(list)
  }

  const moveOrders = async (side: 'B' | 'S', from: number, to: number) => {
    pauseAuto()
    if (accountId == null || from === to) return
    const l = (side === 'B' ? own.buy : own.sell).get(from)
    if (!l) return
    const text = `${side === 'B' ? 'Alış' : 'Satış'} ${fmtNumber(l.qty, 0)} ${sym?.code}: ${pxText(from)} → ${pxText(to)}`
    if (!noConfirm && !(await confirmDialog({ title: 'Emir düzelt', body: text, okText: 'Düzelt' }))) return
    for (const o of l.orders)
      await commands.replaceOrder({
        accountId,
        orderToken: o.orderToken,
        orderbookId: o.orderBookId,
        channel: o.channel,
        side: o.side,
        price: px(to),
        qty: o.quantity,
      })
  }

  // ---------------- Sürükle-bırak (kendi emir hücresi) ----------------
  const [drag, setDrag] = useState<{ side: 'B' | 'S'; from: number; over: number | null; active: boolean; x: number; y: number } | null>(null)
  const rowAt = (clientY: number) => {
    const el = scrollRef.current
    if (!el) return null
    const y = clientY - el.getBoundingClientRect().top + el.scrollTop
    const i = Math.floor(y / ROW_H)
    return i >= 0 && i < grid.length ? grid[i] : null
  }
  useEffect(() => {
    if (!drag) return
    const move = (e: MouseEvent) => {
      const active = drag.active || Math.abs(e.clientX - drag.x) + Math.abs(e.clientY - drag.y) > 5
      setDrag((d) => d && { ...d, active, over: active ? rowAt(e.clientY) : null })
    }
    const up = (e: MouseEvent) => {
      const d = drag
      setDrag(null)
      if (d.active) {
        const to = rowAt(e.clientY)
        if (to != null) void moveOrders(d.side, d.from, to)
      }
    }
    window.addEventListener('mousemove', move)
    window.addEventListener('mouseup', up, { once: true })
    return () => {
      window.removeEventListener('mousemove', move)
      window.removeEventListener('mouseup', up)
    }
  })

  // ---------------- Sembol ----------------
  const chooseSymbol = (c: string) => {
    setCode(c)
    persist({ symbol: c })
    settings.touchRecent(c)
    centeredFor.current = ''
    setPauseBoth(0)
  }

  // ---------------- Hazır miktarlar ----------------
  const presets = (code && settings.qtys[code]) || DEFAULT_QTYS
  const setQty = (v: string) => {
    setQtyText(v.replace(/[^\d]/g, ''))
    const n = Number(v)
    if (n > 0) persist({ qty: n })
  }
  const savePreset = (i: number) => {
    if (!code || !qtyOk) return
    const next = [...presets]
    next[i] = qty
    settings.setQtys(code, next)
    notify('success', `Hazır miktar ${i + 1}: ${fmtNumber(qty, 0)}`)
  }

  const bestBidK = book ? Math.round(book.bestBid * mult) : 0
  const bestAskK = book ? Math.round(book.bestAsk * mult) : 0
  const maxQty = useMemo(() => {
    let m = 1
    book?.bids.forEach((l) => (m = Math.max(m, l.qty)))
    book?.asks.forEach((l) => (m = Math.max(m, l.qty)))
    return m
  }, [book])

  const rows = []
  for (let i = first; i < last; i++) {
    const k = grid[i]
    const bid = book?.bids.get(k)
    const ask = book?.asks.get(k)
    const ob = own.buy.get(k)
    const os = own.sell.get(k)
    const hv = hover?.k === k ? hover.side : undefined
    const cls = [
      'ld-row',
      k === bestBidK ? 'best-bid' : '',
      k === bestAskK ? 'best-ask' : '',
      hv !== undefined && !drag?.active ? 'hover' : '',
      drag?.active && drag.over === k ? 'drop' : '',
    ]
    const preview = (side: 'B' | 'S') => (hv === side && qtyOk && !drag ? qty : undefined)
    const sideOf = (col: number): 'B' | 'S' => (col <= 1 ? 'B' : 'S')
    rows.push(
      <div
        key={k}
        className={cls.join(' ')}
        style={{ top: i * ROW_H }}
        onContextMenu={(e) => {
          e.preventDefault()
          const col = Number((e.target as HTMLElement).closest('[data-col]')?.getAttribute('data-col'))
          if (col === 2 || !Number.isFinite(col)) return
          void sendOrder(sideOf(col), k)
        }}
      >
        <OwnCell side="B" level={ob} preview={preview('B')} onCancel={() => ob && void cancelOrders(ob.orders)} onDragStart={(x, y) => setDrag({ side: 'B', from: k, over: null, active: false, x, y })} />
        <div data-col={1} className={`ld-cell ld-bid ${bid ? 'has' : ''}`}>
          {bid && <span className="ld-bar bid" style={{ width: `${(bid.qty / maxQty) * 100}%` }} />}
          {bid && bid.count > 0 && <span className="ld-cnt">{bid.count}</span>}
          {bid && <span className="ld-q">{fmtNumber(bid.qty, 0)}</span>}
        </div>
        <div data-col={2} className="ld-cell ld-px">
          {pxText(k)}
        </div>
        <div data-col={3} className={`ld-cell ld-ask ${ask ? 'has' : ''}`}>
          {ask && <span className="ld-bar ask" style={{ width: `${(ask.qty / maxQty) * 100}%` }} />}
          {ask && <span className="ld-q">{fmtNumber(ask.qty, 0)}</span>}
          {ask && ask.count > 0 && <span className="ld-cnt">{ask.count}</span>}
        </div>
        <OwnCell side="S" level={os} preview={preview('S')} onCancel={() => os && void cancelOrders(os.orders)} onDragStart={(x, y) => setDrag({ side: 'S', from: k, over: null, active: false, x, y })} />
      </div>,
    )
  }

  const ownBuyTotal = [...own.buy.values()].reduce((a, l) => a + l.qty, 0)
  const ownSellTotal = [...own.sell.values()].reduce((a, l) => a + l.qty, 0)

  return (
    <div className={`panel ladder ${noConfirm ? 'no-confirm' : ''}`}>
      <div className="panel-toolbar ld-toolbar">
        <SymbolPicker value={code} symbols={symbols} recent={settings.recent} onChoose={chooseSymbol} />
        <input
          className="sp-input num ld-qty"
          placeholder="Miktar"
          value={qtyText}
          onChange={(e) => setQty(e.target.value)}
          title="Emir miktarı"
        />
        {presets.map((q, i) => (
          <button
            key={i}
            className={`sp-btn ld-preset ${qty === q ? 'on' : ''}`}
            title="Tık: miktarı seç · Sağ tık: girili miktarı bu butona kaydet"
            onClick={() => setQty(String(q))}
            onContextMenu={(e) => (e.preventDefault(), savePreset(i))}
          >
            {fmtNumber(q, 0)}
          </button>
        ))}
        <div style={{ flex: 1 }} />
        <label className={`ld-noconfirm ${noConfirm ? 'on' : ''}`} title="Açıkken sağ tık ve sürükleme onay sormadan emir gönderir">
          <input
            type="checkbox"
            checked={noConfirm}
            onChange={(e) => {
              setNoConfirm(e.target.checked)
              persist({ noConfirm: e.target.checked })
            }}
          />
          Onaysız
        </label>
      </div>
      <div className="ld-toolbar2">
        <button
          className={`sp-btn ${showEmpty ? 'primary' : ''}`}
          title={showEmpty ? 'Kapalıyken yalnız dolu fiyat kademeleri listelenir' : 'Tavandan tabana bütün fiyat kademelerini göster'}
          onClick={() => {
            setShowEmpty(!showEmpty)
            persist({ showEmpty: !showEmpty })
            centeredFor.current = ''
            setPauseBoth(0)
          }}
        >
          Boş kademeleri göster
        </button>
      </div>
      <div className="ld-subbar">
        <span className="ld-head-col">Alışım</span>
        <span className="ld-head-col">Alış</span>
        <span className="ld-head-col">Fiyat</span>
        <span className="ld-head-col">Satış</span>
        <span className="ld-head-col">Satışım</span>
      </div>
      <div className="panel-body">
        {!code ? (
          <div className="placeholder muted">Sembol seçin</div>
        ) : !sym ? (
          <div className="placeholder warn">{code} bulunamadı</div>
        ) : !book ? (
          <div className="placeholder muted">Derinlik bekleniyor…</div>
        ) : (
          <div ref={scrollRef} className="ld-scroll" onScroll={onScroll} onWheel={pauseAuto} onMouseDown={pauseAuto}>
            <div
              className="ld-canvas"
              style={{ height: grid.length * ROW_H }}
              onMouseMove={(e) => {
                const k = rowAt(e.clientY)
                const col = Number((e.target as HTMLElement).closest('[data-col]')?.getAttribute('data-col'))
                const side = col <= 1 ? 'B' : col >= 3 ? 'S' : null
                if (k == null) return setHover(null)
                if (hover?.k !== k || hover.side !== side) setHover({ k, side })
              }}
              onMouseLeave={() => setHover(null)}
            >
              {rows}
            </div>
          </div>
        )}
      </div>
      <div className="ld-footer">
        <button className="sp-btn ld-cx-buy" disabled={!ownBuyTotal} onClick={() => void cancelSide('B')} title={`Bu semboldeki bütün alış emirlerimi iptal et${ownBuyTotal ? ` (${fmtNumber(ownBuyTotal, 0)} lot)` : ''}`}>
          Alışları iptal
        </button>
        <button className="sp-btn ld-cx-all" disabled={!ownBuyTotal && !ownSellTotal} onClick={() => void cancelSide(null)}>
          Tümünü iptal
        </button>
        <button className="sp-btn ld-cx-sell" disabled={!ownSellTotal} onClick={() => void cancelSide('S')} title={`Bu semboldeki bütün satış emirlerimi iptal et${ownSellTotal ? ` (${fmtNumber(ownSellTotal, 0)} lot)` : ''}`}>
          Satışları iptal
        </button>
        <div style={{ flex: 1 }} />
        {book && book.vwap > 0 && <span className="muted num ld-vwap">VWAP {fmtNumber(book.vwap, digits)}</span>}
        <button className="sp-btn ld-center" onClick={() => {
            setPauseBoth(0)
            center()
          }} title="Fiyatı ortala ve otomatik ortalamayı sürdür">
          {pause > 0 ? (
            <>
              <span className="ld-pause" style={{ width: `${(pause / PAUSE_SEC) * 100}%` }} />
              Ortala ({pause})
            </>
          ) : (
            'Ortala'
          )}
        </button>
      </div>
      {drag?.active && (
        <div className="ld-drag-hint">
          {drag.side === 'B' ? 'Alış' : 'Satış'} {pxText(drag.from)} → {drag.over != null ? pxText(drag.over) : '…'}
        </div>
      )}
    </div>
  )
}

function OwnCell({
  side,
  level,
  preview,
  onCancel,
  onDragStart,
}: {
  side: 'B' | 'S'
  level: OwnLevel | undefined
  /** Fareyle gelinen satırda sağ tıkla gidecek miktar ("+5") */
  preview?: number
  onCancel: () => void
  onDragStart: (x: number, y: number) => void
}) {
  return (
    <div
      data-col={side === 'B' ? 0 : 4}
      className={`ld-cell ld-own ${side === 'B' ? 'buy' : 'sell'} ${level ? 'has' : ''}`}
      onMouseDown={(e) => {
        if (!level || e.button !== 0 || (e.target as HTMLElement).closest('.ld-x')) return
        e.preventDefault()
        onDragStart(e.clientX, e.clientY)
      }}
      title={level ? `${level.orders.length} emir · sürükle: fiyat düzelt · ×: iptal` : undefined}
    >
      {!level && preview != null && <span className="ld-badge preview">+{fmtNumber(preview, 0)}</span>}
      {level && (
        <>
          <span className="ld-badge">{fmtNumber(level.qty, 0)}</span>
          <button
            className="ld-x"
            onClick={(e) => {
              e.stopPropagation()
              onCancel()
            }}
          >
            ×
          </button>
        </>
      )}
    </div>
  )
}

function SymbolPicker({
  value,
  symbols,
  recent,
  onChoose,
}: {
  value: string
  symbols: Map<number, SymbolInfo>
  recent: string[]
  onChoose: (code: string) => void
}) {
  const [open, setOpen] = useState(false)
  const [q, setQ] = useState('')
  const [hi, setHi] = useState(0)
  const ref = useRef<HTMLDivElement>(null)

  const list = useMemo(() => {
    const term = q.trim().toUpperCase()
    const today = new Date()
    today.setHours(0, 0, 0, 0)
    // Vadesi geçmiş kontratlar listelenmez (sunucu pozisyonlar için onları da tutuyor)
    const all = [...symbols.values()].filter((s) => !isExpired(s, today)).map((s) => s.code)
    if (!term) {
      const codes = new Set(all)
      return recent.filter((c) => codes.has(c)).slice(0, 15)
    }
    const starts = all.filter((c) => c.startsWith(term)).sort()
    const contains = all.filter((c) => !c.startsWith(term) && c.includes(term)).sort()
    return [...starts, ...contains].slice(0, 50)
  }, [q, symbols, recent])

  useEffect(() => {
    if (!open) return
    const off = (e: MouseEvent) => !ref.current?.contains(e.target as Node) && setOpen(false)
    document.addEventListener('mousedown', off)
    return () => document.removeEventListener('mousedown', off)
  }, [open])

  const pick = (c: string) => {
    onChoose(c)
    setOpen(false)
    setQ('')
  }

  return (
    <div className="ld-picker" ref={ref}>
      <input
        className="sp-input"
        placeholder={value || 'Sembol ara…'}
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
          } else if (e.key === 'Enter' && list[hi]) pick(list[hi])
          else if (e.key === 'Escape') {
            setOpen(false)
            ;(e.target as HTMLInputElement).blur()
          }
        }}
      />
      {open && list.length > 0 && (
        <div className="sp-menu ld-picker-menu">
          {!q.trim() && <div className="sp-menu-label">Son kullanılanlar</div>}
          {list.map((c, i) => (
            <button key={c} className={`sp-menu-item ${i === hi ? 'on' : ''}`} onMouseDown={(e) => (e.preventDefault(), pick(c))}>
              {c}
            </button>
          ))}
        </div>
      )}
    </div>
  )
}
