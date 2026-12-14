import { fmtNumber } from '../utils/format'
import { Fragment, memo, useEffect, useMemo, useRef, useState } from 'react'
import type { IDockviewPanelProps } from 'dockview-react'
import { pairDisplayName, useMarket, usePairTick } from '../stores/market'
import { useAccounts } from '../stores/account'
import { useSettings, type OrderProps } from '../stores/settings'
import { commands } from '../api/commands'
import { confirmDialog, FormDialog } from '../components/Dialogs'
import { PromptDialog } from '../components/PromptDialog'
import { Icon } from '../components/Icon'
import { notify } from '../stores/notify'
import { useSession } from '../stores/session'
import type { PairRow } from '../api/types'

/**
 * Spread Trader — eski Spread Client v2 düzeni (ucSpreadList + ucSpreadRow2).
 * Satır: kontrat etiketi + QB / QA / HB / HA düğmeleri ve değer kutuları
 * (QB = LM Bid, QA = LM Ask, HB = MM Bid, HA = MM Ask). Düğmeye basınca satır açılır:
 * seçilen kutu ok tuşlu fiyat olur, altında miktar ve Send; solda ⚙ SS @MO POR 1:n.
 * Aynı anda tek düğme seçilidir; seçili düğmeye tekrar basmak satırı kapatır.
 */

interface TraderParams {
  search?: string
  /** Seçili vade filtreleri (ISO tarih) + 'CAL' */
  expiries?: string[]
}

type Quote = 'bidLM' | 'askLM' | 'bidMM' | 'askMM'
const QUOTES: { key: Quote; btn: string; label: string; side: 'Buy' | 'Sell'; exec: 0 | 1 }[] = [
  { key: 'bidLM', btn: 'QB', label: 'LM Bid', side: 'Buy', exec: 1 },
  { key: 'askLM', btn: 'QA', label: 'LM Ask', side: 'Sell', exec: 1 },
  { key: 'bidMM', btn: 'HB', label: 'MM Bid', side: 'Buy', exec: 0 },
  { key: 'askMM', btn: 'HA', label: 'MM Ask', side: 'Sell', exec: 0 },
]
/** Satır ızgarasında kutunun kolonu (1: etiket, sonra her kotasyon için düğme + kutu) */
const boxCol = (i: number) => 3 + i * 2

/** Vade düğmesi: ay kodu (eski client GetMonthCode) */
const monthCode = (iso: string) => String(new Date(iso).getMonth() + 1).padStart(2, '0')
const EXPIRY_SLOTS = 3
/** Emir limiti tanımlı değilse (veya 0) gönderilen maks. vadeli alış / satış miktarı */
const DEFAULT_MAX_FUT = 25

