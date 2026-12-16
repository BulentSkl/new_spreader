import { useCallback, useEffect, useMemo, useRef, useState } from 'react'
import type { IDockviewPanelProps } from 'dockview-react'
import { AgGridReact } from 'ag-grid-react'
import type { ColDef, ValueFormatterParams } from 'ag-grid-community'
import { gridTheme } from './agTheme'
import { useSelectedAccountData } from '../stores/account'
import { useBots } from '../stores/bots'
import { useMarket } from '../stores/market'
import { http } from '../api/http'
import { onServerEvent } from '../api/hub'
import { commands } from '../api/commands'
import { confirmDialog } from '../components/Dialogs'
import { fmtNumber } from '../utils/format'
import { useBestQuote } from '../utils/useBestQuote'
import {
  basketQty,
  basketQtyExact,
  contractsForAmount,
  DEFAULT_IDX_PARAMS,
  fmtYmd,
  idxHasPosition,
  parseIdxParams,
  parseIdxReport,
  validateIdxParams,
} from '../utils/indexArb'
import type { BotExecution, BotJob, IdxParams, IdxReport, IndexComponents, IndexValue, SymbolInfo } from '../api/types'

/**
 * Endeks arbitraj botları (engine tipi "IDX"): vadeli endeks short + endeks hisse sepeti long.
 * Üstte botlar, altta seçili botun pozisyonları / gerçekleşmeleri; hesaplayıcı yeni bot diyaloğunda.
 */

const JOB_TYPE = 'IDX'

interface IndexArbParams {
  selected?: number
  tab?: DetailTab
}
type DetailTab = 'positions' | 'executions'

interface BotRow {
  job: BotJob
  id: number
  name: string
  status: string
  params: IdxParams | null
  report: IdxReport | null
}

const fmt = (digits: number) => (p: ValueFormatterParams) => fmtNumber(p.value, digits)
/** Form sayısı: binlik virgül, ondalık nokta (1,234.50). "0,5" gibi virgül-ondalık yazımı da kabul eder. */
function parseFormNumber(v: string): number {
  const t = v.trim().replace(/\s/g, '')
  if (!t) return NaN
  const norm = /^-?\d{1,3}(,\d{3})+(\.\d+)?$/.test(t) ? t.replace(/,/g, '') : t.replace(',', '.')
  const n = Number(norm)
  return Number.isFinite(n) ? n : NaN
}
const formFmt = new Intl.NumberFormat('en-US', { maximumFractionDigits: 6 })
const fmtForm = (n: number) => formFmt.format(n)

/** Bot formu alan açıklamaları: kutunun üstüne gelince görünür (C7) */
const FIELD_HELP: Record<string, string> = {
  name: 'Botun listede görünecek adı. Oluşturulduktan sonra değiştirilemez.',
  index: 'Arbitrajı yapılacak endeks (ör. XU030). Hisse sepeti bu endeksin bileşenlerinden ve divisor tanımından hesaplanır.',
  future: 'Short açılacak vadeli endeks kontratı. Her bot tek bir vadeyle çalışır.',
  open_basis: 'Açılış eşiği (puan): vadeli alış − endeks satış ≥ bu değer olunca bir parti açılır (vadeli satış + hisse sepeti alışı).',
  close_basis: 'Kapanış eşiği (puan): vadeli satış − endeks alış ≤ bu değer olunca bir parti kapanır (vadeli alış + hisselerden orantılı satış).',
  max_contracts: 'Bot en fazla bu kadar vadeli kontrat açık pozisyon taşır.',
  batch_contracts: 'Tek seferde (bir partide) açılıp kapanacak kontrat sayısı. Maks. kontrattan büyük olamaz.',
  ticks: 'Emirler aktif fiyattan bu kadar fiyat kademesi öteye IOC olarak gönderilir (tavan/taban ile sınırlı). Büyüdükçe dolma ihtimali artar, maliyet de artar.',
  multiplier: 'Kontrat çarpanı: 1 kontrat = çarpan × endeks değeri. Vadeli seçilince kontrattan otomatik gelir.',
  close_only_days: 'Vadeye bu kadar iş günü (veya daha az) kala bot yeni pozisyon açmaz, yalnızca kapatır.',
  max_retries: 'Bir partide dolmayan bacaklar için en fazla kaç tur yeniden emir gönderileceği. Bu turlarda tamamlanamazsa bot duraklar.',
  retry_delay_ms: 'Yeniden deneme turları arasında beklenecek süre (milisaniye).',
  batch_interval_ms: 'Bir parti tamamlandıktan sonra yenisi için beklenecek süre (milisaniye).',
  close_only: 'İşaretliyse bot yeni pozisyon açmaz; yalnızca kapanış eşiği gelince eldeki pozisyonu kapatır.',
  dry_run: 'Deneme modu: borsaya emir gönderilmez, dolumlar anlık alış/satış fiyatından simüle edilir.',
  start_now: 'İşaretliyse bot kaydedilir kaydedilmez çalışmaya başlar; değilse duraklatılmış olarak oluşturulur.',
}

