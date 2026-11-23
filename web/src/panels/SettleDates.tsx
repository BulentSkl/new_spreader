import { useCallback, useEffect, useMemo, useRef, useState } from 'react'
import type { IDockviewPanelProps } from 'dockview-react'
import { AgGridReact } from 'ag-grid-react'
import type { CellValueChangedEvent, ColDef, ICellRendererParams } from 'ag-grid-community'
import { gridTheme } from './agTheme'
import { http } from '../api/http'
import { confirmDialog } from '../components/Dialogs'
import { notify } from '../stores/notify'
import { onServerEvent } from '../api/hub'
import type { MissingSettleDate, PairChangeResult, SettleDateRow } from '../api/types'

/**
 * Takas tarihleri (admin; eski ucUpdateSettleDates). Vadeye kalan gün — dolayısıyla getiri —
 * takas tarihi tanımlıysa ondan hesaplanır. Her değişiklik anında kaydedilir ve pair'ler yeniden yüklenir.
 */

interface SettleDatesParams {
  showPast?: boolean
}

interface Row {
  expireDate: string
  settleDate: string | null
  contracts: number
  pairs: number
  past: boolean
}

const day = (v: string | null | undefined) => (v ? v.slice(0, 10) : null)
const fmt = (v: string | null | undefined) => (v ? new Date(v.slice(0, 10) + 'T00:00:00').toLocaleDateString('tr-TR') : '')
const diffDays = (a: string, b: string) => Math.round((Date.parse(b) - Date.parse(a)) / 86_400_000)

