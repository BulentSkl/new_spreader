import { useCallback, useEffect, useMemo, useRef, useState } from 'react'
import type { IDockviewPanelProps } from 'dockview-react'
import { AgGridReact } from 'ag-grid-react'
import type { ColDef, GridApi, RowSelectionOptions, SelectionChangedEvent } from 'ag-grid-community'
import { gridTheme } from './agTheme'
import { http } from '../api/http'
import { confirmDialog } from '../components/Dialogs'
import { notify } from '../stores/notify'
import { onServerEvent } from '../api/hub'
import type { PairCandidate, PairChangeResult, PairDefRow } from '../api/types'
import { pairDragStart } from '../utils/pairDrag'

/**
 * Pair tanımları (admin; eski ucPairList). Sol: tanımlı pair'ler, sağ: orderbook'lardan
 * üretilebilen adaylar. Adaylar sunucuda orderbooks tablosundan her istekte yeniden hesaplanır.
 */

type Kind = 0 | 1
interface PairListParams {
  kind?: Kind
  showExpired?: boolean
}

const fmtDate = (v: string | null | undefined) => (v ? new Date(v).toLocaleDateString('tr-TR') : '')
const daysTo = (v: string | null | undefined) => {
  if (!v) return null
  const d = new Date(v)
  const t = new Date()
  t.setHours(0, 0, 0, 0)
  return Math.round((d.getTime() - t.getTime()) / 86_400_000)
}
const expKey = (v: string) => v.slice(0, 10)

const selection: RowSelectionOptions = {
  mode: 'multiRow',
  checkboxes: true,
  headerCheckbox: true,
  selectAll: 'filtered',
  enableClickSelection: true,
}

