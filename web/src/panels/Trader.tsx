import { fmtNumber } from '../utils/format'
import { memo, useEffect, useMemo, useRef, useState } from 'react'
import type { IDockviewPanelProps } from 'dockview-react'
import { pairDisplayName, useMarket, usePairTick } from '../stores/market'
import { useAccounts } from '../stores/account'
import { useSettings, type OrderProps } from '../stores/settings'
import { commands } from '../api/commands'
import { confirmDialog, FormDialog } from '../components/Dialogs'
import { notify } from '../stores/notify'
import { useSession } from '../stores/session'
import type { PairRow } from '../api/types'

/**
 * Spread Trader (eski ucSpreadList + ucSpreadRow2).
 * Her pair için 4 kotasyon: LM Bid / LM Ask / MM Bid / MM Ask.
 * Bid kutusu → Buy, Ask kutusu → Sell; LM/MM → ticket ExecType.
 */

interface TraderParams {
  search?: string
  /** Seçili vade filtreleri (ISO tarih) + 'CAL' */
  expiries?: string[]
}

type Quote = 'bidLM' | 'askLM' | 'bidMM' | 'askMM'
const QUOTES: { key: Quote; label: string; side: 'Buy' | 'Sell'; exec: 0 | 1 }[] = [
  { key: 'bidLM', label: 'LM Bid', side: 'Buy', exec: 1 },
  { key: 'askLM', label: 'LM Ask', side: 'Sell', exec: 1 },
  { key: 'bidMM', label: 'MM Bid', side: 'Buy', exec: 0 },
  { key: 'askMM', label: 'MM Ask', side: 'Sell', exec: 0 },
]

const fmtSpread = (v: number | undefined) =>
  v == null || !Number.isFinite(v) ? '—' : fmtNumber(v, 0)

const expiryLabel = (iso: string) =>
  new Date(iso).toLocaleDateString('tr-TR', { month: 'short', year: '2-digit' }).toUpperCase()

export function Trader({ api, params }: IDockviewPanelProps<TraderParams>) {
  const rows = useMarket((s) => s.rows)
  const loaded = useMarket((s) => s.loaded)
  const loadPairs = useMarket((s) => s.loadPairs)
  const [search, setSearch] = useState(params.search ?? '')
  const [expiries, setExpiries] = useState<string[] | undefined>(params.expiries)
  const [open, setOpen] = useState<{ pairId: number; quote: Quote } | null>(null)

  useEffect(() => {
    if (!loaded) void loadPairs()
  }, [loaded, loadPairs])

  const persist = (p: Partial<TraderParams>) => api.updateParameters({ ...api.getParameters(), ...p })

  // Vade filtreleri: spot-vadeli pair'lerin en yakın 3 vadesi + takvim (CAL)
  const expiryOptions = useMemo(() => {
    const dates = [...new Set(rows.filter((r) => r.pairType !== 1 && r.futureExpireDate).map((r) => r.futureExpireDate!))]
    dates.sort()
    return dates.slice(0, 3)
  }, [rows])
  const hasCal = rows.some((r) => r.pairType === 1)
  const active = useMemo(
    () => expiries ?? [...expiryOptions.slice(0, 1), ...(hasCal ? ['CAL'] : [])],
    [expiries, expiryOptions, hasCal],
  )

  const visible = useMemo(() => {
    const q = search.trim().toUpperCase()
    return rows
      .filter((r) => {
        const okExp = r.pairType === 1 ? active.includes('CAL') : active.includes(r.futureExpireDate ?? '')
        return okExp && (!q || pairDisplayName(r).toUpperCase().includes(q))
      })
      .sort((a, b) => pairDisplayName(a).localeCompare(pairDisplayName(b)) || (a.futureExpireDate ?? '').localeCompare(b.futureExpireDate ?? ''))
  }, [rows, search, active])

  const toggleExp = (e: string) => {
    const next = active.includes(e) ? active.filter((x) => x !== e) : [...active, e]
    setExpiries(next)
    persist({ expiries: next })
  }

  return (
    <div className="panel trader">
      <div className="panel-toolbar">
        <input
          className="sp-input"
          placeholder="Ara…"
          value={search}
          onChange={(e) => {
            setSearch(e.target.value)
            persist({ search: e.target.value })
          }}
        />
        <div className="seg">
          {expiryOptions.map((d) => (
            <button key={d} className={`chip ${active.includes(d) ? 'on' : ''}`} onClick={() => toggleExp(d)}>
              {expiryLabel(d)}
            </button>
          ))}
          {hasCal && (
            <button className={`chip ${active.includes('CAL') ? 'on' : ''}`} onClick={() => toggleExp('CAL')}>
              CAL
            </button>
          )}
        </div>
        <div style={{ flex: 1 }} />
        <span className="panel-sub hide-narrow">{visible.length} pair</span>
      </div>
      <div className="trader-head">
        <span>Pair</span>
        {QUOTES.map((q) => (
          <span key={q.key} className={q.side === 'Buy' ? 'cell-buy' : 'cell-sell'}>
            {q.label}
          </span>
        ))}
        <span />
      </div>
      <div className="panel-body trader-rows">
        {visible.map((r) => (
          <TraderRow
            key={r.pairId}
            row={r}
            openQuote={open?.pairId === r.pairId ? open.quote : null}
            onOpen={(quote) => setOpen(quote ? { pairId: r.pairId, quote } : null)}
          />
        ))}
        {loaded && visible.length === 0 && <div className="placeholder muted">Filtreye uyan pair yok</div>}
      </div>
    </div>
  )
}