export function SettleDates({ api, params }: IDockviewPanelProps<SettleDatesParams>) {
  const [items, setItems] = useState<Row[]>([])
  const [missing, setMissing] = useState<MissingSettleDate[]>([])
  const [loading, setLoading] = useState(true)
  const [busy, setBusy] = useState(false)
  const [error, setError] = useState<string | null>(null)
  const [showPast, setShowPast] = useState(params.showPast ?? false)
  const [newExp, setNewExp] = useState('')
  const [newSet, setNewSet] = useState('')
  /** Eksik vadeler için kullanıcının düzelttiği öneriler (vade → takas) */
  const [edits, setEdits] = useState<Record<string, string>>({})

  const load = useCallback(async () => {
    try {
      const r = await http.get<{ items: SettleDateRow[]; missing: MissingSettleDate[] }>('/api/admin/settle-dates')
      setItems(r.items.map((i) => ({ ...i, expireDate: day(i.expireDate)!, settleDate: day(i.settleDate) })))
      setMissing(r.missing)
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
    let t: ReturnType<typeof setTimeout> | undefined
    const off = onServerEvent('pairsChanged', () => {
      clearTimeout(t)
      t = setTimeout(() => void load(), 300)
    })
    return () => (clearTimeout(t), off())
  }, [load])

  const save = async (expireDate: string, settleDate: string | null, quiet = false) => {
    setBusy(true)
    try {
      const r = await http.put<PairChangeResult>('/api/admin/settle-dates', { expireDate, settleDate })
      if (!quiet) {
        if (r.engineNotified) notify('success', `Takas tarihi kaydedildi: ${fmt(expireDate)}`)
        else notify('warning', `Takas tarihi kaydedildi: ${fmt(expireDate)}`, r.warning ?? "Engine'e bildirilemedi.")
      }
      return true
    } catch (e) {
      notify('error', 'Kaydedilemedi', (e as Error).message)
      return false
    } finally {
      setBusy(false)
    }
  }

  const saveAndReload = async (expireDate: string, settleDate: string | null) => {
    if (await save(expireDate, settleDate)) await load()
  }

  const saveAllMissing = async () => {
    if (!(await confirmDialog({ title: `${missing.length} vade kaydedilsin mi?`, body: 'Önerilen (veya düzenlediğiniz) takas tarihleri kaydedilecek.', okText: 'Kaydet' })))
      return
    let ok = 0
    for (const m of missing) if (await save(day(m.expireDate)!, edits[day(m.expireDate)!] ?? day(m.suggested), true)) ok++
    notify(ok === missing.length ? 'success' : 'warning', `${ok}/${missing.length} takas tarihi kaydedildi`)
    setEdits({})
    await load()
  }

  const remove = async (r: Row) => {
    const body = r.pairs > 0 ? `Bu vadeyi kullanan ${r.pairs} pair'in vadeye kalan günü vade tarihinden hesaplanacak.` : 'Kayıt silinecek.'
    if (!(await confirmDialog({ title: `${fmt(r.expireDate)} silinsin mi?`, body, okText: 'Sil', danger: true }))) return
    setBusy(true)
    try {
      await http.del(`/api/admin/settle-dates/${r.expireDate}`)
      notify('success', `${fmt(r.expireDate)} silindi`)
      await load()
    } catch (e) {
      notify('error', 'Silinemedi', (e as Error).message)
    } finally {
      setBusy(false)
    }
  }

  const addNew = async () => {
    if (!newExp) return
    if (await save(newExp, newSet || null)) {
      setNewExp('')
      setNewSet('')
      await load()
    }
  }

  // Hücre renderer'ı sabit kolon tanımından en güncel fonksiyonu çağırsın
  const removeRef = useRef(remove)
  useEffect(() => {
    removeRef.current = remove
  })

  const rows = useMemo(() => items.filter((i) => showPast || !i.past), [items, showPast])
  const pastCount = items.length - items.filter((i) => !i.past).length

  const cols = useMemo<ColDef<Row>[]>(
    () => [
      { field: 'expireDate', headerName: 'Vade', initialWidth: 110, type: 'numeric', cellClass: 'num', valueFormatter: (p) => fmt(p.value), initialSort: 'asc' },
      {
        field: 'settleDate',
        headerName: 'Takas ✎',
        headerTooltip: 'Düzenlemek için çift tıklayın',
        initialWidth: 120,
        type: 'numeric',
        editable: true,
        cellEditor: 'agDateStringCellEditor',
        cellClass: (p) => (p.value ? 'num editable-cell' : 'num editable-cell cell-down'),
        valueFormatter: (p) => (p.value ? fmt(p.value) : 'tanımsız'),
      },
      {
        colId: 'diff',
        headerName: 'Fark',
        headerTooltip: 'Takas − vade (takvim günü)',
        initialWidth: 64,
        type: 'numeric',
        cellClass: 'num muted',
        valueGetter: (p) => (p.data?.settleDate ? diffDays(p.data.expireDate, p.data.settleDate) : null),
        valueFormatter: (p) => (p.value == null ? '' : `+${p.value}g`),
      },
      { field: 'contracts', headerName: 'Kontrat', initialWidth: 80, type: 'numeric', cellClass: 'num muted' },
      { field: 'pairs', headerName: 'Pair', initialWidth: 64, type: 'numeric', cellClass: 'num muted' },
      {
        colId: 'actions',
        headerName: '',
        initialFlex: 1,
        minWidth: 60,
        sortable: false,
        cellRenderer: (p: ICellRendererParams<Row>) =>
          p.data ? (
            <button className="mini danger" disabled={busy} onClick={() => void removeRef.current(p.data!)} title="Sil">
              Sil
            </button>
          ) : null,
      },
    ],
    [busy],
  )

  const onCellValueChanged = (e: CellValueChangedEvent<Row>) => {
    if (!e.data || e.newValue === e.oldValue) return
    void saveAndReload(e.data.expireDate, e.newValue || null)
  }

  return (
    <div className="panel">
      <div className="panel-toolbar">
        <span className="panel-title">Takas Tarihleri</span>
        {pastCount > 0 && (
          <button className={`chip ${showPast ? 'on' : ''}`} onClick={() => (setShowPast(!showPast), api.updateParameters({ showPast: !showPast }))}>
            Geçmiş ({pastCount})
          </button>
        )}
        <div style={{ flex: 1 }} />
        <div className="hide-narrow settle-add">
          <input className="sp-input num" type="date" value={newExp} onChange={(e) => setNewExp(e.target.value)} title="Vade tarihi" />
          <span className="muted">→</span>
          <input className="sp-input num" type="date" value={newSet} onChange={(e) => setNewSet(e.target.value)} title="Takas tarihi" />
          <button className="sp-btn" disabled={!newExp || busy} onClick={() => void addNew()}>
            Ekle
          </button>
        </div>
        <button className="sp-btn ghost" disabled={loading || busy} onClick={() => (setLoading(true), void load())}>
          Yenile
        </button>
      </div>
      <div className="panel-body settle-body">
        {error ? (
          <div className="placeholder down">Veri alınamadı: {error}</div>
        ) : (
          <>
            {missing.length > 0 && (
              <div className="settle-missing">
                <div className="settle-missing-head">
                  <span className="sp-badge warn">Takas tarihi tanımsız: {missing.length} vade</span>
                  <span className="muted hide-narrow">Öneri: vade + 2 iş günü (resmi tatilleri kontrol edin)</span>
                  <div style={{ flex: 1 }} />
                  <button className="sp-btn primary" disabled={busy} onClick={() => void saveAllMissing()}>
                    Tümünü kaydet
                  </button>
                </div>
                <div className="settle-missing-list">
                  {missing.map((m) => {
                    const exp = day(m.expireDate)!
                    const val = edits[exp] ?? day(m.suggested)!
                    return (
                      <div key={exp} className="settle-missing-row">
                        <span className="num">{fmt(exp)}</span>
                        <span className="muted">→</span>
                        <input className="sp-input num" type="date" value={val} onChange={(e) => setEdits({ ...edits, [exp]: e.target.value })} />
                        <span className="muted num" title="Vadeli kontrat / pair">
                          {m.contracts} k · {m.pairs} p
                        </span>
                        <button className="sp-btn" disabled={busy || !val} onClick={() => void saveAndReload(exp, val)}>
                          Kaydet
                        </button>
                      </div>
                    )
                  })}
                </div>
              </div>
            )}
            <div className="settle-grid">
              <AgGridReact<Row>
                theme={gridTheme}
                rowData={rows}
                columnDefs={cols}
                defaultColDef={{ resizable: true, sortable: true }}
                getRowId={(p) => p.data.expireDate}
                singleClickEdit={false}
                stopEditingWhenCellsLoseFocus
                onCellValueChanged={onCellValueChanged}
                rowClassRules={{ 'row-dim': (p) => !!p.data?.past }}
                loading={loading}
                overlayNoRowsTemplate='<span class="muted">Kayıt yok</span>'
              />
            </div>
          </>
        )}
      </div>
    </div>
  )
}
