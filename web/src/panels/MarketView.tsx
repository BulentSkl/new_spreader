import { fmtNumber } from '../utils/format'
import { useCallback, useEffect, useMemo, useRef, useState } from 'react'
import type { IDockviewPanelProps } from 'dockview-react'
import { AgGridReact } from 'ag-grid-react'
import type {
  CellClassParams,
  ColDef,
  ColumnState,
  GetRowIdParams,
  GridApi,
  GridReadyEvent,
  ValueFormatterParams,
} from 'ag-grid-community'
import { gridTheme } from './agTheme'
import { ColumnsMenu } from '../components/ColumnsMenu'
import { pairDisplayName, useMarket } from '../stores/market'
import type { PairRow, PairTick } from '../api/types'
import { pairDragStart } from '../utils/pairDrag'
import { CAL, ExpiryFilter, matchesExpiry, toggleExpiry, useExpiryOptions } from '../components/ExpiryFilter'

/** Panel parametreleri — layout ile birlikte sunucuya kaydedilir. */
interface MarketViewParams {
  mode?: 'LM' | 'MM'
  /** Eski düzenlerden: pair tipi seçimi. Yalnızca expiries kayıtlı değilse varsayılanı belirler. */
  pairType?: number | 'all'
  /** Seçili vade filtreleri (ISO tarih) + 'CAL' — Trader ile aynı */
  expiries?: string[]
  filter?: string
  columnState?: ColumnState[]
}

interface Row extends PairTick {
  pairType: number
  spotSymbol: string
  futureSymbol: string
  futureExpireDate: string | null
  daysToExpire: number
  /** Kontrat adı: "EREGL 12", takvim pair'i "AKSEN 12/02" */
  contract: string
}

const toRow = (r: PairRow): Row => ({
  ...r.last,
  pairId: r.pairId,
  pairType: r.pairType,
  spotSymbol: r.spotSymbol,
  futureSymbol: r.futureSymbol,
  futureExpireDate: r.futureExpireDate,
  daysToExpire: r.daysToExpire,
  contract: pairDisplayName(r),
})

/** Eski düzenlerde kalan, artık olmayan kolonlar (B1: Ticker + Future → Kontrat) */
const REMOVED_COLS = new Set(['spotSymbol', 'futureSymbol'])

const fmt = (digits: number) => (p: ValueFormatterParams) =>
  fmtNumber(p.value, digits)

/**
 * Getiri renklendirmesi (TT görünümü): getiriler --inf, negatif kırmızı;
 * A.Yld ≥ 40 yeşil (WinForms'taki eşik). 0 değer agTheme'deki 'cell-zero' ile soluk.
 */
function yieldClass(p: CellClassParams) {
  const v = p.value as number
  if (v < 0) return 'num cell-down'
  if (p.colDef.colId === 'askYield' && v >= 40) return 'num yld-hi'
  return 'num yld'
}

/** Bid / Ask: değer varsa dolu mavi / kırmızı hücre (cellClassRules kullanılmaz: 'numeric' tipinin kurallarını ezer) */
const fillClass = (cls: string) => (p: CellClassParams) => (typeof p.value === 'number' && p.value !== 0 ? `num ${cls}` : 'num')

const numCol = (field: keyof Row, headerName: string, digits: number, extra?: Partial<ColDef<Row>>): ColDef<Row> => ({
  field,
  headerName,
  type: 'numeric',
  valueFormatter: fmt(digits),
  cellClass: 'num',
  initialWidth: 84,
  enableCellChangeFlash: true,
  ...extra,
})

function columnsFor(mode: 'LM' | 'MM'): ColDef<Row>[] {
  const s = mode
  return [
    {
      field: 'contract',
      headerName: 'Kontrat',
      initialPinned: 'left',
      initialWidth: 110,
      cellClass: 'num',
      initialSort: 'asc',
      // Aynı hisse: önce yakın vade (ay kodu yılı taşımadığı için tarihle)
      comparator: (a: string, b: string, na, nb) =>
        a.split(' ')[0].localeCompare(b.split(' ')[0]) ||
        (na.data?.futureExpireDate ?? '').localeCompare(nb.data?.futureExpireDate ?? '') ||
        a.localeCompare(b),
      tooltipValueGetter: (p) => (p.data ? `${p.data.spotSymbol} / ${p.data.futureSymbol}` : ''),
      // Spread Chart'a sürükle-bırak
      cellRenderer: (p: { value: string; data?: Row }) =>
        p.data ? (
          <span className="pair-drag" draggable onDragStart={(e) => pairDragStart(e, p.data!.pairId, p.value)}>
            {p.value}
          </span>
        ) : (
          p.value
        ),
    },
    numCol(`bidYield${s}`, 'B.Yld', 2, { colId: 'bidYield', cellClass: yieldClass }),
    numCol(`bidSpread${s}`, 'Bid', 0, { colId: 'bidSpread', cellClass: fillClass('cell-bid-fill') }),
    numCol(`askSpread${s}`, 'Ask', 0, { colId: 'askSpread', cellClass: fillClass('cell-ask-fill') }),
    numCol(`askYield${s}`, 'A.Yld', 2, { colId: 'askYield', cellClass: yieldClass }),
    numCol('spotBid', 'Sp Bid', 2),
    numCol('spotAsk', 'Sp Ask', 2),
    numCol('futureBid', 'Ft Bid', 2),
    numCol('futureAsk', 'Ft Ask', 2),
    {
      field: 'futureExpireDate',
      headerName: 'Exp.Date',
      initialWidth: 100,
      type: 'numeric',
      cellClass: 'num muted',
      valueFormatter: (p) => (p.value ? new Date(p.value).toLocaleDateString('tr-TR') : ''),
    },
    { field: 'daysToExpire', headerName: 'Gün', initialWidth: 64, type: 'numeric', cellClass: 'num muted' },
  ]
}

