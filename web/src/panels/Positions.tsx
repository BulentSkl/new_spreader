import { fmtNumber } from '../utils/format'
import { useCallback, useEffect, useMemo, useRef, useState } from 'react'
import type { IDockviewPanelProps } from 'dockview-react'
import { AgGridReact } from 'ag-grid-react'
import type { CellContextMenuEvent, ColDef, ColumnState, GridApi, ValueFormatterParams } from 'ag-grid-community'
import { gridTheme } from './agTheme'
import { ColumnsMenu } from '../components/ColumnsMenu'
import { http } from '../api/http'
import { onServerEvent } from '../api/hub'
import { useAccounts, useSelectedAccountData } from '../stores/account'
import { normSymbol, pairDisplayName, useMarket } from '../stores/market'
import { commands } from '../api/commands'
import { confirmDialog } from '../components/Dialogs'
import { notify } from '../stores/notify'
import type { PairPosition, SymbolPosition, SymbolPrice } from '../api/types'
import { AssignLegDialog } from './AssignLegDialog'

/** Pozisyonlar (eski ucPositions): spread (pair) pozisyonları + sembol açık pozisyonları (canlı K/Z). */

type Tab = 'pairs' | 'symbols'
/** Sembol pozisyonları görünümü (C6): vadeli + spot / sadece spot / sadece vadeli */
type SymView = 'all' | 'S' | 'V'
interface PositionsParams {
  tab?: Tab
  columns?: Partial<Record<Tab, ColumnState[]>>
  symView?: SymView
}

/** Aktif listede olmayan (silinmiş / vadesi geçmiş) pair'lerin tanımı: /api/market/pairs/lookup */
interface PairName {
  pairId: number
  pairType: number
  spotSymbol: string
  futureSymbol: string
  futureExpireDate: string | null
}
const pairNameCache = new Map<number, PairName | null>()

interface SymRow extends SymbolPosition {
  last: number | null
  pl: number | null
  posSize: number | null
}

const fmtNum = (digits: number) => (p: ValueFormatterParams) => fmtNumber(p.value, digits)
const plClass = (p: { value: number | null }) => (p.value == null ? 'num' : p.value >= 0 ? 'num cell-up' : 'num cell-down')
/** K/Z hücresi: kâr yeşil, zarar kırmızı dolgu (TT görünümü) */
const plFillClass = (p: { value: number | null }) => (!p.value ? 'num' : p.value > 0 ? 'num cell-pl-pos' : 'num cell-pl-neg')