const TraderRow = memo(function TraderRow({
  row,
  openQuote,
  onOpen,
}: {
  row: PairRow
  openQuote: Quote | null
  onOpen: (q: Quote | null) => void
}) {
  const t = usePairTick(row.pairId)
  const props = useSettings((s) => s.orderProps[row.pairId])
  const [editProps, setEditProps] = useState(false)
  const value: Record<Quote, number | undefined> = {
    bidLM: t?.bidSpreadLM,
    askLM: t?.askSpreadLM,
    bidMM: t?.bidSpreadMM,
    askMM: t?.askSpreadMM,
  }
  const propsMissing = !props || !props.maxFutBuy || !props.maxFutSell

  return (
    <div className={`trader-row ${openQuote ? 'open' : ''}`}>
      <div className="trader-line">
        <span className="trader-name num" title={`${row.spotSymbol} / ${row.futureSymbol}`}>
          {pairDisplayName(row)}
          {row.pairType === 1 && <span className="sp-badge">CAL</span>}
        </span>
        {QUOTES.map((q) => (
          <button
            key={q.key}
            className={`quote ${q.side === 'Buy' ? 'buy' : 'sell'} ${openQuote === q.key ? 'sel' : ''}`}
            onClick={() => onOpen(openQuote === q.key ? null : q.key)}
          >
            {fmtSpread(value[q.key])}
          </button>
        ))}
        <button
          className={`ga-btn ${propsMissing ? 'warn' : ''}`}
          title={propsMissing ? 'Emir limitleri tanımlı değil' : 'Emir limitleri'}
          onClick={() => setEditProps(true)}
        >
          ⚙
        </button>
      </div>
      {openQuote && (
        <TicketEntry key={openQuote} row={row} quote={openQuote} initial={value[openQuote]} props={props} onClose={() => onOpen(null)} />
      )}
      {editProps && <OrderPropsDialog row={row} value={props} onClose={() => setEditProps(false)} />}
    </div>
  )
})

