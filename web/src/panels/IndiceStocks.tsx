import { useCallback, useEffect, useMemo, useRef, useState } from 'react'
import type { IDockviewPanelProps } from 'dockview-react'
import { AgGridReact } from 'ag-grid-react'
import type { CellValueChangedEvent, ColDef, GridApi, RowSelectionOptions, SelectionChangedEvent } from 'ag-grid-community'
import { gridTheme } from './agTheme'
import { http } from '../api/http'
import { confirmDialog, FormDialog } from '../components/Dialogs'
import { notify } from '../stores/notify'
import type { ImportIndiceStocksResult, IndexValue, IndiceChangeResult, IndiceRow, IndiceStockRow } from '../api/types'
import { onServerEvent } from '../api/hub'
import { fmtNumber } from '../utils/format'
import { normCode, parseIndiceCsv, parseShares, type IndiceCsvResult } from '../utils/indiceCsv'

/**
 * Endeks tanımları (admin; indices + indice_stocks). Endeks başına divisor, endeks + hisse başına pay adedi.
 * Endeks değeri engine'de Σ(fiyat × pay adedi) / divisor olarak hesaplanır; her değişiklik engine'e bildirilir.
 * Hücre düzenlemeleri anında kaydedilir; CSV ile toplu ekleme/güncelleme yapılabilir.
 */

interface IndiceStocksParams {
  indice?: string
}

const ALL = '*'
/** Divisor metni → sayı; binlik virgül kabul edilir, ondalık ayırıcı noktadır */
const parseDivisor = (s: string) => {
  const t = s.replace(/[\s,]/g, '')
  if (!/^\d+(\.\d+)?$/.test(t)) return null
  const n = Number(t)
  return n > 0 && Number.isFinite(n) ? n : null
}

/** Engine bildirimi sonucu: başarılıysa success, değilse uyarı */
function report(title: string, r: { engineNotified: boolean; warning: string | null }, detail?: string) {
  if (r.engineNotified) notify('success', title, detail)
  else notify('warning', title, [detail, r.warning ?? "Engine'e bildirilemedi."].filter(Boolean).join('\n'))
}

const fmtTime = (v: string | null) => (v ? new Date(v).toLocaleString('tr-TR', { dateStyle: 'short', timeStyle: 'short' }) : '')

const selection: RowSelectionOptions = {
  mode: 'multiRow',
  checkboxes: true,
  headerCheckbox: true,
  selectAll: 'filtered',
  enableClickSelection: false,
}

interface ImportPreview {
  file: string
  csv: IndiceCsvResult
  inserted: number
  updated: number
  unchanged: number
  /** "dosyadaki endeksleri değiştir" seçilirse silinecek kayıtlar */
  removable: IndiceStockRow[]
  indices: [string, number][]
}