export function MarketView({ api, params }: IDockviewPanelProps<MarketViewParams>) {
  const rows = useMarket((s) => s.rows)
  const loaded = useMarket((s) => s.loaded)
  const error = useMarket((s) => s.error)
  const loadPairs = useMarket((s) => s.loadPairs)
  const subscribeTicks = useMarket((s) => s.subscribeTicks)

  const [mode, setMode] = useState<'LM' | 'MM'>(params.mode ?? 'LM')
  const [expiries, setExpiries] = useState<string[] | undefined>(params.expiries)
  const [filter, setFilter] = useState(params.filter ?? '')
  const gridApi = useRef<GridApi<Row> | null>(null)

  useEffect(() => {
    if (!loaded) void loadPairs()
  }, [loaded, loadPairs])

  // Panel ayarlarını layout'a yaz (profil kaydedilince sunucuya gider)
  const persist = useCallback(
    (patch: Partial<MarketViewParams>) => api.updateParameters({ ...api.getParameters(), ...patch }),
    [api],
  )

  // Vade filtreleri: en yakın 3 vade + CAL. Kayıt yoksa hepsi açık (eski pair tipi seçimine göre).
  const { options: expiryOptions, hasCal } = useExpiryOptions(rows)
  const active = useMemo(() => {
    if (expiries) return expiries
    const legacy = params.pairType ?? 'all'
    return [...(legacy === 1 ? [] : expiryOptions), ...(hasCal && legacy !== 0 ? [CAL] : [])]
  }, [expiries, expiryOptions, hasCal, params.pairType])
  const toggleExp = (e: string) => {
    const next = toggleExpiry(active, e)
    setExpiries(next)
    persist({ expiries: next })
  }
  const rowData = useMemo(() => rows.filter((r) => matchesExpiry(r, active)).map(toRow), [rows, active])
  const columnDefs = useMemo(() => columnsFor(mode), [mode])

  // Canlı tick'ler: React render'ı olmadan doğrudan grid'e transaction
  useEffect(
    () =>
      subscribeTicks((ticks) => {
        const g = gridApi.current
        if (!g) return
        const update: Row[] = []
        for (const t of ticks) {
          const node = g.getRowNode(String(t.pairId))
          if (node?.data) update.push({ ...node.data, ...t })
        }
        if (update.length) g.applyTransactionAsync({ update })
      }),
    [subscribeTicks],
  )

  const onGridReady = useCallback(
    (e: GridReadyEvent<Row>) => {
      gridApi.current = e.api
      if (params.columnState) {
        const state = params.columnState.filter((c) => !REMOVED_COLS.has(c.colId))
        // Eski düzende Kontrat kolonu yoksa sırayı uygulama: yeni kolon başta kalsın
        const hasContract = state.some((c) => c.colId === 'contract')
        e.api.applyColumnState({ state, applyOrder: hasContract })
      }
    },
    [params.columnState],
  )

  // Kolon genişliği/sırası/sıralama değişince kaydet (seyreltilmiş)
  const saveTimer = useRef<ReturnType<typeof setTimeout>>(undefined)
  const onColumnChanged = useCallback(() => {
    clearTimeout(saveTimer.current)
    saveTimer.current = setTimeout(() => {
      if (gridApi.current) persist({ columnState: gridApi.current.getColumnState() })
    }, 500)
  }, [persist])

  return (
    <div className="panel">
      <div className="panel-toolbar">
        <span className="panel-title">Market View</span>
        <span className="panel-sub hide-narrow">{rowData.length} pair</span>
        <div style={{ flex: 1 }} />
        <input
          className="sp-input"
          placeholder="Ara…"
          value={filter}
          onChange={(e) => {
            setFilter(e.target.value)
            persist({ filter: e.target.value })
          }}
        />
        <ExpiryFilter options={expiryOptions} hasCal={hasCal} active={active} onToggle={toggleExp} />
        <ColumnsMenu grid={() => gridApi.current} onChange={onColumnChanged} />
        <div className="seg" role="group" title="Spread hesaplama modu">
          {(['LM', 'MM'] as const).map((m) => (
            <button
              key={m}
              className={`sp-btn ${mode === m ? 'primary' : ''}`}
              style={{ height: 24, padding: '0 8px' }}
              onClick={() => {
                setMode(m)
                persist({ mode: m })
              }}
            >
              {m}
            </button>
          ))}
        </div>
      </div>
      <div className="panel-body">
        {error && <div className="placeholder down">Veri alınamadı: {error}</div>}
        {!error && (
          <AgGridReact<Row>
            theme={gridTheme}
            rowData={rowData}
            columnDefs={columnDefs}
            defaultColDef={{ resizable: true, sortable: true, suppressMovable: false }}
            getRowId={(p: GetRowIdParams<Row>) => String(p.data.pairId)}
            quickFilterText={filter}
            animateRows={false}
            asyncTransactionWaitMillis={100}
            onGridReady={onGridReady}
            onColumnResized={(e) => e.finished && e.source.startsWith('ui') && onColumnChanged()}
            onColumnMoved={(e) => e.finished && e.source.startsWith('ui') && onColumnChanged()}
            onSortChanged={(e) => e.source.startsWith('ui') && onColumnChanged()}
            onColumnPinned={(e) => e.source.startsWith('ui') && onColumnChanged()}
            overlayNoRowsTemplate={loaded ? '<span class="muted">Gösterilecek pair yok</span>' : 'Yükleniyor…'}
          />
        )}
      </div>
    </div>
  )
}