function TicketEntry({
  row,
  quote,
  initial,
  props,
  onClose,
}: {
  row: PairRow
  quote: Quote
  initial: number | undefined
  props: OrderProps | undefined
  onClose: () => void
}) {
  const q = QUOTES.find((x) => x.key === quote)!
  const accountId = useAccounts((s) => s.selectedId)
  const accountName = useSession((s) => s.me?.accounts.find((a) => a.accountId === accountId)?.accountName ?? `#${accountId}`)
  const [qty, setQty] = useState('')
  const [spread, setSpread] = useState(initial != null && Number.isFinite(initial) ? String(Math.round(initial)) : '')
  const [opts, setOpts] = useState({ ss: false, mo: false, por: false, n1: false })
  const [cs, setCs] = useState('')
  const [busy, setBusy] = useState(false)
  const qtyRef = useRef<HTMLInputElement>(null)

  useEffect(() => qtyRef.current?.focus(), [])

  const send = async () => {
    if (accountId == null) return notify('error', 'Emir göndermek için hesap seçin')
    const quantity = Number(qty)
    const spreadNum = Number(spread)
    if (!Number.isInteger(quantity) || quantity <= 0) return notify('error', 'Geçerli bir miktar girin')
    if (!Number.isFinite(spreadNum)) return notify('error', 'Geçerli bir spread girin')
    let contractSize = 0
    if (opts.n1) {
      contractSize = Number(cs)
      if (!Number.isInteger(contractSize) || contractSize <= 0) return notify('error', '1N için kontrat büyüklüğü girin')
    }
    const p = props ?? { maxFutBuy: 0, maxFutSell: 0, mmTif: 0 }
    const b = (x: boolean) => (x ? 1 : 0)
    // Engine'in beklediği biçim (eski client ile aynı)
    const execParams = `mmtif:${p.mmTif};msfq:${p.maxFutSell};mbfq:${p.maxFutBuy};por:${b(opts.por)};amo:${b(opts.mo)};ss:${b(opts.ss)};cs:${contractSize}`

    const ok = await confirmDialog({
      title: 'Ticket gönder',
      okText: q.side === 'Buy' ? 'AL gönder' : 'SAT gönder',
      danger: q.side === 'Sell',
      body: (
        <div className="confirm-body">
          <div className="confirm-main">
            <span className={q.side === 'Buy' ? 'cell-buy' : 'cell-sell'}>{q.side === 'Buy' ? 'AL' : 'SAT'}</span>{' '}
            <b>{pairDisplayName(row)}</b> · {quantity} lot @ <b className="num">{spreadNum}</b> ({q.exec === 1 ? 'LM' : 'MM'})
          </div>
          <div className="muted">Hesap: {accountName}</div>
          {(opts.ss || opts.mo || opts.por || opts.n1) && (
            <div className="muted">
              {[opts.ss && 'Açığa satış', opts.mo && 'MO', opts.por && 'POR', opts.n1 && `Kontrat: ${contractSize}`].filter(Boolean).join(' · ')}
            </div>
          )}
        </div>
      ),
    })
    if (!ok) return
    setBusy(true)
    const r = await commands.newTicket({
      accountId, pairId: row.pairId, side: q.side, quantity, spread: spreadNum, execType: q.exec, execParams,
    })
    setBusy(false)
    if (r.ok) {
      notify('success', `Ticket gönderildi: ${pairDisplayName(row)} ${q.side} ${quantity}`)
      onClose()
    }
  }

  const toggle = (k: keyof typeof opts) => setOpts((o) => ({ ...o, [k]: !o[k] }))

  return (
    <form
      className={`ticket-entry ${q.side === 'Buy' ? 'buy' : 'sell'}`}
      onSubmit={(e) => {
        e.preventDefault()
        void send()
      }}
      onKeyDown={(e) => e.key === 'Escape' && onClose()}
    >
      <span className={`side-tag ${q.side === 'Buy' ? 'cell-buy' : 'cell-sell'}`}>
        {q.side === 'Buy' ? 'AL' : 'SAT'} {q.exec === 1 ? 'LM' : 'MM'}
      </span>
      <label>
        Lot
        <input ref={qtyRef} className="sp-input num" inputMode="numeric" value={qty} onChange={(e) => setQty(e.target.value)} />
      </label>
      <label>
        Spread
        <input className="sp-input num" inputMode="numeric" value={spread} onChange={(e) => setSpread(e.target.value)} />
      </label>
      <div className="seg opts">
        <button type="button" className={`chip ${opts.ss ? 'on' : ''}`} title="Açığa satış" onClick={() => toggle('ss')}>SS</button>
        <button type="button" className={`chip ${opts.mo ? 'on' : ''}`} title="MO" onClick={() => toggle('mo')}>MO</button>
        <button type="button" className={`chip ${opts.por ? 'on' : ''}`} title="POR" onClick={() => toggle('por')}>POR</button>
        <button type="button" className={`chip ${opts.n1 ? 'on' : ''}`} title="Özel kontrat büyüklüğü" onClick={() => toggle('n1')}>1N</button>
      </div>
      {opts.n1 && (
        <input className="sp-input num cs-input" placeholder="Kontrat" value={cs} onChange={(e) => setCs(e.target.value)} />
      )}
      <button type="submit" className={`sp-btn ${q.side === 'Buy' ? 'buy' : 'sell'}`} disabled={busy}>
        Gönder
      </button>
      <button type="button" className="ga-btn" title="Kapat (Esc)" onClick={onClose}>
        ✕
      </button>
    </form>
  )
}

function OrderPropsDialog({ row, value, onClose }: { row: PairRow; value: OrderProps | undefined; onClose: () => void }) {
  const save = useSettings((s) => s.setOrderProps)
  const [buy, setBuy] = useState(String(value?.maxFutBuy ?? ''))
  const [sell, setSell] = useState(String(value?.maxFutSell ?? ''))
  const [tif, setTif] = useState(String(value?.mmTif ?? 0))
  return (
    <FormDialog
      title={`Emir limitleri — ${pairDisplayName(row)}`}
      onCancel={onClose}
      onOk={async () => {
        const n = (s: string) => {
          const v = Number(s)
          if (!Number.isInteger(v) || v < 0) throw new Error('Değerler 0 veya pozitif tam sayı olmalı')
          return v
        }
        await save(row.pairId, { maxFutBuy: n(buy), maxFutSell: n(sell), mmTif: n(tif) })
        onClose()
      }}
    >
      <label>
        Maks. vadeli alış
        <input className="sp-input num" autoFocus value={buy} onChange={(e) => setBuy(e.target.value)} />
      </label>
      <label>
        Maks. vadeli satış
        <input className="sp-input num" value={sell} onChange={(e) => setSell(e.target.value)} />
      </label>
      <label>
        MM TIF
        <input className="sp-input num" value={tif} onChange={(e) => setTif(e.target.value)} />
      </label>
    </FormDialog>
  )
}