export function Positions({ api, params }: IDockviewPanelProps<PositionsParams>) {
  const [accountId, data] = useSelectedAccountData()
  const load = useAccounts((s) => s.load)
  const rows = useMarket((s) => s.rows)
  const symbols = useMarket((s) => s.symbols)
  const [tab, setTab] = useState<Tab>(params.tab ?? 'pairs')
  const [tick, setTick] = useState(0)
  const [symView, setSymView] = useState<SymView>(params.symView ?? 'all')
  const [, setNamesVer] = useState(0)
  const gridRef = useRef<GridApi | null>(null)
  const bodyRef = useRef<HTMLDivElement>(null)
  const [ctxMenu, setCtxMenu] = useState<{ x: number; y: number; pos: PairPosition } | null>(null)
  const [assignFor, setAssignFor] = useState<PairPosition | null>(null)

  const persist = useCallback((p: Partial<PositionsParams>) => api.updateParameters({ ...api.getParameters(), ...p }), [api])

  // Canlı fiyatlarla K/Z: tick'lerde en fazla saniyede bir yeniden hesapla
  useEffect(() => {
    let pending = false
    return useMarket.getState().subscribeTicks(() => {
      if (pending) return
      pending = true
      setTimeout(() => {
        pending = false
        setTick((x) => x + 1)
      }, 1000)
    })
  }, [])

  // Sembol fiyatları doğrudan gateway'den (pair'i olmayan semboller dahil)
  const [symPrices, setSymPrices] = useState<ReadonlyMap<string, SymbolPrice>>(new Map())
  useEffect(
    () =>
      onServerEvent('symbolPrices', (list) =>
        setSymPrices((prev) => {
          const m = new Map(prev)
          for (const p of list) m.set(normSymbol(p.symbol), p)
          return m
        }),
      ),
    [],
  )

  const pairById = useMemo(() => new Map(rows.map((r) => [r.pairId, r])), [rows])
  const codeToSymbol = useMemo(() => new Map([...symbols.values()].map((s) => [normSymbol(s.code), s])), [symbols])

  // Sembol → (bid, ask): önce sembolün kendi fiyatı, henüz gelmediyse pair tick'leri
  const priceOf = useCallback(
    (symbol: string, market: string): { bid: number; ask: number } | null => {
      const sym = normSymbol(symbol)
      const own = symPrices.get(sym)
      if (own) return own
      const getLast = useMarket.getState().getLast
      for (const r of rows) {
        const t = getLast(r.pairId)
        if (!t) continue
        if (market === 'V' && normSymbol(r.futureSymbol) === sym) return { bid: t.futureBid, ask: t.futureAsk }
        if (market !== 'V' && normSymbol(r.spotSymbol) === sym) return { bid: t.spotBid, ask: t.spotAsk }
      }
      return null
    },
    [rows, symPrices],
  )

  const pairRows = useMemo(() => [...data.pairPositions.values()].filter((p) => p.futureQty !== 0 || p.spotQty !== 0), [data.pairPositions])

  // C8: aktif listede olmayan pair'lerin sembolünü sunucudan sor (bir kez, önbellekli)
  useEffect(() => {
    const missing = pairRows.map((p) => p.pairId).filter((id) => !pairById.has(id) && !pairNameCache.has(id))
    if (!missing.length) return
    for (const id of missing) pairNameCache.set(id, null)
    http
      .get<PairName[]>(`/api/market/pairs/lookup?ids=${missing.join(',')}`)
      .then((list) => {
        for (const n of list ?? []) pairNameCache.set(n.pairId, n)
        setNamesVer((v) => v + 1)
        gridRef.current?.refreshCells({ columns: ['pair'], force: true })
      })
      .catch(() => missing.forEach((id) => pairNameCache.delete(id)))
  }, [pairRows, pairById])

  const symRows = useMemo<SymRow[]>(() => {
    void tick
    return [...data.symbolPositions.values()].map((s) => {
      const px = priceOf(s.symbol, s.market)
      const sym = normSymbol(s.symbol)
      const cs = symPrices.get(sym)?.contractSize || codeToSymbol.get(sym)?.contractSize || 1
      const long = s.side === 'B'
      const last = px ? (long ? px.bid || px.ask : px.ask || px.bid) : null
      const pl = last ? (long ? last - s.avgPrice : s.avgPrice - last) * s.openQty * cs : null
      const posSize = last ? last * s.openQty * cs : null
      return { ...s, last, pl, posSize }
    })
  }, [data.symbolPositions, priceOf, symPrices, codeToSymbol, tick])

  const symShown = useMemo(
    () => (symView === 'all' ? symRows : symRows.filter((r) => (r.market === 'V') === (symView === 'V'))),
    [symRows, symView],
  )
  const totalPL = symShown.reduce((a, r) => a + (r.pl ?? 0), 0)

  useEffect(() => {
    gridRef.current?.refreshCells({ columns: ['curSpread'] })
  }, [tick])

  const pairLabel = useCallback(
    (pairId: number) => {
      const r = pairById.get(pairId)
      if (r) return pairDisplayName(r)
      const n = pairNameCache.get(pairId)
      return n ? `#${pairId} ${pairDisplayName(n)}` : `#${pairId}`
    },
    [pairById],
  )

  // Sağ tık menüsü: dışarı tıklayınca / Esc ile kapanır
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

  const onPairContextMenu = (e: CellContextMenuEvent<PairPosition>) => {
    const ev = e.event as MouseEvent | null
    const box = bodyRef.current?.getBoundingClientRect()
    if (!e.data || !ev || !box) return
    setCtxMenu({ x: ev.clientX - box.left, y: ev.clientY - box.top, pos: e.data })
  }

  const pairCols = useMemo<ColDef<PairPosition>[]>(
    () => [
      {
        colId: 'pair',
        headerName: 'Pozisyon',
        initialWidth: 120,
        cellClass: 'num',
        valueGetter: (p) => {
          if (!p.data) return ''
          const r = pairById.get(p.data.pairId)
          if (r) return pairDisplayName(r)
          // Aktif listede yok: numaranın yanında ticker (C8)
          const n = pairNameCache.get(p.data.pairId)
          return n ? `#${p.data.pairId} ${pairDisplayName(n)}` : `#${p.data.pairId}`
        },
        initialSort: 'asc',
      },
      { field: 'futureQty', headerName: 'Vadeli', initialWidth: 80, type: 'numeric', cellClass: plClass, valueFormatter: fmtNum(0) },
      { field: 'spotQty', headerName: 'Spot', initialWidth: 90, type: 'numeric', cellClass: plClass, valueFormatter: fmtNum(0) },
      { field: 'avgSpread', headerName: 'Ort.Spd', initialWidth: 84, type: 'numeric', cellClass: 'num', valueFormatter: fmtNum(1) },
      { field: 'adjAvgSpread', headerName: 'Düz.Ort.', initialWidth: 84, type: 'numeric', cellClass: 'num', valueFormatter: fmtNum(1) },
      {
        colId: 'curSpread',
        headerName: 'Cur.Spd',
        initialWidth: 80,
        type: 'numeric',
        cellClass: 'num muted',
        valueGetter: (p) => {
          if (!p.data || p.data.futureQty === 0) return null
          return useMarket.getState().getLast(p.data.pairId)?.bidSpreadLM ?? null
        },
        valueFormatter: fmtNum(0),
      },
      {
        field: 'lastUpdate',
        headerName: 'Güncelleme',
        initialWidth: 130,
        type: 'numeric',
        cellClass: 'num muted',
        valueFormatter: (p) => (p.value ? new Date(p.value).toLocaleString('tr-TR') : ''),
      },
      { field: 'errorMessage', headerName: 'Hata', initialFlex: 1, minWidth: 100, cellClass: 'cell-down' },
    ],
    [pairById],
  )

  const symCols = useMemo<ColDef<SymRow>[]>(
    () => [
      { field: 'symbol', headerName: 'Sembol', initialWidth: 120, cellClass: 'num', initialSort: 'asc' },
      { field: 'market', headerName: 'Piyasa', initialWidth: 70, valueFormatter: (p) => (p.value === 'V' ? 'VİOP' : 'Spot') },
      { field: 'side', headerName: 'Yön', initialWidth: 60, cellClass: (p) => (p.value === 'B' ? 'cell-up' : 'cell-down'), valueFormatter: (p) => (p.value === 'B' ? 'Long' : 'Short') },
      { field: 'openQty', headerName: 'Miktar', initialWidth: 90, type: 'numeric', cellClass: 'num', valueFormatter: fmtNum(0) },
      { field: 'avgPrice', headerName: 'Ort.Fiyat', initialWidth: 90, type: 'numeric', cellClass: 'num', valueFormatter: fmtNum(3) },
      { field: 'last', headerName: 'Son', initialWidth: 84, type: 'numeric', cellClass: 'num muted', valueFormatter: fmtNum(2) },
      { field: 'pl', headerName: 'K/Z', initialWidth: 110, type: 'numeric', cellClass: plFillClass, valueFormatter: fmtNum(0) },
      { field: 'posSize', headerName: 'Poz.Büyüklüğü', initialFlex: 1, minWidth: 110, type: 'numeric', cellClass: 'num muted', valueFormatter: fmtNum(0) },
    ],
    [],
  )

  const saveTimer = useRef<ReturnType<typeof setTimeout>>(undefined)
  const saveCols = () => {
    clearTimeout(saveTimer.current)
    saveTimer.current = setTimeout(() => {
      const st = gridRef.current?.getColumnState()
      if (st) persist({ columns: { ...(api.getParameters<PositionsParams>().columns ?? {}), [tab]: st } })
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
    overlayNoRowsTemplate: accountId == null ? 'Hesap seçilmedi' : data.loading ? 'Yükleniyor…' : '<span class="muted">Açık pozisyon yok</span>',
  }

  const runAccountCmd = async (title: string, body: string, fn: (id: number) => Promise<{ ok: boolean; error: string | null }>) => {
    if (accountId == null) return
    if (!(await confirmDialog({ title, body, okText: 'Çalıştır' }))) return
    const r = await fn(accountId)
    if (r.ok) notify('success', `${title}: tamamlandı`)
    else notify('error', title, r.error ?? '')
  }

  return (
    <div className="panel">
      <div className="panel-toolbar">
        <div className="tabs">
          <button className={`tab ${tab === 'pairs' ? 'on' : ''}`} onClick={() => (setTab('pairs'), persist({ tab: 'pairs' }))}>
            Spread Pozisyonları
          </button>
          <button className={`tab ${tab === 'symbols' ? 'on' : ''}`} onClick={() => (setTab('symbols'), persist({ tab: 'symbols' }))}>
            Sembol Pozisyonları
          </button>
        </div>
        {tab === 'symbols' && (
          <span className={`num ${totalPL >= 0 ? 'up' : 'down'}`} title="Toplam K/Z">
            Σ {fmtNumber(totalPL, 0)} ₺
          </span>
        )}
        {tab === 'symbols' && (
          <div className="seg" role="group" title="Gösterilecek piyasa">
            {(
              [
                ['all', 'Vadeli + Spot'],
                ['S', 'Spot'],
                ['V', 'Vadeli'],
              ] as const
            ).map(([k, label]) => (
              <button
                key={k}
                className={`sp-btn ${symView === k ? 'primary' : ''}`}
                onClick={() => {
                  setSymView(k)
                  persist({ symView: k })
                }}
              >
                {label}
              </button>
            ))}
          </div>
        )}
        <div style={{ flex: 1 }} />
        <ColumnsMenu key={tab} grid={() => gridRef.current} onChange={saveCols} />
        <button className="sp-btn ghost" title="Sunucudan yeniden yükle" disabled={accountId == null} onClick={() => accountId != null && void load(accountId)}>
          Yenile
        </button>
        <div className="hide-narrow" style={{ display: 'flex', gap: 6 }}>
          <button
            className="sp-btn"
            disabled={accountId == null}
            onClick={() => void runAccountCmd('Pozisyonları yeniden kur', 'Pozisyonlar veritabanından yeniden hesaplanacak.', commands.reloadPositions)}
          >
            Yeniden kur
          </button>
          <button
            className="sp-btn"
            disabled={accountId == null}
            onClick={() =>
              void runAccountCmd('Aracı kurumdan güncelle', 'Sembol açık pozisyonları aracı kurum raporundan yeniden oluşturulacak.', commands.rebuildSymbolPositions)
            }
          >
            Kurumdan güncelle
          </button>
        </div>
      </div>
      <div className="panel-body" ref={bodyRef}>
        {data.error && <div className="placeholder down">Veri alınamadı: {data.error}</div>}
        {!data.error && tab === 'pairs' && (
          <AgGridReact<PairPosition>
            key="p"
            {...common}
            rowData={pairRows}
            columnDefs={pairCols}
            getRowId={(p) => String(p.data.pairId)}
            preventDefaultOnContextMenu
            onCellContextMenu={onPairContextMenu}
          />
        )}
        {ctxMenu && (
          <div className="sp-menu" style={{ left: ctxMenu.x, top: ctxMenu.y }} onMouseDown={(e) => e.stopPropagation()}>
            <div className="sp-menu-label">{pairLabel(ctxMenu.pos.pairId)}</div>
            <button
              className="sp-menu-item"
              onClick={() => {
                setAssignFor(ctxMenu.pos)
                setCtxMenu(null)
              }}
            >
              Eksik bacağı tamamla…
            </button>
          </div>
        )}
        {!data.error && tab === 'symbols' && (
          <AgGridReact<SymRow> key="s" {...common} rowData={symShown} columnDefs={symCols} getRowId={(p) => `${p.data.market}|${p.data.symbol}`} />
        )}
      </div>
      {assignFor && accountId != null && (
        <AssignLegDialog
          accountId={accountId}
          pos={data.pairPositions.get(assignFor.pairId) ?? assignFor}
          label={pairLabel(assignFor.pairId)}
          onClose={() => setAssignFor(null)}
        />
      )}
    </div>
  )
}