export function IndiceStocks({ api, params }: IDockviewPanelProps<IndiceStocksParams>) {
  const [rows, setRows] = useState<IndiceStockRow[]>([])
  const [defs, setDefs] = useState<IndiceRow[]>([])
  /** Düzenlenmekte olan divisor metinleri (endeks → metin) */
  const [divEdits, setDivEdits] = useState<Record<string, string>>({})
  /** Engine'in hesapladığı son değerler (endeks → değer) */
  const [values, setValues] = useState<Record<string, IndexValue>>({})
  const [loading, setLoading] = useState(true)
  const [busy, setBusy] = useState(false)
  const [error, setError] = useState<string | null>(null)
  const [indice, setIndice] = useState(params.indice ?? ALL)
  const [search, setSearch] = useState('')
  const [sel, setSel] = useState<IndiceStockRow[]>([])
  const [newIdx, setNewIdx] = useState('')
  const [newStock, setNewStock] = useState('')
  const [newShares, setNewShares] = useState('')
  const [preview, setPreview] = useState<ImportPreview | null>(null)
  const [replace, setReplace] = useState(false)
  const gridApi = useRef<GridApi<IndiceStockRow> | null>(null)
  const fileRef = useRef<HTMLInputElement>(null)

  const load = useCallback(async () => {
    try {
      const r = await http.get<{ stocks: IndiceStockRow[]; indices: IndiceRow[] }>('/api/admin/indice-stocks')
      setRows(r.stocks)
      setDefs(r.indices)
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

  useEffect(() => {
    const merge = (list: IndexValue[]) => setValues((m) => ({ ...m, ...Object.fromEntries(list.map((v) => [v.name, v])) }))
    http.get<IndexValue[]>('/api/market/indices').then(merge, () => {})
    return onServerEvent('indexValues', merge)
  }, [])

  const indices = useMemo(() => {
    const m = new Map<string, number>()
    for (const r of rows) m.set(r.indiceName, (m.get(r.indiceName) ?? 0) + 1)
    return [...m.entries()].sort((a, b) => a[0].localeCompare(b[0]))
  }, [rows])

  const view = useMemo(() => (indice === ALL ? rows : rows.filter((r) => r.indiceName === indice)), [rows, indice])

  const chooseIndice = (v: string) => {
    setIndice(v)
    api.updateParameters({ indice: v })
    gridApi.current?.deselectAll()
  }

  // ---------- Tekil kayıt ----------

  const save = async (r: { id?: number; indiceName: string; stockCode: string; shares: number }) => {
    setBusy(true)
    try {
      return await http.put<IndiceChangeResult>('/api/admin/indice-stocks', r)
    } catch (e) {
      notify('error', 'Kaydedilemedi', (e as Error).message)
      return null
    } finally {
      setBusy(false)
    }
  }

  const saveDivisor = async (d: IndiceRow) => {
    const raw = divEdits[d.indiceName]
    const v = parseDivisor(raw ?? '')
    if (v == null) return notify('error', 'Geçersiz divisor', 'Pozitif bir sayı girin (ondalık ayırıcı nokta).')
    if (d.divisor != null && !(await confirmDialog({ title: `${d.indiceName} divisor değişsin mi?`, body: `${d.divisor} → ${v}`, okText: 'Kaydet' }))) return
    setBusy(true)
    try {
      report(`${d.indiceName} divisor kaydedildi`, await http.put<IndiceChangeResult>('/api/admin/indices', { indiceName: d.indiceName, divisor: v }))
      setDivEdits((m) => {
        const next = { ...m }
        delete next[d.indiceName]
        return next
      })
      await load()
    } catch (e) {
      notify('error', 'Divisor kaydedilemedi', (e as Error).message)
    } finally {
      setBusy(false)
    }
  }

  const addNew = async () => {
    const i = normCode(newIdx), s = normCode(newStock), n = parseShares(newShares)
    if (!i) return notify('error', 'Geçersiz endeks adı')
    if (!s) return notify('error', 'Geçersiz hisse kodu')
    if (n == null) return notify('error', 'Geçersiz pay adedi')
    const exists = rows.find((r) => r.indiceName === i && r.stockCode === s)
    if (exists && !(await confirmDialog({ title: `${i} / ${s} zaten tanımlı`, body: `Pay adedi ${fmtNumber(exists.shares)} → ${fmtNumber(n)} olarak güncellensin mi?`, okText: 'Güncelle' })))
      return
    const r = await save({ indiceName: i, stockCode: s, shares: n })
    if (r) {
      report(`${i} / ${s} kaydedildi`, r)
      setNewStock('')
      setNewShares('')
      await load()
    }
  }

  const onCellValueChanged = async (e: CellValueChangedEvent<IndiceStockRow>) => {
    if (!e.data || e.newValue === e.oldValue) return
    const d = e.data
    const r = await save({ id: d.id, indiceName: d.indiceName, stockCode: d.stockCode, shares: d.shares })
    if (r) report(`${d.indiceName} / ${d.stockCode} güncellendi`, r)
    await load()
  }

  const remove = async () => {
    if (sel.length === 0) return
    const names = sel.slice(0, 10).map((r) => `${r.indiceName}/${r.stockCode}`).join(', ')
    if (!(await confirmDialog({ title: `${sel.length} kayıt silinsin mi?`, body: names + (sel.length > 10 ? ` … (+${sel.length - 10})` : ''), okText: 'Sil', danger: true })))
      return
    setBusy(true)
    try {
      const r = await http.post<IndiceChangeResult>('/api/admin/indice-stocks/delete', { ids: sel.map((x) => x.id) })
      report(`${r.count} kayıt silindi`, r)
      gridApi.current?.deselectAll()
      await load()
    } catch (e) {
      notify('error', 'Silinemedi', (e as Error).message)
    } finally {
      setBusy(false)
    }
  }

  // ---------- CSV ----------

  const onFile = async (f: File | undefined) => {
    if (fileRef.current) fileRef.current.value = ''
    if (!f) return
    if (f.size > 5_000_000) return notify('error', 'Dosya çok büyük (en fazla 5 MB)')
    const csv = parseIndiceCsv(await f.text())
    if (csv.items.length === 0) {
      notify('error', 'Dosyada geçerli kayıt yok', csv.errors.slice(0, 3).map((x) => `Satır ${x.line}: ${x.msg}`).join('\n'))
      return
    }
    const cur = new Map(rows.map((r) => [`${r.indiceName}|${r.stockCode}`, r]))
    let inserted = 0, updated = 0, unchanged = 0
    for (const it of csv.items) {
      const c = cur.get(`${it.indiceName}|${it.stockCode}`)
      if (!c) inserted++
      else if (c.shares !== it.shares) updated++
      else unchanged++
    }
    const fileKeys = new Set(csv.items.map((i) => `${i.indiceName}|${i.stockCode}`))
    const idxCount = new Map<string, number>()
    for (const it of csv.items) idxCount.set(it.indiceName, (idxCount.get(it.indiceName) ?? 0) + 1)
    const removable = rows.filter((r) => idxCount.has(r.indiceName) && !fileKeys.has(`${r.indiceName}|${r.stockCode}`))
    setReplace(false)
    setPreview({ file: f.name, csv, inserted, updated, unchanged, removable, indices: [...idxCount.entries()].sort() })
  }

  const runImport = async () => {
    const p = preview!
    const r = await http.post<ImportIndiceStocksResult>('/api/admin/indice-stocks/import', {
      items: p.csv.items.map(({ indiceName, stockCode, shares }) => ({ indiceName, stockCode, shares })),
      replaceIndices: replace,
    })
    setPreview(null)
    const detail = `${r.inserted} yeni · ${r.updated} güncellenen · ${r.unchanged} değişmeyen` + (r.deleted ? ` · ${r.deleted} silinen` : '')
    if (r.inserted + r.updated + r.deleted === 0) notify('success', 'CSV içe aktarıldı', detail + ' (değişiklik yok)')
    else report('CSV içe aktarıldı', r, detail)
    await load()
  }

  const exportCsv = () => {
    const lines = ['stock_code,indice_name,shares', ...view.map((r) => `${r.stockCode},${r.indiceName},${r.shares}`)]
    const blob = new Blob([lines.join('\r\n') + '\r\n'], { type: 'text/csv;charset=utf-8' })
    const a = document.createElement('a')
    a.href = URL.createObjectURL(blob)
    a.download = `indice_stocks${indice === ALL ? '' : '_' + indice}.csv`
    a.click()
    setTimeout(() => URL.revokeObjectURL(a.href), 1000)
  }

  // ---------- Grid ----------

  const cols = useMemo<ColDef<IndiceStockRow>[]>(
    () => [
      {
        field: 'indiceName',
        headerName: 'Endeks ✎',
        initialWidth: 110,
        editable: true,
        cellClass: 'editable-cell',
        valueParser: (p) => normCode(p.newValue) ?? p.oldValue,
        initialSort: 'asc',
      },
      {
        field: 'stockCode',
        headerName: 'Hisse ✎',
        initialWidth: 110,
        editable: true,
        cellClass: 'editable-cell',
        valueParser: (p) => normCode(p.newValue) ?? p.oldValue,
        initialSort: 'asc',
      },
      {
        field: 'shares',
        headerName: 'Pay Adedi ✎',
        headerTooltip: 'Endeks hesaplamasında kullanılan pay adedi. Düzenlemek için çift tıklayın',
        initialWidth: 150,
        type: 'numeric',
        editable: true,
        cellClass: 'num editable-cell',
        valueFormatter: (p) => (p.value == null ? '' : fmtNumber(p.value)),
        valueParser: (p) => parseShares(String(p.newValue ?? '')) ?? p.oldValue,
      },
      { colId: 'fill', headerName: '', initialFlex: 1, sortable: false, resizable: false },
    ],
    [],
  )

  return (
    <div className="panel">
      <div className="panel-toolbar">
        <span className="panel-title">Endeks Bileşenleri</span>
        <select className="sp-input" style={{ width: 120 }} value={indice} onChange={(e) => chooseIndice(e.target.value)} title="Endeks filtresi">
          <option value={ALL}>Tüm endeksler ({rows.length})</option>
          {indices.map(([n, c]) => (
            <option key={n} value={n}>
              {n} ({c})
            </option>
          ))}
        </select>
        <input className="sp-input" style={{ width: 110 }} placeholder="Ara…" value={search} onChange={(e) => setSearch(e.target.value)} />
        <div style={{ flex: 1 }} />
        <button className="sp-btn danger" disabled={sel.length === 0 || busy} onClick={() => void remove()}>
          Sil{sel.length ? ` (${sel.length})` : ''}
        </button>
        <button className="sp-btn" disabled={busy} onClick={() => fileRef.current?.click()} title="CSV: hisse, endeks, pay adedi (başlık isteğe bağlı)">
          CSV içe aktar
        </button>
        <button className="sp-btn ghost hide-narrow" disabled={view.length === 0} onClick={exportCsv} title="Görünen kayıtları CSV olarak indir">
          Dışa aktar
        </button>
        <button className="sp-btn ghost" disabled={loading || busy} onClick={() => (setLoading(true), void load())}>
          Yenile
        </button>
        <input ref={fileRef} type="file" accept=".csv,.txt,text/csv,text/plain" hidden onChange={(e) => void onFile(e.target.files?.[0])} />
      </div>
      <form
        className="panel-toolbar indice-add"
        onSubmit={(e) => {
          e.preventDefault()
          void addNew()
        }}
      >
        <input className="sp-input" style={{ width: 90 }} list="indice-names" placeholder="Endeks" value={newIdx} onChange={(e) => setNewIdx(e.target.value.toUpperCase())} />
        <datalist id="indice-names">
          {indices.map(([n]) => (
            <option key={n} value={n} />
          ))}
        </datalist>
        <input className="sp-input" style={{ width: 90 }} placeholder="Hisse" value={newStock} onChange={(e) => setNewStock(e.target.value.toUpperCase())} />
        <input className="sp-input num" style={{ width: 140 }} placeholder="Pay adedi" inputMode="numeric" value={newShares} onChange={(e) => setNewShares(e.target.value)} />
        <button type="submit" className="sp-btn primary" disabled={busy || !newIdx || !newStock || !newShares}>
          Ekle / Güncelle
        </button>
      </form>
      {defs.length > 0 && (
        <div className="indice-defs">
          {defs
            .filter((d) => indice === ALL || d.indiceName === indice)
            .map((d) => {
              const edit = divEdits[d.indiceName]
              const dirty = edit != null && parseDivisor(edit) !== d.divisor
              return (
                <form
                  key={d.indiceName}
                  className="indice-def"
                  onSubmit={(e) => {
                    e.preventDefault()
                    void saveDivisor(d)
                  }}
                >
                  <b>{d.indiceName}</b>
                  <span className="muted">{d.stocks} hisse</span>
                  <span className="muted">Divisor</span>
                  <input
                    className="sp-input num"
                    style={{ width: 170 }}
                    inputMode="decimal"
                    placeholder="tanımsız"
                    value={edit ?? (d.divisor != null ? String(d.divisor) : '')}
                    onChange={(e) => setDivEdits({ ...divEdits, [d.indiceName]: e.target.value })}
                  />
                  {dirty && (
                    <button type="submit" className="sp-btn primary" disabled={busy}>
                      Kaydet
                    </button>
                  )}
                  <IndexValueView v={values[d.indiceName]} />
                  {d.divisor == null ? (
                    <span className="sp-badge warn" title="Divisor tanımlanmadan engine bu endeksi hesaplamaz">
                      divisor tanımsız
                    </span>
                  ) : (
                    <span className="muted hide-narrow" title="Son divisor güncellemesi">
                      {fmtTime(d.updatedAt)} · {d.updatedBy}
                    </span>
                  )}
                </form>
              )
            })}
        </div>
      )}
      <div className="panel-body">
        {error ? (
          <div className="placeholder down">Veri alınamadı: {error}</div>
        ) : (
          <AgGridReact<IndiceStockRow>
            theme={gridTheme}
            rowData={view}
            columnDefs={cols}
            defaultColDef={{ resizable: true, sortable: true }}
            getRowId={(p) => String(p.data.id)}
            rowSelection={selection}
            quickFilterText={search}
            onGridReady={(e) => (gridApi.current = e.api)}
            onSelectionChanged={(e: SelectionChangedEvent<IndiceStockRow>) => setSel(e.api.getSelectedRows())}
            singleClickEdit={false}
            stopEditingWhenCellsLoseFocus
            onCellValueChanged={(e) => void onCellValueChanged(e)}
            loading={loading}
            overlayNoRowsTemplate='<span class="muted">Kayıt yok — CSV içe aktarın veya yukarıdan ekleyin</span>'
          />
        )}
      </div>

      {preview && (
        <FormDialog title={`CSV içe aktar: ${preview.file}`} okText="İçe aktar" onOk={runImport} onCancel={() => setPreview(null)}>
          <div className="indice-preview">
            <div className="muted">Kolonlar: {preview.csv.layout}</div>
            <div>
              <b>{preview.csv.items.length}</b> kayıt · {preview.indices.map(([n, c]) => `${n} (${c})`).join(', ')}
            </div>
            <div>
              <span className="sp-badge">{preview.inserted} yeni</span> <span className="sp-badge warn">{preview.updated} güncellenecek</span>{' '}
              <span className="sp-badge">{preview.unchanged} değişmeyen</span>
            </div>
            {preview.csv.duplicates > 0 && <div className="muted">{preview.csv.duplicates} tekrar eden satır: son değer kullanılacak.</div>}
            {preview.csv.errors.length > 0 && (
              <div className="down">
                {preview.csv.errors.length} satır atlanacak:
                <ul className="indice-errors">
                  {preview.csv.errors.slice(0, 8).map((x) => (
                    <li key={x.line}>
                      Satır {x.line}: {x.msg}
                    </li>
                  ))}
                  {preview.csv.errors.length > 8 && <li>…</li>}
                </ul>
              </div>
            )}
            <label className="indice-check">
              <input type="checkbox" checked={replace} onChange={(e) => setReplace(e.target.checked)} />
              <span>
                Dosyadaki endeksleri tamamen değiştir
                {preview.removable.length > 0 ? (
                  <span className={replace ? 'down' : 'muted'}>
                    {' '}
                    — dosyada olmayan {preview.removable.length} hisse silinir ({preview.removable.slice(0, 6).map((r) => `${r.indiceName}/${r.stockCode}`).join(', ')}
                    {preview.removable.length > 6 ? ' …' : ''})
                  </span>
                ) : (
                  <span className="muted"> — silinecek kayıt yok</span>
                )}
              </span>
            </label>
          </div>
        </FormDialog>
      )}
    </div>
  )
}

/** Engine'in hesapladığı değer: son işlem ve bid/ask; yedek fiyat kullanılan taraf uyarılı */
function IndexValueView({ v }: { v: IndexValue | undefined }) {
  if (!v) return <span className="muted hide-narrow">engine değeri yok</span>
  if (!v.valid)
    return (
      <span className="sp-badge warn" title={v.unresolved ? `${v.unresolved} bileşenin orderbook'u bulunamadı` : 'Engine bu endeksi hesaplamıyor'}>
        {v.unresolved ? `${v.unresolved} hisse bulunamadı` : 'hesaplanmıyor'}
      </span>
    )
  const warn = (n: number, side: string) => (n ? `${n} hissede ${side} fiyatı yok (yedek fiyat kullanıldı)` : '')
  const tip = [
    `Son işlem: ${fmtNumber(v.last, 2)}${v.missingLast ? ` (${v.missingLast} hissede işlem yok, referans fiyatı)` : ''}`,
    `Bid: ${fmtNumber(v.bid, 2)}  Ask: ${fmtNumber(v.ask, 2)}  Mid: ${fmtNumber(v.mid, 2)}`,
    warn(v.missingBid, 'alış'),
    warn(v.missingAsk, 'satış'),
    `Güncelleme: ${new Date(v.time).toLocaleTimeString('tr-TR')}`,
  ]
    .filter(Boolean)
    .join('\n')
  return (
    <span className="indice-value num" title={tip}>
      <b>{fmtNumber(v.last, 2)}</b>
      <span className={`hide-narrow ${v.missingBid || v.missingAsk ? 'warn' : 'muted'}`}>
        {fmtNumber(v.bid, 2)} / {fmtNumber(v.ask, 2)}
      </span>
    </span>
  )
}