export function Trader({ api, params }: IDockviewPanelProps<TraderParams>) {
  const rows = useMarket((s) => s.rows)
  const loaded = useMarket((s) => s.loaded)
  const loadPairs = useMarket((s) => s.loadPairs)
  const [search, setSearch] = useState(params.search ?? '')
  const [expiries, setExpiries] = useState<string[] | undefined>(params.expiries)

  useEffect(() => {
    if (!loaded) void loadPairs()
  }, [loaded, loadPairs])

  const persist = (p: Partial<TraderParams>) => api.updateParameters({ ...api.getParameters(), ...p })

  // Vade filtreleri: spot-vadeli pair'lerin en yakın 3 vadesi + takvim (CAL)
  const expiryOptions = useMemo(() => {
    const dates = [...new Set(rows.filter((r) => r.pairType !== 1 && r.futureExpireDate).map((r) => r.futureExpireDate!))]
    dates.sort()
    return dates.slice(0, EXPIRY_SLOTS)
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
  const setSearchP = (v: string) => {
    setSearch(v)
    persist({ search: v })
  }

  return (
    <div className="panel trader">
      <div className="panel-toolbar tr-toolbar">
        <span className="tr-search-ico">
          <Icon name="search" size={13} />
        </span>
        <input className="sp-input tr-search" placeholder="Ara…" value={search} onChange={(e) => setSearchP(e.target.value)} />
        <button className="sp-btn tr-tool" title="Aramayı temizle" disabled={!search} onClick={() => setSearchP('')}>
          ✕
        </button>
        <div className="tr-exp">
          {Array.from({ length: EXPIRY_SLOTS }, (_, i) => expiryOptions[i]).map((d, i) =>
            d ? (
              <button
                key={d}
                className={`sp-btn tr-tool ${active.includes(d) ? 'primary' : ''}`}
                title={new Date(d).toLocaleDateString('tr-TR')}
                onClick={() => toggleExp(d)}
              >
                {monthCode(d)}
              </button>
            ) : (
              <button key={`empty-${i}`} className="sp-btn tr-tool" disabled>
                –
              </button>
            ),
          )}
          <button
            className={`sp-btn tr-tool ${active.includes('CAL') ? 'primary' : ''}`}
            title="Takvim (vadeli ↔ vadeli) pair'leri"
            disabled={!hasCal}
            onClick={() => toggleExp('CAL')}
          >
            CAL
          </button>
        </div>
        <div style={{ flex: 1 }} />
        <span className="panel-sub hide-narrow">{visible.length} pair</span>
      </div>
      <div className="panel-body trader-rows">
        {visible.map((r) => (
          <TraderRow key={r.pairId} row={r} />
        ))}
        {loaded && visible.length === 0 && <div className="placeholder muted">Filtreye uyan pair yok</div>}
      </div>
    </div>
  )
}

const TraderRow = memo(function TraderRow({ row }: { row: PairRow }) {
  const t = usePairTick(row.pairId)
  const props = useSettings((s) => s.orderProps[row.pairId])
  const accountId = useAccounts((s) => s.selectedId)
  const accountName = useSession((s) => s.me?.accounts.find((a) => a.accountId === accountId)?.accountName ?? `#${accountId}`)

  const [sel, setSel] = useState<Quote | null>(null)
  const [price, setPrice] = useState<number | null>(null)
  const [qty, setQty] = useState<number | null>(0)
  // SS / @MO / POR / 1:n satırın durumudur (eski client gibi satır kapanınca sıfırlanmaz)
  const [opts, setOpts] = useState({ ss: false, mo: false, por: false, n1: false })
  const [editProps, setEditProps] = useState(false)
  const [askCs, setAskCs] = useState(false)
  const [busy, setBusy] = useState(false)

  const value: Record<Quote, number | undefined> = {
    bidLM: t?.bidSpreadLM,
    askLM: t?.askSpreadLM,
    bidMM: t?.bidSpreadMM,
    askMM: t?.askSpreadMM,
  }
  const propsMissing = !props || !props.maxFutBuy || !props.maxFutSell
  const selIdx = QUOTES.findIndex((q) => q.key === sel)
  const q = selIdx >= 0 ? QUOTES[selIdx] : null

  const choose = (k: Quote) => {
    if (sel === k) return setSel(null)
    const v = value[k]
    setSel(k)
    // Seçilen kutu o anki değerle başlar (eski client: seQuote.Value = spread)
    setPrice(v != null && Number.isFinite(v) ? Math.round(v) : null)
  }

  const send = async (contractSize: number) => {
    if (!q) return
    if (accountId == null) return notify('error', 'Emir göndermek için hesap seçin')
    if (qty == null || !Number.isInteger(qty) || qty <= 0) return notify('error', 'Geçerli bir miktar girin')
    if (price == null || !Number.isFinite(price)) return notify('error', 'Geçerli bir spread girin')
    // Emir limiti tanımsız / 0 ise maks. vadeli alış-satış varsayılan 25 gider
    const p = {
      maxFutBuy: props?.maxFutBuy || DEFAULT_MAX_FUT,
      maxFutSell: props?.maxFutSell || DEFAULT_MAX_FUT,
      mmTif: props?.mmTif ?? 0,
    }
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
            <b>{pairDisplayName(row)}</b> · {qty} lot @ <b className="num">{fmtNumber(price, 0)}</b> ({q.exec === 1 ? 'LM' : 'MM'})
          </div>
          <div className="muted">Hesap: {accountName}</div>
          {(opts.ss || opts.mo || opts.por || opts.n1) && (
            <div className="muted">
              {[opts.ss && 'Açığa satış', opts.mo && '@MO', opts.por && 'POR', opts.n1 && `Kontrat: ${contractSize}`].filter(Boolean).join(' · ')}
            </div>
          )}
        </div>
      ),
    })
    if (!ok) return
    setBusy(true)
    const r = await commands.newTicket({
      accountId, pairId: row.pairId, side: q.side, quantity: qty, spread: price, execType: q.exec, execParams,
    })
    setBusy(false)
    if (r.ok) notify('success', `Ticket gönderildi: ${pairDisplayName(row)} ${q.side} ${qty}`)
  }

  // 1:n işaretliyse kontrat büyüklüğü Send'e basınca sorulur (eski client frmEnterContractSize)
  const onSend = () => (opts.n1 ? setAskCs(true) : void send(0))
  const canSend = !!q && qty != null && qty > 0 && !busy
  const toggle = (k: keyof typeof opts) => setOpts((o) => ({ ...o, [k]: !o[k] }))
  const onKey = (e: React.KeyboardEvent) => {
    if (e.key === 'Escape') setSel(null)
    else if (e.key === 'Enter' && canSend) onSend()
  }

  return (
    <div className={`trader-row ${q ? 'open' : ''}`}>
      {/* Klavye yalnız satırın kendi kutularında: satır içindeki dialoglara (1:n, ⚙) karışmasın */}
      <div className="tr-grid tr-line" onKeyDown={onKey}>
        <span className={`tr-name num ${row.pairType === 1 ? 'cal' : ''}`} title={`${row.spotSymbol} / ${row.futureSymbol}`}>
          {pairDisplayName(row)}
        </span>
        {QUOTES.map((x) => {
          const v = value[x.key]
          const side = x.side === 'Buy' ? 'buy' : 'sell'
          return (
            <Fragment key={x.key}>
              <button
                className={`tr-qbtn ${side} ${sel === x.key ? 'on' : ''}`}
                title={`${x.label} (${x.side === 'Buy' ? 'alış' : 'satış'}, ${x.exec === 1 ? 'LM' : 'MM'})`}
                onClick={() => choose(x.key)}
              >
                {x.btn}
              </button>
              {sel === x.key ? (
                <NumSpin className="tr-box edit" value={price} onChange={setPrice} autoFocus />
              ) : (
                <span className={`tr-box num ${!v ? 'zero' : ''}`} onClick={() => choose(x.key)}>
                  {v != null && Number.isFinite(v) ? fmtNumber(v, 0) : '0'}
                </span>
              )}
            </Fragment>
          )
        })}
      </div>
      {q && (
        <div className="tr-grid tr-detail" onKeyDown={onKey}>
          <div className="tr-opts">
            <button
              className={`tr-opt ${propsMissing ? 'warn' : ''}`}
              title={propsMissing ? `Emir limitleri tanımlı değil: maks. vadeli alış/satış ${DEFAULT_MAX_FUT} gönderilir` : 'Emir limitleri'}
              onClick={() => setEditProps(true)}
            >
              ⚙
            </button>
            <button className={`tr-opt ${opts.ss ? 'on' : ''}`} title="Açığa satış" onClick={() => toggle('ss')}>SS</button>
            {/* @MO ve POR gizli (kullanıcı isteği); gönderimde amo:0, por:0 gider */}
            <button className={`tr-opt ${opts.n1 ? 'on' : ''}`} title="Özel kontrat büyüklüğü (Send'de sorulur)" onClick={() => toggle('n1')}>1:n</button>
          </div>
          <NumSpin className="tr-box tr-qty" style={{ gridColumn: boxCol(selIdx) }} value={qty} min={0} onChange={setQty} title="Miktar (lot)" />
          <button
            className={`sp-btn tr-send ${q.side === 'Buy' ? 'buy' : 'sell'} ${sel === 'askMM' ? 'left' : ''}`}
            style={sel === 'askMM' ? { gridColumn: `${boxCol(selIdx) - 2} / ${boxCol(selIdx)}` } : { gridColumn: `${boxCol(selIdx) + 1} / span 2` }}
            disabled={!canSend}
            onClick={onSend}
          >
            Send
          </button>
        </div>
      )}
      {editProps && <OrderPropsDialog row={row} value={props} onClose={() => setEditProps(false)} />}
      {askCs && (
        <PromptDialog
          title={`Kontrat büyüklüğü — ${pairDisplayName(row)}`}
          label="Kontrat büyüklüğü (1:n)"
          initial=""
          okText="Devam"
          onCancel={() => setAskCs(false)}
          onOk={(v) => {
            const cs = Number(v)
            if (!Number.isInteger(cs) || cs <= 0) throw new Error('Pozitif tam sayı girin')
            setAskCs(false)
            void send(cs)
          }}
        />
      )}
    </div>
  )
})

