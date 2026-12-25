import { fmtNumber } from '../utils/format'
import { useCallback, useEffect, useMemo, useRef, useState } from 'react'
import type { IDockviewPanelProps } from 'dockview-react'
import { AgGridReact } from 'ag-grid-react'
import type { ColDef, ColumnState, GridApi, ICellRendererParams, ValueFormatterParams } from 'ag-grid-community'
import { gridTheme } from './agTheme'
import { ColumnsMenu } from '../components/ColumnsMenu'
import { DONE_TICKET, isOrderDone, orderKey, useSelectedAccountData } from '../stores/account'
import { useMarket } from '../stores/market'
import { commands } from '../api/commands'
import { confirmDialog, FormDialog } from '../components/Dialogs'
import type { Order, StopOrder, Ticket } from '../api/types'

/** OMS (eski ucOMS): Tickets / BIST Orders / Stop Orders */

type Tab = 'tickets' | 'orders' | 'stops'

interface OmsParams {
  tab?: Tab
  hideDone?: boolean
  columns?: Partial<Record<Tab, ColumnState[]>>
}

const fmtTime = (p: ValueFormatterParams) =>
  p.value ? new Date(p.value).toLocaleTimeString('tr-TR', { hour12: false }) : ''
const fmtNum = (digits: number, maxDigits = digits) => (p: ValueFormatterParams) =>
  fmtNumber(p.value, digits, maxDigits)
const sideClass = (p: { value: string }) => (p.value === 'Buy' || p.value === 'B' ? 'cell-buy' : 'cell-sell')

function statusClass(s: string) {
  if (s === 'Rejected') return 'st st-rej'
  if (s === 'Filled' || s === 'Done') return 'st st-fill'
  if (s === 'Canceled' || s === 'Cancelled') return 'st st-cxl'
  return 'st st-work'
}

/** Ticket'ın güncel piyasa spread'i (eski client'taki Cur.Spd). */
function currentSpread(t: Ticket): number | null {
  if (t.leavesQty <= 0) return null
  const k = useMarket.getState().getLast(t.pairId)
  if (!k) return null
  if (t.execType === 1) return t.side === 'Buy' ? k.bidSpreadLM : k.askSpreadLM
  return t.side === 'Buy' ? k.bidSpreadMM : k.askSpreadMM
}

/** BIST emir durum kodu (FIX OrdStatus) → açıklama */
const ORDER_STATUS_LABEL: Record<string, string> = {
  N: 'Yeni',
  A: 'Kısmi Ger.',
  F: 'Gerçekleşti',
  C: 'İptal',
  R: 'Ret',
}