const plClass = (p: { value: number | null | undefined }) => (p.value == null ? 'num' : p.value >= 0 ? 'num cell-up' : 'num cell-down')

const STATUS_TEXT: Record<string, string> = { running: 'Çalışıyor', paused: 'Durdu', stopped: 'Durdu', done: 'Bitti', canceled: 'İptal' }
const statusClass = (s: string) => (s === 'running' ? 'st-fill' : s === 'paused' || s === 'stopped' ? 'st-work' : 'st-cxl')

/** Engine'in hesapladığı endeks değerleri (canlı) */
function useIndexValues() {
  const [values, setValues] = useState<Record<string, IndexValue>>({})
  useEffect(() => {
    const merge = (list: IndexValue[]) => setValues((m) => ({ ...m, ...Object.fromEntries(list.map((v) => [v.name, v])) }))
    http.get<IndexValue[]>('/api/market/indices').then(merge, () => {})
    return onServerEvent('indexValues', merge)
  }, [])
  return values
}

export function IndexArb({ api, params }: IDockviewPanelProps<IndexArbParams>) {
  const [accountId] = useSelectedAccountData()
  const bots = useBots((s) => (accountId != null ? s.byAccount[accountId] : undefined))
  const loading = useBots((s) => (accountId != null ? s.loading[accountId] : false))
  const error = useBots((s) => (accountId != null ? s.error[accountId] : null))
  const load = useBots((s) => s.load)
  const indexValues = useIndexValues()
  const [selected, setSelected] = useState<number | null>(params.selected ?? null)
  const [tab, setTab] = useState<DetailTab>(params.tab ?? 'positions')
  const [dialog, setDialog] = useState<{ edit: BotRow | null } | null>(null)

  const persist = useCallback((p: Partial<IndexArbParams>) => api.updateParameters({ ...api.getParameters(), ...p }), [api])

  useEffect(() => {
    if (accountId != null && !bots) void load(accountId)
  }, [accountId, bots, load])

  const rows = useMemo<BotRow[]>(
    () =>
      [...(bots?.values() ?? [])]
        .filter((j) => j.jobType === JOB_TYPE)
        .map((job) => ({
          job,
          id: job.jobID,
          name: job.jobName ?? '',
          status: job.status ?? '',
          params: parseIdxParams(job.parameters),
          report: parseIdxReport(job.report),
        })),
    [bots],
  )
  const sel = rows.find((r) => r.id === selected) ?? null

  const choose = (id: number | null) => {
    setSelected(id)
    persist({ selected: id ?? undefined })
  }

  const cols = useMemo<ColDef<BotRow>[]>(
    () => [
      { field: 'name', headerName: 'Bot', initialWidth: 130, initialSort: 'asc' },
      { colId: 'future', headerName: 'Vadeli', initialWidth: 110, cellClass: 'num', valueGetter: (p) => p.data?.params?.future ?? '' },
      {
        colId: 'status',
        headerName: 'Durum',
        initialWidth: 120,
        valueGetter: (p) => p.data?.status,
        cellRenderer: (p: { data?: BotRow }) => {
          const r = p.data
          if (!r) return null
          return (
            <span className="idx-status">
              <span className={statusClass(r.status)}>{STATUS_TEXT[r.status] ?? r.status}</span>
              {r.params?.dry_run && <span className="sp-badge warn">DRY</span>}
              {r.report?.close_only && <span className="sp-badge warn" title="Yalnızca kapanış">CO</span>}
            </span>
          )
        },
      },
      {
        colId: 'contracts',
        headerName: 'Kontrat',
        initialWidth: 80,
        type: 'numeric',
        cellClass: 'num',
        valueGetter: (p) => p.data?.report?.open_contracts ?? null,
        valueFormatter: (p) => (p.value == null ? '' : `${p.value} / ${p.data?.params?.max_contracts ?? '?'}`),
      },
      {
        colId: 'basisOpen',
        headerName: 'Açılış bazı',
        headerTooltip: 'Vadeli bid − endeks ask (eşik: açılış bazı)',
        initialWidth: 100,
        type: 'numeric',
        valueGetter: (p) => p.data?.report?.basis_open ?? null,
        cellClass: (p) => basisClass(p.value, p.data?.params?.open_basis, true),
        valueFormatter: (p) => basisText(p.value, p.data?.params?.open_basis),
      },
      {
        colId: 'basisClose',
        headerName: 'Kapanış bazı',
        headerTooltip: 'Vadeli ask − endeks bid (eşik: kapanış bazı)',
        initialWidth: 100,
        type: 'numeric',
        valueGetter: (p) => p.data?.report?.basis_close ?? null,
        cellClass: (p) => basisClass(p.value, p.data?.params?.close_basis, false),
        valueFormatter: (p) => basisText(p.value, p.data?.params?.close_basis),
      },
      {
        colId: 'unrealized',
        headerName: 'Açık K/Z',
        headerTooltip: 'Pozisyon şu an kapatılsa (vadeli ask, hisse bid)',
        initialWidth: 100,
        type: 'numeric',
        valueGetter: (p) => p.data?.report?.unrealized_pnl ?? null,
        cellClass: plClass,
        valueFormatter: fmt(0),
      },
      {
        colId: 'realized',
        headerName: 'Gerç. K/Z',
        initialWidth: 100,
        type: 'numeric',
        valueGetter: (p) => p.data?.report?.realized_pnl ?? null,
        cellClass: plClass,
        valueFormatter: fmt(0),
      },
      {
        colId: 'expiry',
        headerName: 'Vade',
        initialWidth: 110,
        cellClass: 'num muted',
        valueGetter: (p) => p.data?.report?.days_to_expiry ?? null,
        valueFormatter: (p) => {
          const r = p.data?.report
          if (!r?.expire_date) return ''
          return `${fmtYmd(r.expire_date)}${p.value != null ? ` (${p.value}g)` : ''}`
        },
      },
      {
        colId: 'reason',
        headerName: 'Not',
        initialFlex: 1,
        minWidth: 120,
        valueGetter: (p) => {
          const r = p.data?.report
          if (!r) return ''
          const parts: string[] = []
          if (r.plan) parts.push(`${r.plan.open ? 'Açılış' : 'Kapanış'} partisi sürüyor (${r.plan.contracts} kntr, tur ${r.plan.rounds})`)
          if (r.reason) parts.push(r.reason)
          return parts.join(' · ')
        },
        cellClass: (p) => (p.data?.report?.reason ? 'cell-down' : 'muted'),
        tooltipValueGetter: (p) => p.value,
      },
    ],
    [],
  )

  const idxName = sel?.params?.index ?? 'XU030'
  const iv = indexValues[idxName]

  return (
    <div className="panel">
      <div className="panel-toolbar">
        <span className="panel-title">Endeks Arbitraj</span>
        {iv && (
          <span className="panel-sub num" title={`${iv.name} engine değeri (bid / ask)`}>
            {iv.name} {fmtNumber(iv.bid, 2)} / {fmtNumber(iv.ask, 2)}
            {!iv.valid && <span className="sp-badge warn" style={{ marginLeft: 6 }}>geçersiz</span>}
          </span>
        )}
        <div style={{ flex: 1 }} />
        <button className="sp-btn ghost" disabled={accountId == null} onClick={() => accountId != null && void load(accountId)}>
          Yenile
        </button>
        <button className="sp-btn primary" disabled={accountId == null} onClick={() => setDialog({ edit: null })}>
          Yeni bot
        </button>
      </div>
      <div className="panel-body idx-body">
        <div className="idx-list">
          {error ? (
            <div className="placeholder down">Botlar alınamadı: {error}</div>
          ) : (
            <AgGridReact<BotRow>
              theme={gridTheme}
              rowData={rows}
              columnDefs={cols}
              defaultColDef={{ resizable: true, sortable: true }}
              getRowId={(p) => String(p.data.id)}
              rowSelection={{ mode: 'singleRow', checkboxes: false, enableClickSelection: true }}
              onRowClicked={(e) => e.data && choose(e.data.id)}
              onRowDoubleClicked={(e) => e.data && setDialog({ edit: e.data })}
              onFirstDataRendered={(e) => selected != null && e.api.getRowNode(String(selected))?.setSelected(true)}
              tooltipShowDelay={400}
              animateRows={false}
              overlayNoRowsTemplate={
                accountId == null ? 'Hesap seçilmedi' : loading ? 'Yükleniyor…' : '<span class="muted">Bot yok — “Yeni bot” ile oluşturun</span>'
              }
            />
          )}
        </div>
        <div className="idx-detail">
          {sel ? (
            <BotDetail
              row={sel}
              accountId={accountId!}
              tab={tab}
              setTab={(t) => (setTab(t), persist({ tab: t }))}
              onEdit={() => setDialog({ edit: sel })}
            />
          ) : (
            <div className="placeholder muted">Ayrıntı için bir bot seçin</div>
          )}
        </div>
      </div>
      {dialog && accountId != null && (
        <BotDialog
          accountId={accountId}
          edit={dialog.edit}
          indexValues={indexValues}
          onClose={(id) => {
            setDialog(null)
            if (id != null) choose(id)
          }}
        />
      )}
    </div>
  )
}