export function PairList({ api, params }: IDockviewPanelProps<PairListParams>) {
  const [kind, setKind] = useState<Kind>(params.kind ?? 0)
  const [showExpired, setShowExpired] = useState(params.showExpired ?? true)
  const [defined, setDefined] = useState<PairDefRow[]>([])
  const [candidates, setCandidates] = useState<PairCandidate[]>([])
  const [loading, setLoading] = useState(true)
  const [busy, setBusy] = useState(false)
  const [error, setError] = useState<string | null>(null)
  const [search, setSearch] = useState('')
  const [expiry, setExpiry] = useState<string>('all')
  const [selDef, setSelDef] = useState<PairDefRow[]>([])
  const [selCand, setSelCand] = useState<PairCandidate[]>([])
  const defApi = useRef<GridApi | null>(null)
  const candApi = useRef<GridApi | null>(null)

  const persist = useCallback((p: Partial<PairListParams>) => api.updateParameters({ ...api.getParameters(), ...p }), [api])

  // İlk yükleme ve olay kaynaklı tazeleme sessizdir; Yenile butonu yükleme göstergesi açar
  const load = useCallback(async () => {
    try {
      const r = await http.get<{ defined: PairDefRow[]; candidates: PairCandidate[] }>('/api/admin/pairs')
      setDefined(r.defined)
      setCandidates(r.candidates)
      setError(null)
    } catch (e) {
      setError((e as Error).message)
    } finally {
      setLoading(false)
    }
  }, [])

  useEffect(() => {
    void load()
  }, [load])

  // Başka bir admin (veya başka sekme) değiştirirse listeyi tazele
  useEffect(() => {
    let t: ReturnType<typeof setTimeout> | undefined
    const off = onServerEvent('pairsChanged', () => {
      clearTimeout(t)
      t = setTimeout(() => void load(), 300)
    })
    return () => (clearTimeout(t), off())
  }, [load])

  const defRows = useMemo(() => defined.filter((d) => d.pairType === kind && (showExpired || !d.expired)), [defined, kind, showExpired])
  const kindCands = useMemo(() => candidates.filter((c) => c.pairType === kind), [candidates, kind])
  const expiries = useMemo(() => [...new Set(kindCands.map((c) => expKey(kind === 1 ? c.spotExpireDate! : c.futureExpireDate)))].sort(), [kindCands, kind])
  const candRows = useMemo(
    () => (expiry === 'all' ? kindCands : kindCands.filter((c) => expKey(kind === 1 ? c.spotExpireDate! : c.futureExpireDate) === expiry)),
    [kindCands, expiry, kind],
  )

  // Seçenek listede artık yoksa (tab/veri değişti) "tümü"ne dön
  const expiryValue = expiry === 'all' || expiries.includes(expiry) ? expiry : 'all'

  const expiredCount = useMemo(() => defined.filter((d) => d.pairType === kind && d.expired).length, [defined, kind])

  const add = async (items: PairCandidate[]) => {
    if (items.length === 0 || busy) return
    setBusy(true)
    try {
      const r = await http.post<PairChangeResult>('/api/admin/pairs', {
        items: items.map((c) => ({ pairType: c.pairType, spotOrderbookId: c.spotOrderbookId, futureOrderbookId: c.futureOrderbookId })),
      })
      reportResult('eklendi', r)
      candApi.current?.deselectAll()
      await load()
    } catch (e) {
      notify('error', 'Pair eklenemedi', (e as Error).message)
    } finally {
      setBusy(false)
    }
  }

  const remove = async (items: PairDefRow[]) => {
    if (items.length === 0 || busy) return
    const names = items.slice(0, 8).map((d) => `${d.spotSymbol} / ${d.futureSymbol}`).join(', ')
    const ok = await confirmDialog({
      title: `${items.length} pair silinsin mi?`,
      body: (
        <>
          <div>{names}{items.length > 8 ? ` … (+${items.length - 8})` : ''}</div>
          <div className="muted" style={{ marginTop: 8 }}>
            Pair'ler market listelerinden kalkar; geçmiş ticket ve pozisyon kayıtları korunur. Açık pozisyonu olan pair'leri silmeyin.
          </div>
        </>
      ),
      okText: 'Sil',
      danger: true,
    })
    if (!ok) return
    setBusy(true)
    try {
      const r = await http.post<PairChangeResult>('/api/admin/pairs/delete', { ids: items.map((d) => d.pairId) })
      reportResult('silindi', r)
      defApi.current?.deselectAll()
      await load()
    } catch (e) {
      notify('error', 'Pair silinemedi', (e as Error).message)
    } finally {
      setBusy(false)
    }
  }

  const defCols = useMemo<ColDef<PairDefRow>[]>(
    () => [
      { field: 'pairId', headerName: 'ID', initialWidth: 70, type: 'numeric', cellClass: 'num muted' },
      {
        field: 'spotSymbol',
        headerName: kind === 1 ? 'Yakın' : 'Spot',
        initialWidth: kind === 1 ? 120 : 90,
        cellClass: 'num',
        initialSort: 'asc',
        // Spread Chart'a sürükle-bırak
        cellRenderer: (p: { value: string; data?: PairDefRow }) =>
          p.data ? (
            <span className="pair-drag" draggable onDragStart={(e) => pairDragStart(e, p.data!.pairId, `${p.data!.spotSymbol}/${p.data!.futureSymbol}`)}>
              {p.value}
            </span>
          ) : (
            p.value
          ),
      },
      { field: 'futureSymbol', headerName: kind === 1 ? 'Uzak' : 'Vadeli', initialWidth: 120, cellClass: 'num' },
      {
        field: 'futureExpireDate',
        headerName: 'Vade',
        initialWidth: 92,
        type: 'numeric',
        cellClass: 'num',
        valueFormatter: (p) => fmtDate(p.value),
        comparator: (a, b) => String(a ?? '').localeCompare(String(b ?? '')),
      },
      {
        colId: 'days',
        headerName: 'Gün',
        initialWidth: 56,
        type: 'numeric',
        cellClass: 'num muted',
        valueGetter: (p) => daysTo(p.data?.futureExpireDate),
      },
      {
        colId: 'state',
        headerName: 'Durum',
        initialFlex: 1,
        minWidth: 90,
        valueGetter: (p) => (p.data?.expired ? 'Vadesi geçti' : p.data?.bookMissing ? "Orderbook'ta yok" : 'Aktif'),
        cellClass: (p) => (p.value === 'Aktif' ? 'cell-up' : p.value === 'Vadesi geçti' ? 'muted' : 'cell-down'),
      },
    ],
    [kind],
  )

  const candCols = useMemo<ColDef<PairCandidate>[]>(
    () => [
      { field: 'spotSymbol', headerName: kind === 1 ? 'Yakın' : 'Spot', initialWidth: kind === 1 ? 120 : 90, cellClass: 'num', initialSort: 'asc' },
      ...(kind === 1
        ? [{ field: 'spotExpireDate', headerName: 'Yakın vade', initialWidth: 92, type: 'numeric', cellClass: 'num', valueFormatter: (p) => fmtDate(p.value) } as ColDef<PairCandidate>]
        : []),
      { field: 'futureSymbol', headerName: kind === 1 ? 'Uzak' : 'Vadeli', initialWidth: 120, cellClass: 'num' },
      {
        field: 'futureExpireDate',
        headerName: kind === 1 ? 'Uzak vade' : 'Vade',
        initialWidth: 92,
        type: 'numeric',
        cellClass: 'num',
        valueFormatter: (p) => fmtDate(p.value),
        comparator: (a, b) => String(a).localeCompare(String(b)),
      },
      {
        colId: 'days',
        headerName: 'Gün',
        initialFlex: 1,
        minWidth: 60,
        type: 'numeric',
        cellClass: 'num muted',
        valueGetter: (p) => daysTo(kind === 1 ? p.data?.spotExpireDate : p.data?.futureExpireDate),
      },
    ],
    [kind],
  )

  const onSel = <T,>(setter: (v: T[]) => void) => (e: SelectionChangedEvent<T>) => setter(e.api.getSelectedRows())

  const switchKind = (k: Kind) => {
    setKind(k)
    setExpiry('all')
    persist({ kind: k })
  }

  return (
    <div className="panel">
      <div className="panel-toolbar">
        <div className="tabs">
          <button className={`tab ${kind === 0 ? 'on' : ''}`} onClick={() => switchKind(0)}>
            Spot ↔ Vadeli
          </button>
          <button className={`tab ${kind === 1 ? 'on' : ''}`} onClick={() => switchKind(1)}>
            Vadeli ↔ Vadeli
          </button>
        </div>
        <div style={{ flex: 1 }} />
        <input className="sp-input" placeholder="Sembol ara…" value={search} onChange={(e) => setSearch(e.target.value)} />
        <button className="sp-btn ghost" onClick={() => (setLoading(true), void load())} disabled={loading || busy} title="Orderbook ve pair listesini yeniden oku">
          Yenile
        </button>
      </div>
      <div className="panel-body">
        {error ? (
          <div className="placeholder down">Veri alınamadı: {error}</div>
        ) : (
          <div className="pairlist-split">
            <section className="pairlist-col">
              <header className="pairlist-head">
                <span className="panel-title">Tanımlı</span>
                <span className="panel-sub">{defRows.length}</span>
                {expiredCount > 0 && (
                  <button
                    className={`chip ${showExpired ? 'on' : ''}`}
                    title="Vadesi geçmiş pair'leri göster/gizle"
                    onClick={() => (setShowExpired(!showExpired), persist({ showExpired: !showExpired }))}
                  >
                    Vadesi geçen ({expiredCount})
                  </button>
                )}
                <div style={{ flex: 1 }} />
                <button className="sp-btn danger" disabled={selDef.length === 0 || busy} onClick={() => void remove(selDef)}>
                  Sil{selDef.length ? ` (${selDef.length})` : ''}
                </button>
              </header>
              <div className="pairlist-grid">
                <AgGridReact<PairDefRow>
                  theme={gridTheme}
                  rowData={defRows}
                  columnDefs={defCols}
                  defaultColDef={{ resizable: true, sortable: true }}
                  getRowId={(p) => String(p.data.pairId)}
                  rowSelection={selection}
                  quickFilterText={search}
                  onGridReady={(e) => (defApi.current = e.api)}
                  onSelectionChanged={onSel(setSelDef)}
                  rowClassRules={{ 'row-dim': (p) => !!p.data?.expired }}
                  loading={loading}
                  overlayNoRowsTemplate='<span class="muted">Tanımlı pair yok</span>'
                />
              </div>
            </section>
            <section className="pairlist-col">
              <header className="pairlist-head">
                <span className="panel-title">Eklenebilir</span>
                <span className="panel-sub">{candRows.length}</span>
                <select
                  className="sp-input"
                  style={{ width: 120, height: 24 }}
                  value={expiryValue}
                  onChange={(e) => {
                    setExpiry(e.target.value)
                    candApi.current?.deselectAll()
                  }}
                  title={kind === 1 ? 'Yakın vadeye göre filtrele' : 'Vadeye göre filtrele'}
                >
                  <option value="all">Tüm vadeler</option>
                  {expiries.map((x) => (
                    <option key={x} value={x}>
                      {fmtDate(x)}
                    </option>
                  ))}
                </select>
                <div style={{ flex: 1 }} />
                <button className="sp-btn primary" disabled={selCand.length === 0 || busy} onClick={() => void add(selCand)}>
                  Ekle{selCand.length ? ` (${selCand.length})` : ''}
                </button>
              </header>
              <div className="pairlist-grid">
                <AgGridReact<PairCandidate>
                  theme={gridTheme}
                  rowData={candRows}
                  columnDefs={candCols}
                  defaultColDef={{ resizable: true, sortable: true }}
                  getRowId={(p) => `${p.data.pairType}|${p.data.spotOrderbookId}|${p.data.futureOrderbookId}`}
                  rowSelection={selection}
                  quickFilterText={search}
                  onGridReady={(e) => (candApi.current = e.api)}
                  onSelectionChanged={onSel(setSelCand)}
                  onRowDoubleClicked={(e) => e.data && void add([e.data])}
                  loading={loading}
                  overlayNoRowsTemplate={
                    candidates.length === 0
                      ? '<span class="muted">Orderbook tablosunda vadesi geçmemiş kontrat yok.<br/>Engine directory verisini yükledikten sonra Yenile\'ye basın.</span>'
                      : '<span class="muted">Eklenebilir pair yok</span>'
                  }
                />
              </div>
            </section>
          </div>
        )}
      </div>
    </div>
  )
}

function reportResult(verb: string, r: PairChangeResult) {
  if (r.count === 0) {
    notify('warning', `Hiçbir pair ${verb === 'eklendi' ? 'eklenmedi' : 'silinmedi'}`, r.warning ?? '')
    return
  }
  if (r.engineNotified) notify('success', `${r.count} pair ${verb}`, 'Engine pair listesini yeniden yükledi.')
  else notify('warning', `${r.count} pair ${verb}`, r.warning ?? "Engine'e bildirilemedi; engine açıldığında yeniden yükleyin.")
}