export function OMS({ api, params }: IDockviewPanelProps<OmsParams>) {
  const [accountId, data] = useSelectedAccountData()
  const symbols = useMarket((s) => s.symbols)
  const [tab, setTab] = useState<Tab>(params.tab ?? 'tickets')
  const [hideDone, setHideDone] = useState(params.hideDone ?? false)
  const [edit, setEdit] = useState<{ kind: 'order'; o: Order } | null>(null)
  const gridRef = useRef<GridApi | null>(null)

  const persist = useCallback((p: Partial<OmsParams>) => api.updateParameters({ ...api.getParameters(), ...p }), [api])

  const tickets = useMemo(() => {
    const all = [...data.tickets.values()]
    return hideDone ? all.filter((t) => !DONE_TICKET.has(t.status)) : all
  }, [data.tickets, hideDone])
  const orders = useMemo(() => {
    const all = [...data.orders.values()]
    return hideDone ? all.filter((o) => !isOrderDone(o)) : all
  }, [data.orders, hideDone])
  const stops = useMemo(() => {
    const all = [...data.stopOrders.values()]
    return hideDone ? all.filter((s) => s.status === 1) : all
  }, [data.stopOrders, hideDone])

  const workingTickets = useMemo(() => [...data.tickets.values()].filter((t) => !DONE_TICKET.has(t.status) && t.leavesQty > 0), [data.tickets])

  // Cur.Spd kolonu canlı: tick'lerde yalnızca o kolonu yenile
  useEffect(() => {
    if (tab !== 'tickets') return
    let pending = false
    return useMarket.getState().subscribeTicks(() => {
      if (pending) return
      pending = true
      setTimeout(() => {
        pending = false
        gridRef.current?.refreshCells({ columns: ['curSpread'] })
      }, 500)
    })
  }, [tab])

  const cancelTicket = useCallback(
    async (t: Ticket) => {
      if (accountId == null) return
      if (await confirmDialog({ title: 'Ticket iptal', body: `${t.ticker} ${t.side} ${t.leavesQty} (#${t.ticketId}) iptal edilsin mi?`, okText: 'İptal et', danger: true }))
        await commands.cancelTicket(accountId, t.ticketId)
    },
    [accountId],
  )
  const cancelOrder = useCallback(
    async (o: Order) => {
      if (accountId == null) return
      if (await confirmDialog({ title: 'Emir iptal', body: `${o.symbol} ${o.side} ${o.leavesQty} @ ${o.price} iptal edilsin mi?`, okText: 'İptal et', danger: true }))
        await commands.cancelOrder(accountId, o.orderToken, o.channel)
    },
    [accountId],
  )
  const cancelStop = useCallback(
    async (s: StopOrder) => {
      if (accountId == null) return
      if (await confirmDialog({ title: 'Stop emir iptal', body: `#${s.stopOrderId} iptal edilsin mi?`, okText: 'İptal et', danger: true }))
        await commands.cancelStopOrder(accountId, s.stopOrderId)
    },
    [accountId],
  )

  const cancelAll = async () => {
    if (accountId == null || workingTickets.length === 0) return
    if (!(await confirmDialog({ title: 'Tümünü iptal', body: `${workingTickets.length} açık ticket iptal edilsin mi?`, okText: 'Tümünü iptal et', danger: true })))
      return
    for (const t of workingTickets) await commands.cancelTicket(accountId, t.ticketId)
  }

  const ticketCols = useMemo<ColDef<Ticket>[]>(
    () => [
      { field: 'ticketId', headerName: 'T.ID', initialWidth: 110, type: 'numeric', cellClass: 'num muted' },
      { field: 'timeStamp', headerName: 'Zaman', initialWidth: 84, type: 'numeric', valueFormatter: fmtTime, cellClass: 'num', initialSort: 'desc' },
      { field: 'ticker', headerName: 'Ticker', initialWidth: 100, cellClass: 'num' },
      { field: 'side', headerName: 'Yön', initialWidth: 64, cellClass: sideClass },
      { field: 'execType', headerName: 'Tip', initialWidth: 56, valueFormatter: (p) => (p.value === 1 ? 'LM' : 'MM') },
      { field: 'quantity', headerName: 'Lot', initialWidth: 70, type: 'numeric', cellClass: 'num' },
      {
        field: 'cumQty',
        headerName: 'Gerç.',
        initialWidth: 70,
        type: 'numeric',
        cellClass: 'num',
        // Gerçekleşme oranı kadar soldan transparan yeşil dolgu
        cellStyle: (p) => {
          const q = p.data?.quantity ?? 0
          const pct = q > 0 ? Math.min(100, Math.max(0, ((p.data?.cumQty ?? 0) / q) * 100)) : 0
          return pct > 0
            ? { background: `linear-gradient(to right, color-mix(in srgb, var(--sp-up) 28%, transparent) ${pct}%, transparent ${pct}%)` }
            : { background: 'none' }
        },
        tooltipValueGetter: (p) => (p.data && p.data.quantity > 0 ? `%${Math.round((p.data.cumQty / p.data.quantity) * 100)} gerçekleşti` : null),
      },
      { field: 'leavesQty', headerName: 'Kalan', initialWidth: 70, type: 'numeric', cellClass: 'num' },
      {
        field: 'spread',
        headerName: 'Px',
        initialWidth: 120,
        type: 'numeric',
        cellClass: 'num',
        valueFormatter: fmtNum(0),
        cellRenderer: (p: ICellRendererParams<Ticket>) =>
          p.data && accountId != null ? <PxCell accountId={accountId} t={p.data} text={p.valueFormatted ?? ''} /> : p.valueFormatted,
        // Düzenleme kutusundayken tuşları grid'e bırakma (Enter/ok tuşları/Esc input'a ait)
        suppressKeyboardEvent: (p) => (p.event.target as HTMLElement).tagName === 'INPUT',
      },
      { field: 'avgSpread', headerName: 'Ort. Px', initialWidth: 80, type: 'numeric', cellClass: 'num', valueFormatter: fmtNum(1) },
      {
        colId: 'curSpread',
        headerName: 'Cur.Spd',
        initialWidth: 80,
        type: 'numeric',
        cellClass: 'num muted',
        valueGetter: (p) => (p.data ? currentSpread(p.data) : null),
        valueFormatter: fmtNum(0),
      },
      { field: 'status', headerName: 'Durum', initialWidth: 96, cellClass: (p) => statusClass(p.value) },
      { field: 'reason', headerName: 'Açıklama', initialFlex: 1, minWidth: 120, cellClass: 'muted' },
      { field: 'owner', headerName: 'Kullanıcı', initialWidth: 90, cellClass: 'muted' },
      {
        colId: 'act',
        headerName: '',
        initialWidth: 70,
        initialPinned: 'right',
        sortable: false,
        cellRenderer: (p: ICellRendererParams<Ticket>) =>
          p.data && !DONE_TICKET.has(p.data.status) && p.data.leavesQty > 0 ? (
            <button className="mini danger" onClick={() => void cancelTicket(p.data!)}>İptal</button>
          ) : null,
      },
    ],
    [cancelTicket, accountId],
  )

  const orderCols = useMemo<ColDef<Order>[]>(
    () => [
      { field: 'timeStamp', headerName: 'Zaman', initialWidth: 84, type: 'numeric', valueFormatter: fmtTime, cellClass: 'num', initialSort: 'desc' },
      { field: 'symbol', headerName: 'Sembol', initialWidth: 120, cellClass: 'num' },
      { field: 'side', headerName: 'Yön', initialWidth: 60, cellClass: sideClass },
      { field: 'quantity', headerName: 'Lot', initialWidth: 70, type: 'numeric', cellClass: 'num' },
      { field: 'cumQty', headerName: 'Gerç.', initialWidth: 70, type: 'numeric', cellClass: 'num' },
      { field: 'leavesQty', headerName: 'Kalan', initialWidth: 70, type: 'numeric', cellClass: 'num' },
      { field: 'price', headerName: 'Fiyat', initialWidth: 84, type: 'numeric', cellClass: 'num', valueFormatter: fmtNum(2, 4) },
      { field: 'avgPrice', headerName: 'Ort. Fiyat', initialWidth: 90, type: 'numeric', cellClass: 'num', valueFormatter: fmtNum(3) },
      {
        field: 'orderStatus',
        headerName: 'Durum',
        initialWidth: 110,
        valueFormatter: (p) => ORDER_STATUS_LABEL[p.value as string] ?? p.value ?? '',
        tooltipValueGetter: (p) => (p.value ? `Kod: ${p.value}` : null),
      },
      {
        field: 'statusReason',
        headerName: 'Neden',
        initialWidth: 180,
        // R: ret nedeni (kırmızı), C: iptal nedeni
        cellClass: (p) => (p.data?.orderStatus === 'R' ? 'down' : 'muted'),
        tooltipValueGetter: (p) => (p.data?.statusReason ? `${p.data.statusReason} (kod ${p.data.cancelReason})` : null),
      },
      { field: 'description', headerName: 'Açıklama', initialFlex: 1, minWidth: 120, cellClass: 'muted' },
      { field: 'orderToken', headerName: 'Token', initialWidth: 120, cellClass: 'num muted' },
      { field: 'ticketId', headerName: 'T.ID', initialWidth: 110, type: 'numeric', cellClass: 'num muted' },
      {
        colId: 'act',
        headerName: '',
        initialWidth: 124,
        initialPinned: 'right',
        sortable: false,
        cellRenderer: (p: ICellRendererParams<Order>) =>
          p.data && !isOrderDone(p.data) ? (
            <span className="row-actions">
              <button className="mini" onClick={() => setEdit({ kind: 'order', o: p.data! })}>Düzelt</button>
              <button className="mini danger" onClick={() => void cancelOrder(p.data!)}>İptal</button>
            </span>
          ) : null,
      },
    ],
    [cancelOrder],
  )

  const stopCols = useMemo<ColDef<StopOrder>[]>(
    () => [
      { field: 'stopOrderId', headerName: 'ID', initialWidth: 110, type: 'numeric', cellClass: 'num muted' },
      {
        colId: 'symbol',
        headerName: 'Sembol',
        initialWidth: 120,
        cellClass: 'num',
        valueGetter: (p) => (p.data ? (symbols.get(p.data.orderbookId)?.code ?? `#${p.data.orderbookId}`) : ''),
      },
      { field: 'side', headerName: 'Yön', initialWidth: 60, cellClass: sideClass },
      { field: 'qty', headerName: 'Lot', initialWidth: 70, type: 'numeric', cellClass: 'num' },
      {
        colId: 'rule',
        headerName: 'Kural',
        initialFlex: 1,
        valueGetter: (p) => {
          const s = p.data
          if (!s) return ''
          if (s.ruleType === 0) return `Günlük değişim: ${s.ruleValue}%`
          return `Fiyat ${s.side === 'B' ? '≥' : '≤'} ${s.ruleValue}`
        },
      },
      { field: 'status', headerName: 'Durum', initialWidth: 90, valueFormatter: (p) => (p.value === 1 ? 'Aktif' : 'Pasif') },
      {
        colId: 'act',
        headerName: '',
        initialWidth: 70,
        initialPinned: 'right',
        sortable: false,
        cellRenderer: (p: ICellRendererParams<StopOrder>) =>
          p.data?.status === 1 ? (
            <button className="mini danger" onClick={() => void cancelStop(p.data!)}>İptal</button>
          ) : null,
      },
    ],
    [symbols, cancelStop],
  )

  // Kolon durumunu sekme bazında layout'a kaydet
  const saveTimer = useRef<ReturnType<typeof setTimeout>>(undefined)
  const saveCols = () => {
    clearTimeout(saveTimer.current)
    saveTimer.current = setTimeout(() => {
      const st = gridRef.current?.getColumnState()
      if (st) persist({ columns: { ...(api.getParameters<OmsParams>().columns ?? {}), [tab]: st } })
    }, 500)
  }

  const common = {
    theme: gridTheme,
    defaultColDef: { resizable: true, sortable: true },
    animateRows: false,
    onGridReady: (e: { api: GridApi }) => {
      gridRef.current = e.api
      const st = params.columns?.[tab]
      if (st) e.api.applyColumnState({ state: st, applyOrder: true })
    },
    onColumnResized: (e: { finished: boolean; source: string }) => e.finished && e.source.startsWith('ui') && saveCols(),
    onColumnMoved: (e: { finished: boolean; source: string }) => e.finished && e.source.startsWith('ui') && saveCols(),
    onSortChanged: (e: { source: string }) => e.source.startsWith('ui') && saveCols(),
    overlayNoRowsTemplate: accountId == null ? 'Hesap seçilmedi' : data.loading ? 'Yükleniyor…' : '<span class="muted">Kayıt yok</span>',
  }

  const counts = {
    tickets: [...data.tickets.values()].filter((t) => !DONE_TICKET.has(t.status)).length,
    orders: [...data.orders.values()].filter((o) => !isOrderDone(o)).length,
    stops: [...data.stopOrders.values()].filter((s) => s.status === 1).length,
  }

  return (
    <div className="panel">
      <div className="panel-toolbar">
        <div className="tabs">
          {(
            [
              ['tickets', 'Tickets'],
              ['orders', 'BIST Emirleri'],
              ['stops', 'Stop Emirleri'],
            ] as const
          ).map(([k, label]) => (
            <button
              key={k}
              className={`tab ${tab === k ? 'on' : ''}`}
              onClick={() => {
                setTab(k)
                persist({ tab: k })
              }}
            >
              {label}
              {counts[k] > 0 && <span className="sp-badge warn">{counts[k]}</span>}
            </button>
          ))}
        </div>
        <div style={{ flex: 1 }} />
        <ColumnsMenu key={tab} grid={() => gridRef.current} onChange={saveCols} />
        <label className="check hide-narrow">
          <input
            type="checkbox"
            checked={hideDone}
            onChange={(e) => {
              setHideDone(e.target.checked)
              persist({ hideDone: e.target.checked })
            }}
          />
          Bitenleri gizle
        </label>
        {tab === 'tickets' && (
          <button className="sp-btn danger-outline" disabled={workingTickets.length === 0} onClick={() => void cancelAll()}>
            Tümünü iptal
          </button>
        )}
      </div>
      <div className="panel-body">
        {data.error && <div className="placeholder down">Veri alınamadı: {data.error}</div>}
        {!data.error && tab === 'tickets' && (
          <AgGridReact<Ticket> key="t" {...common} rowData={tickets} columnDefs={ticketCols} getRowId={(p) => String(p.data.ticketId)} />
        )}
        {!data.error && tab === 'orders' && (
          <AgGridReact<Order> key="o" {...common} rowData={orders} columnDefs={orderCols} getRowId={(p) => orderKey(p.data)} />
        )}
        {!data.error && tab === 'stops' && (
          <AgGridReact<StopOrder> key="s" {...common} rowData={stops} columnDefs={stopCols} getRowId={(p) => String(p.data.stopOrderId)} />
        )}
      </div>
      {edit?.kind === 'order' && accountId != null && (
        <ReplaceOrderDialog accountId={accountId} o={edit.o} onClose={() => setEdit(null)} />
      )}
    </div>
  )
}