/**
 * Ok tuşlu tam sayı kutusu (eski client SpinEdit): ↑/↓ ±1, Shift ile ±10;
 * binlik ayırıcıyla gösterilir.
 */
function NumSpin({
  value,
  onChange,
  min,
  className = '',
  style,
  title,
  autoFocus,
}: {
  value: number | null
  onChange: (v: number | null) => void
  min?: number
  className?: string
  style?: React.CSSProperties
  title?: string
  autoFocus?: boolean
}) {
  const fmt = (v: number | null) => (v == null ? '' : fmtNumber(v, 0))
  const [text, setText] = useState(() => fmt(value))
  const ref = useRef<HTMLInputElement>(null)

  useEffect(() => {
    if (autoFocus) ref.current?.select()
  }, [autoFocus])

  const parse = (s: string) => {
    const raw = s.replace(/[^\d-]/g, '')
    if (raw === '' || raw === '-') return null
    const n = Number(raw)
    return Number.isFinite(n) ? n : null
  }
  const set = (n: number | null) => {
    if (n != null && min != null && n < min) n = min
    setText(fmt(n))
    onChange(n)
  }
  const step = (d: number) => set((parse(text) ?? 0) + d)

  return (
    <span className={`num-spin ${className}`} style={style} title={title}>
      <input
        ref={ref}
        className="num"
        inputMode="numeric"
        autoFocus={autoFocus}
        value={text}
        onChange={(e) => {
          setText(e.target.value)
          onChange(parse(e.target.value))
        }}
        onBlur={() => setText(fmt(parse(text)))}
        onKeyDown={(e) => {
          if (e.key === 'ArrowUp' || e.key === 'ArrowDown') {
            e.preventDefault()
            step((e.key === 'ArrowUp' ? 1 : -1) * (e.shiftKey ? 10 : 1))
          }
        }}
      />
      <span className="num-spin-arrows">
        <button type="button" tabIndex={-1} onClick={() => step(1)} aria-label="Artır">▲</button>
        <button type="button" tabIndex={-1} onClick={() => step(-1)} aria-label="Azalt">▼</button>
      </span>
    </span>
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