function basisText(v: number | null | undefined, threshold: number | undefined) {
  if (v == null) return '—'
  return threshold == null ? fmtNumber(v, 2) : `${fmtNumber(v, 2)} (${fmtNumber(threshold, 1)})`
}
/** Eşik tetiklenmişse vurgulu */
function basisClass(v: number | null | undefined, threshold: number | undefined, open: boolean) {
  if (v == null || threshold == null) return 'num muted'
  const hit = open ? v >= threshold : v <= threshold
  return hit ? 'num cell-up' : 'num'
}

// ======================================================================
//  Detay
// ======================================================================

interface PosRow {
  key: string
  code: string
  market: 'V' | 'S'
  qty: number
  avg: number
  mark: number | null
  realized: number
  unrealized: number | null
  shares: number | null
  target: number | null
}

function BotDetail({
  row,
  accountId,
  tab,
  setTab,
  onEdit,
}: {
  row: BotRow
  accountId: number
  tab: DetailTab
  setTab: (t: DetailTab) => void
  onEdit: () => void
}) {
  const r = row.report
  const p = row.params
  const running = row.status === 'running'
  const busy = idxHasPosition(r)

  const send = async (status: string, msg: string) =>
    commands.updateJob(
      { accountId, jobId: row.id, jobType: JOB_TYPE, jobName: row.name, status, parameters: row.job.parameters ?? '{}' },
      msg,
    )

  const start = async () => {
    if (!p) return
    if (
      !p.dry_run &&
      !(await confirmDialog({
        title: 'Botu başlat',
        body: (
          <div className="confirm-body">
            <div className="confirm-main">
              <b>{row.name}</b> gerçek emir gönderecek.
            </div>
            <div className="muted">
              {p.future} · açılış ≥ {p.open_basis} · kapanış ≤ {p.close_basis} · en fazla {p.max_contracts} kontrat ({p.batch_contracts}'lik partiler)
            </div>
          </div>
        ),
        okText: 'Başlat',
        danger: true,
      }))
    )
      return
    await send('start', 'Başlatma gönderildi')
  }

  const cancel = async () => {
    if (busy) return
    if (!(await confirmDialog({ title: 'Botu kaldır', body: `${row.name} iptal edilip listeden kaldırılacak.`, okText: 'Kaldır', danger: true })))
      return
    await send('cancel', 'İptal gönderildi')
  }

  const posRows = useMemo<PosRow[]>(() => {
    if (!r) return []
    const mult = p?.multiplier ?? 10
    const list: PosRow[] = []
    const fMark = r.fut.qty < 0 ? r.fut_ask : r.fut_bid
    list.push({
      key: 'F',
      code: r.fut.symbol,
      market: 'V',
      qty: r.fut.qty,
      avg: r.fut.avg,
      mark: fMark || null,
      realized: r.fut.realized,
      unrealized: r.fut.qty && fMark ? r.fut.qty * (fMark - r.fut.avg) * mult : r.fut.qty ? null : 0,
      shares: null,
      target: r.plan ? r.plan.fut_target : null,
    })
    for (const s of r.stocks) {
      const bid = s.bid ?? 0
      list.push({
        key: String(s.book_id),
        code: s.code,
        market: 'S',
        qty: s.qty,
        avg: s.avg,
        mark: bid || null,
        realized: s.realized,
        unrealized: s.qty && bid ? s.qty * (bid - s.avg) : s.qty ? null : 0,
        shares: s.shares,
        target: r.plan ? (r.plan.targets[String(s.book_id)] ?? null) : null,
      })
    }
    return list
  }, [r, p])

  const posCols = useMemo<ColDef<PosRow>[]>(
    () => [
      { field: 'code', headerName: 'Sembol', initialWidth: 120, cellClass: 'num' },
      { field: 'qty', headerName: 'Adet', initialWidth: 90, type: 'numeric', cellClass: plClass, valueFormatter: fmt(0) },
      { field: 'avg', headerName: 'Ort.Fiyat', initialWidth: 90, type: 'numeric', cellClass: 'num', valueFormatter: (q) => (q.data?.qty ? fmtNumber(q.value, 3) : '') },
      { field: 'mark', headerName: 'Kapanış fiyatı', headerTooltip: 'Vadeli short → ask, hisse → bid', initialWidth: 100, type: 'numeric', cellClass: 'num muted', valueFormatter: fmt(2) },
      { field: 'unrealized', headerName: 'Açık K/Z', initialWidth: 100, type: 'numeric', cellClass: plClass, valueFormatter: fmt(0) },
      { field: 'realized', headerName: 'Gerç. K/Z', initialWidth: 100, type: 'numeric', cellClass: plClass, valueFormatter: fmt(0) },
      { field: 'target', headerName: 'Parti hedefi', headerTooltip: 'Süren partide ulaşılacak adet', initialWidth: 90, type: 'numeric', cellClass: 'num st-work', valueFormatter: fmt(0) },
      { field: 'shares', headerName: 'Endeks payı', initialFlex: 1, minWidth: 100, type: 'numeric', cellClass: 'num muted', valueFormatter: fmt(0) },
    ],
    [],
  )

  return (
    <>
      <div className="idx-detail-head">
        <b>{row.name}</b>
        <span className={statusClass(row.status)}>{STATUS_TEXT[row.status] ?? row.status}</span>
        {running ? (
          <button className="sp-btn" onClick={() => void send('pause', 'Durdurma gönderildi')}>
            Durdur
          </button>
        ) : (
          <button className={`sp-btn ${p?.dry_run ? 'primary' : 'buy'}`} disabled={!p} onClick={() => void start()}>
            Başlat{p?.dry_run ? ' (dry-run)' : ''}
          </button>
        )}
        <button className="sp-btn" onClick={onEdit}>
          Düzenle
        </button>
        <button className="sp-btn danger-outline" disabled={busy} title={busy ? 'Açık pozisyon veya süren parti varken kaldırılamaz' : ''} onClick={() => void cancel()}>
          Kaldır
        </button>
        <div style={{ flex: 1 }} />
        <div className="tabs">
          <button className={`tab ${tab === 'positions' ? 'on' : ''}`} onClick={() => setTab('positions')}>
            Pozisyonlar
          </button>
          <button className={`tab ${tab === 'executions' ? 'on' : ''}`} onClick={() => setTab('executions')}>
            Gerçekleşmeler
          </button>
        </div>
      </div>
      {r && (
        <div className="idx-kv num">
          <span>
            Endeks <b>{fmtNumber(r.index_bid, 2)}</b> / <b>{fmtNumber(r.index_ask, 2)}</b>
          </span>
          <span>
            Vadeli <b>{fmtNumber(r.fut_bid, 2)}</b> / <b>{fmtNumber(r.fut_ask, 2)}</b>
            {!r.fut_continuous && <span className="sp-badge warn">seans dışı</span>}
          </span>
          <span>
            Sepet maliyeti <b>{fmtNumber(r.basket_cost, 0)}</b>
          </span>
          <span>
            Partiler <b>{r.batches_open}</b> açılış / <b>{r.batches_close}</b> kapanış
          </span>
          {r.inflight > 0 && <span className="st-work">{r.inflight} emir yolda</span>}
          <span className="muted" title="Engine raporunun zamanı">
            {r.updated ? new Date(r.updated).toLocaleTimeString('tr-TR') : ''}
          </span>
        </div>
      )}
      <div className="idx-detail-grid">
        {tab === 'positions' ? (
          <AgGridReact<PosRow>
            theme={gridTheme}
            rowData={posRows}
            columnDefs={posCols}
            defaultColDef={{ resizable: true, sortable: true }}
            getRowId={(q) => q.data.key}
            animateRows={false}
            overlayNoRowsTemplate='<span class="muted">Rapor yok</span>'
          />
        ) : (
          <Executions accountId={accountId} botId={row.id} report={r} />
        )}
      </div>
    </>
  )
}

function Executions({ accountId, botId, report }: { accountId: number; botId: number; report: IdxReport | null }) {
  const [rows, setRows] = useState<BotExecution[]>([])
  const [error, setError] = useState<string | null>(null)
  const [loading, setLoading] = useState(true)

  // Pozisyon değiştikçe (yeni dolum) yeniden çek; DB'ye yazılması için kısa gecikme
  const sig = report ? `${report.fut.qty}|${report.stocks.reduce((a, s) => a + Math.abs(s.qty) + s.realized, 0)}` : ''
  useEffect(() => {
    let alive = true
    const t = setTimeout(
      () => {
        http
          .get<BotExecution[]>(`/api/accounts/${accountId}/bots/${botId}/executions`)
          .then((list) => alive && (setRows(list), setError(null)))
          .catch((e) => alive && setError((e as Error).message))
          .finally(() => alive && setLoading(false))
      },
      sig ? 800 : 0,
    )
    return () => {
      alive = false
      clearTimeout(t)
    }
  }, [accountId, botId, sig])

  const cols = useMemo<ColDef<BotExecution>[]>(
    () => [
      { field: 'time', headerName: 'Zaman', initialWidth: 150, cellClass: 'num muted', valueFormatter: (p) => (p.value ? new Date(p.value).toLocaleString('tr-TR') : ''), initialSort: 'desc' },
      { field: 'symbol', headerName: 'Sembol', initialWidth: 120, cellClass: 'num' },
      { field: 'side', headerName: 'Yön', initialWidth: 60, cellClass: (p) => (p.value === 'B' ? 'cell-buy' : 'cell-sell'), valueFormatter: (p) => (p.value === 'B' ? 'Alış' : p.value === 'S' ? 'Satış' : p.value ?? '') },
      { field: 'qty', headerName: 'Adet', initialWidth: 80, type: 'numeric', cellClass: 'num', valueFormatter: fmt(0) },
      { field: 'price', headerName: 'Fiyat', initialWidth: 90, type: 'numeric', cellClass: 'num', valueFormatter: fmt(3) },
      { colId: 'amount', headerName: 'Tutar', initialWidth: 110, type: 'numeric', cellClass: 'num muted', valueGetter: (p) => (p.data && p.data.market !== 'V' ? p.data.qty * p.data.price : null), valueFormatter: fmt(0) },
      { field: 'orderToken', headerName: 'Emir', initialFlex: 1, minWidth: 120, cellClass: 'num muted' },
    ],
    [],
  )

  if (error) return <div className="placeholder down">Gerçekleşmeler alınamadı: {error}</div>
  return (
    <AgGridReact<BotExecution>
      theme={gridTheme}
      rowData={rows}
      columnDefs={cols}
      defaultColDef={{ resizable: true, sortable: true }}
      getRowId={(p) => String(p.data.id)}
      animateRows={false}
      overlayNoRowsTemplate={loading ? 'Yükleniyor…' : report?.dry_run ? '<span class="muted">Dry-run: gerçek dolum yok</span>' : '<span class="muted">Gerçekleşme yok</span>'}
    />
  )
}

// ======================================================================
//  Yeni bot / düzenle + hesaplayıcı
// ======================================================================

type NumField = Exclude<{ [K in keyof IdxParams]: IdxParams[K] extends number ? K : never }[keyof IdxParams], undefined>

function BotDialog({
  accountId,
  edit,
  indexValues,
  onClose,
}: {
  accountId: number
  edit: BotRow | null
  indexValues: Record<string, IndexValue>
  onClose: (selectId: number | null) => void
}) {
  const symbols = useMarket((s) => s.symbols)
  const [name, setName] = useState(edit?.name ?? '')
  const [p, setP] = useState<IdxParams>(edit?.params ?? DEFAULT_IDX_PARAMS)
  // Sayı alanları metin olarak düzenlenir (ara değerler: "-", "1." vb.)
  const [text, setText] = useState<Partial<Record<NumField, string>>>({})
  const [startNow, setStartNow] = useState(false)
  const [error, setError] = useState<string | null>(null)
  const [busy, setBusy] = useState(false)
  const locked = idxHasPosition(edit?.report ?? null) // engine vadeli/endeks/dry-run/çarpan değişikliğini reddeder

  // Vadeli seçenekleri: F_<endeks> ile başlayan, vadesi geçmemiş kontratlar
  const futures = useMemo(() => {
    const today = new Date()
    today.setHours(0, 0, 0, 0)
    const prefix = `F_${p.index.trim().toUpperCase()}`
    return [...symbols.values()]
      .filter((s) => s.code.startsWith(prefix) && !s.code.includes('-') && new Date(s.expireDate) >= today)
      .sort((a, b) => a.expireDate.localeCompare(b.expireDate))
  }, [symbols, p.index])
  const fut: SymbolInfo | undefined = futures.find((s) => s.code === p.future)

  // Yeni botta ilk vadeyi seç, çarpanı kontrattan al
  useEffect(() => {
    if (edit || p.future || !futures.length) return
    const f = futures[0]
    setP((o) => ({ ...o, future: f.code, multiplier: f.contractSize > 0 ? f.contractSize : o.multiplier }))
    if (!name) setName(`${f.code} arb`)
  }, [edit, futures, p.future, name])

  const setNum = (k: NumField, v: string) => {
    setText((t) => ({ ...t, [k]: v }))
    const n = parseFormNumber(v)
    setP((o) => ({ ...o, [k]: n }))
  }
  // Odak dışındayken binlik ayırıcılı gösterilir (1,234.50), yazarken girilen metin korunur (C7)
  const numInput = (k: NumField, label: string, opts: { disabled?: boolean } = {}) => (
    <label title={FIELD_HELP[k]} className="idx-field">
      {label}
      <input
        className="sp-input num"
        inputMode="decimal"
        disabled={opts.disabled}
        title={FIELD_HELP[k]}
        value={text[k] ?? (Number.isFinite(p[k]) ? fmtForm(p[k]) : '')}
        onChange={(e) => setNum(k, e.target.value)}
        onBlur={() => setText((t) => ({ ...t, [k]: undefined }))}
      />
    </label>
  )

  const submit = async (e: React.FormEvent) => {
    e.preventDefault()
    const err = validateIdxParams(p)
    if (err) return setError(err)
    if (!name.trim()) return setError('Bot adı boş')
    setBusy(true)
    setError(null)
    const status = edit ? 'update' : startNow ? 'start' : 'pause'
    const r = await commands.updateJob(
      { accountId, jobId: edit?.id ?? null, jobType: JOB_TYPE, jobName: name.trim(), status, parameters: JSON.stringify(p) },
      edit ? 'Parametreler gönderildi' : 'Bot oluşturuldu',
    )
    setBusy(false)
    if (r.ok) onClose(edit?.id ?? r.id ?? null)
  }

  return (
    <div className="dialog-backdrop" onMouseDown={() => onClose(null)}>
      <form className="dialog idx-dialog" onMouseDown={(e) => e.stopPropagation()} onKeyDown={(e) => e.key === 'Escape' && onClose(null)} onSubmit={submit}>
        <h3>{edit ? `Botu düzenle — ${edit.name}` : 'Yeni endeks arbitraj botu'}</h3>
        <div className="idx-dialog-body">
          <div className="form-grid idx-form">
            <label className="span2 idx-field" title={FIELD_HELP.name}>
              Bot adı
              <input className="sp-input" value={name} disabled={!!edit} title={edit ? 'Bot adı sonradan değiştirilemez' : ''} onChange={(e) => setName(e.target.value)} autoFocus />
            </label>
            <label className="idx-field" title={FIELD_HELP.index}>
              Endeks
              <input
                className="sp-input"
                disabled={locked}
                value={p.index}
                onChange={(e) => setP((o) => ({ ...o, index: e.target.value.toUpperCase(), future: '' }))}
              />
            </label>
            <label className="idx-field" title={FIELD_HELP.future}>
              Vadeli
              <select
                className="sp-input"
                disabled={locked}
                value={p.future}
                onChange={(e) => {
                  const f = futures.find((s) => s.code === e.target.value)
                  setP((o) => ({ ...o, future: e.target.value, multiplier: f && f.contractSize > 0 ? f.contractSize : o.multiplier }))
                  setText((t) => ({ ...t, multiplier: undefined }))
                }}
              >
                {!fut && <option value={p.future}>{p.future || '— seçin —'}</option>}
                {futures.map((s) => (
                  <option key={s.orderbookId} value={s.code}>
                    {s.code} ({new Date(s.expireDate).toLocaleDateString('tr-TR')})
                  </option>
                ))}
              </select>
            </label>
            {numInput('open_basis', 'Açılış bazı (puan)')}
            {numInput('close_basis', 'Kapanış bazı (puan)')}
            {numInput('max_contracts', 'Maks. kontrat')}
            {numInput('batch_contracts', 'Parti (kontrat)')}
            {numInput('ticks', 'Fiyat kademesi (±)')}
            {numInput('multiplier', 'Kontrat çarpanı', { disabled: locked })}
            {numInput('close_only_days', 'Close-only (iş günü)')}
            {numInput('max_retries', 'Yeniden deneme turu')}
            {numInput('retry_delay_ms', 'Tur arası (ms)')}
            {numInput('batch_interval_ms', 'Partiler arası (ms)')}
            <label className="idx-check idx-field" title={FIELD_HELP.close_only}>
              <input type="checkbox" checked={p.close_only} onChange={(e) => setP((o) => ({ ...o, close_only: e.target.checked }))} />
              Yalnızca kapanış (yeni pozisyon açma)
            </label>
            <label className="idx-check idx-field" title={locked ? 'Pozisyon varken değiştirilemez' : FIELD_HELP.dry_run}>
              <input type="checkbox" disabled={locked} checked={p.dry_run} onChange={(e) => setP((o) => ({ ...o, dry_run: e.target.checked }))} />
              Dry-run (emir gönderme, simüle et)
            </label>
            {!edit && (
              <label className="idx-check span2 idx-field" title={FIELD_HELP.start_now}>
                <input type="checkbox" checked={startNow} onChange={(e) => setStartNow(e.target.checked)} />
                Oluşturunca başlat{!p.dry_run && startNow ? ' — gerçek emir gönderilecek' : ''}
              </label>
            )}
            {locked && <div className="muted span2">Pozisyon/süren parti var: endeks, vadeli, çarpan ve dry-run değiştirilemez.</div>}
          </div>
          <Calculator
            params={p}
            future={fut}
            indexValue={indexValues[p.index]}
            onUseContracts={(c) => {
              setP((o) => ({ ...o, max_contracts: c, batch_contracts: Math.min(o.batch_contracts || 1, c) }))
              setText((t) => ({ ...t, max_contracts: undefined, batch_contracts: undefined }))
            }}
          />
        </div>
        <div className="login-error">{error}</div>
        <div className="dialog-actions">
          <button type="button" className="sp-btn ghost" onClick={() => onClose(null)}>
            Vazgeç
          </button>
          <button type="submit" className="sp-btn primary" disabled={busy}>
            {edit ? 'Kaydet' : 'Oluştur'}
          </button>
        </div>
      </form>
    </div>
  )
}

function Calculator({
  params,
  future,
  indexValue,
  onUseContracts,
}: {
  params: IdxParams
  future: SymbolInfo | undefined
  indexValue: IndexValue | undefined
  onUseContracts: (c: number) => void
}) {
  const [mode, setMode] = useState<'amount' | 'contracts'>('amount')
  const [input, setInput] = useState('1,000,000')
  const [comp, setComp] = useState<IndexComponents | null>(null)
  const [compErr, setCompErr] = useState<string | null>(null)
  const q = useBestQuote(future?.orderbookId)
  const reqRef = useRef(0)

  useEffect(() => {
    const name = params.index.trim()
    const req = ++reqRef.current
    setComp(null)
    setCompErr(null)
    if (!name) return
    const t = setTimeout(() => {
      http
        .get<IndexComponents>(`/api/market/indices/${encodeURIComponent(name)}/components`)
        .then((c) => req === reqRef.current && setComp(c))
        .catch((e) => req === reqRef.current && setCompErr((e as Error).message))
    }, 300)
    return () => clearTimeout(t)
  }, [params.index])

  const mult = Number.isFinite(params.multiplier) && params.multiplier > 0 ? params.multiplier : 10
  const divisor = comp?.divisor ?? 0
  const iAsk = indexValue?.valid ? indexValue.ask : 0
  const iBid = indexValue?.valid ? indexValue.bid : 0
  const n = Number(input.replace(/[ ,]/g, ''))
  const contracts = !Number.isFinite(n) || n <= 0 ? 0 : mode === 'amount' ? contractsForAmount(n, iAsk, mult) : Math.floor(n)

  const lines = useMemo(
    () =>
      (comp?.stocks ?? []).map((s) => ({
        code: s.code,
        shares: s.shares,
        qty: basketQty(s.shares, contracts, mult, divisor),
        exact: basketQtyExact(s.shares, contracts, mult, divisor),
      })),
    [comp, contracts, mult, divisor],
  )
  // Yuvarlama sapması: adetler endeksteki ağırlığı tam karşılamıyor (puan cinsinden, endeks fiyatlarıyla yaklaşık)
  const roundingPct = useMemo(() => {
    const ex = lines.reduce((a, l) => a + l.exact, 0)
    const dev = lines.reduce((a, l) => a + Math.abs(l.qty - l.exact), 0)
    return ex > 0 ? (dev / ex) * 100 : 0
  }, [lines])

  const basisOpen = q && q.bid > 0 && iAsk > 0 ? q.bid - iAsk : null
  const basisClose = q && q.ask > 0 && iBid > 0 ? q.ask - iBid : null

  return (
    <div className="idx-calc">
      <div className="idx-calc-head">
        <span className="panel-title">Hesaplayıcı</span>
        <div className="tabs">
          <button type="button" className={`tab ${mode === 'amount' ? 'on' : ''}`} onClick={() => setMode('amount')}>
            Tutar
          </button>
          <button type="button" className={`tab ${mode === 'contracts' ? 'on' : ''}`} onClick={() => setMode('contracts')}>
            Kontrat
          </button>
        </div>
      </div>
      <div className="idx-calc-input">
        <input
          className="sp-input num"
          inputMode="decimal"
          value={input}
          onChange={(e) => setInput(e.target.value)}
          onBlur={() => {
            const v = Number(input.replace(/[ ,]/g, ''))
            if (Number.isFinite(v) && input.trim()) setInput(fmtForm(v))
          }}
          title={mode === 'amount' ? 'Yatırılacak tutar (₺): kaç kontrat açılabileceği hesaplanır' : 'Kontrat sayısı: gereken hisse adetleri hesaplanır'}
        />
        <span className="muted">{mode === 'amount' ? '₺' : 'kontrat'}</span>
        <button type="button" className="sp-btn" disabled={contracts <= 0} onClick={() => onUseContracts(contracts)} title="Maks. kontrat alanına aktar">
          Maks. kontrata aktar
        </button>
      </div>
      <div className="idx-kv num">
        <span>
          Kontrat <b>{contracts}</b>
        </span>
        <span title="Kontrat × çarpan × endeks ask">
          Tahmini sepet <b>{iAsk ? fmtNumber(contracts * mult * iAsk, 0) : '—'}</b> ₺
        </span>
        <span title="Yuvarlanan adetlerin tam değerden toplam sapması">Yuvarlama %{fmtNumber(roundingPct, 2)}</span>
      </div>
      <div className="idx-kv num">
        <span>
          Endeks {indexValue ? `${fmtNumber(indexValue.bid, 2)} / ${fmtNumber(indexValue.ask, 2)}` : '—'}
          {indexValue && !indexValue.valid && <span className="sp-badge warn">geçersiz</span>}
          {indexValue && (indexValue.missingBid > 0 || indexValue.missingAsk > 0) && (
            <span className="sp-badge warn" title="Bazı hisselerde kotasyon yok; değer gerçekleşebilir değil">eksik kotasyon</span>
          )}
        </span>
        <span>Vadeli {q && (q.bid || q.ask) ? `${fmtNumber(q.bid, 2)} / ${fmtNumber(q.ask, 2)}` : '—'}</span>
      </div>
      <div className="idx-kv num">
        <span title="Vadeli bid − endeks ask">
          Açılış bazı <b className={basisOpen != null && basisOpen >= params.open_basis ? 'up' : ''}>{basisOpen == null ? '—' : fmtNumber(basisOpen, 2)}</b>
        </span>
        <span title="Vadeli ask − endeks bid">
          Kapanış bazı <b className={basisClose != null && basisClose <= params.close_basis ? 'up' : ''}>{basisClose == null ? '—' : fmtNumber(basisClose, 2)}</b>
        </span>
      </div>
      <div className="idx-calc-table">
        {compErr ? (
          <div className="placeholder down">Bileşenler alınamadı: {compErr}</div>
        ) : !comp ? (
          <div className="placeholder muted">Yükleniyor…</div>
        ) : !divisor ? (
          <div className="placeholder warn">{comp.name} için divisor tanımlı değil</div>
        ) : (
          <table>
            <thead>
              <tr>
                <th>Hisse</th>
                <th>Pay adedi</th>
                <th>Adet</th>
                <th>Tam değer</th>
              </tr>
            </thead>
            <tbody>
              {lines.map((l) => (
                <tr key={l.code}>
                  <td>{l.code}</td>
                  <td className="muted">{fmtNumber(l.shares, 0)}</td>
                  <td>
                    <b>{fmtNumber(l.qty, 0)}</b>
                  </td>
                  <td className="muted">{fmtNumber(l.exact, 2)}</td>
                </tr>
              ))}
            </tbody>
          </table>
        )}
      </div>
    </div>
  )
}