/**
 * Tickets › Px: açık ticket'ta tıklayınca satır içinde düzenlenir. ▲/▼ butonları (basılı tutunca tekrarlar)
 * ve ok tuşları 1 adım (Shift ile 10) değiştirir. ✓ veya Enter gönderir, Esc veya odak kaybı vazgeçer.
 * Ticket bu arada biterse düzenleme kapanır.
 */
function PxCell({ accountId, t, text }: { accountId: number; t: Ticket; text: string }) {
  const editable = !DONE_TICKET.has(t.status) && t.leavesQty > 0
  const [value, setValue] = useState<string | null>(null)
  const [busy, setBusy] = useState(false)

  useEffect(() => {
    if (!editable) setValue(null)
  }, [editable])

  const bump = (v: string | null, dir: 1 | -1, big: boolean) => {
    const n = Number((v ?? '').trim().replace(',', '.'))
    const base = (v ?? '').trim() !== '' && Number.isFinite(n) ? n : t.spread
    return String(Math.round((base + dir * (big ? 10 : 1)) * 1e6) / 1e6)
  }

  // Butona basılı tutunca tekrar eder
  const hold = useRef<ReturnType<typeof setTimeout>>(undefined)
  const stopHold = () => clearTimeout(hold.current)
  const startHold = (dir: 1 | -1, big: boolean) => {
    setValue((v) => bump(v, dir, big))
    const again = (delay: number) => {
      hold.current = setTimeout(() => {
        setValue((v) => bump(v, dir, big))
        again(60)
      }, delay)
    }
    again(400)
  }
  useEffect(() => stopHold, [])

  if (value === null || !editable)
    return editable ? (
      <span className="px-edit-trigger" title="Düzeltmek için tıklayın" onClick={() => setValue(String(t.spread))}>
        {text}
      </span>
    ) : (
      <>{text}</>
    )

  const submit = async () => {
    const v = Number(value.trim().replace(',', '.'))
    if (value.trim() === '' || !Number.isFinite(v)) return
    if (v === t.spread) return setValue(null)
    setBusy(true)
    try {
      const r = await commands.replaceTicket(accountId, t.ticketId, v)
      if (r.ok) setValue(null)
    } finally {
      setBusy(false)
    }
  }

  const valid = value.trim() !== '' && Number.isFinite(Number(value.trim().replace(',', '.')))
  const step = (dir: 1 | -1, big: boolean) => setValue((v) => bump(v, dir, big))

  return (
    <span className="px-edit">
      <input
        className="sp-input num"
        autoFocus
        onFocus={(e) => e.target.select()}
        value={value}
        disabled={busy}
        onChange={(e) => setValue(e.target.value)}
        onKeyDown={(e) => {
          if (e.key === 'Enter') void submit()
          else if (e.key === 'Escape') setValue(null)
          else if (e.key === 'ArrowUp' || e.key === 'ArrowDown') {
            e.preventDefault()
            step(e.key === 'ArrowUp' ? 1 : -1, e.shiftKey)
          }
        }}
        onBlur={() => {
          stopHold()
          if (!busy) setValue(null)
        }}
      />
      <span className="px-spin">
        {([1, -1] as const).map((dir) => (
          <button
            key={dir}
            tabIndex={-1}
            disabled={busy}
            title={dir === 1 ? 'Artır (↑, Shift: 10)' : 'Azalt (↓, Shift: 10)'}
            onMouseDown={(e) => {
              e.preventDefault() // odak input'ta kalsın
              if (e.button === 0) startHold(dir, e.shiftKey)
            }}
            onMouseUp={stopHold}
            onMouseLeave={stopHold}
          >
            {dir === 1 ? '▲' : '▼'}
          </button>
        ))}
      </span>
      <button
        className="mini ok"
        title="Onayla (Enter)"
        disabled={busy || !valid}
        // Tıklama input'un blur'u ile düzenlemeyi kapatmasın
        onMouseDown={(e) => e.preventDefault()}
        onClick={() => void submit()}
      >
        ✓
      </button>
    </span>
  )
}

function ReplaceOrderDialog({ accountId, o, onClose }: { accountId: number; o: Order; onClose: () => void }) {
  const [price, setPrice] = useState(String(o.price))
  const [qty, setQty] = useState(String(o.quantity))
  return (
    <FormDialog
      title={`Emir düzelt — ${o.symbol} ${o.side}`}
      okText="Gönder"
      onCancel={onClose}
      onOk={async () => {
        const p = Number(price.replace(',', '.'))
        const q = Number(qty)
        if (!(p > 0)) throw new Error('Geçerli bir fiyat girin')
        if (!Number.isInteger(q) || q <= 0) throw new Error('Geçerli bir miktar girin')
        const r = await commands.replaceOrder({
          accountId, orderToken: o.orderToken, orderbookId: o.orderBookId, channel: o.channel, side: o.side, price: p, qty: q,
        })
        if (r.ok) onClose()
      }}
    >
      <label>
        Fiyat
        <input className="sp-input num" autoFocus value={price} onChange={(e) => setPrice(e.target.value)} />
      </label>
      <label>
        Miktar
        <input className="sp-input num" value={qty} onChange={(e) => setQty(e.target.value)} />
      </label>
    </FormDialog>
  )
}
