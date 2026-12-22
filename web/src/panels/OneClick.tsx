import { useEffect, useMemo, useState } from 'react'
import type { IDockviewPanelProps } from 'dockview-react'
import { useAccounts } from '../stores/account'
import { useBots } from '../stores/bots'
import { useMarket } from '../stores/market'
import { useLadderSettings } from '../stores/ladderSettings'
import { notify } from '../stores/notify'
import { commands } from '../api/commands'
import { onServerEvent } from '../api/hub'
import { NumSpin } from '../components/NumSpin'
import { SymbolPicker, isViop } from '../components/SymbolPicker'
import { TickChart, type TickLevel } from '../components/TickChart'
import { useBestQuote } from '../utils/useBestQuote'
import { fmtNumber } from '../utils/format'
import type { BotJob } from '../api/types'

/**
 * One-click trading (OCT): VİOP kontratında tek tıkla giriş + engine'de TP/SL bracket'i.
 * Her tıklama engine'de ayrı bir OCT botu açar (spread_engine/bots/OctBot.*).
 *  - Buy Limit: en iyi alıştan alış, Buy Market: en iyi satıştan alış; Sell tersi.
 *  - TP: ortalama ± TP kademe; SL: fiyat ortalamanın SL kademe aleyhine gelirse çıkış karşı fiyata çekilir.
 *  - Emirler onaysız gider; kilit (varsayılan kapalı/kilitli) yanlış tıklamayı önler.
 */

const JOB_TYPE = 'OCT'

type ModeFilter = 'all' | 'live' | 'dry'

/** Endeks tetiği desteklenen kontratlar → sentetik endeks (indices.indice_name). Takvim spread'leri (F_XU030M2-M1) hariç. */
const TRIGGER_INDEX: [pattern: RegExp, index: string][] = [[/^F_XU030\d{4}$/, 'XU030']]
const triggerIndexFor = (code: string) => TRIGGER_INDEX.find(([re]) => re.test(code))?.[1]

interface OneClickParams {
  symbol?: string
  qty?: number
  tp?: number
  sl?: number
  /** Bekleyen giriş, fiyat bu kadar kademe uzaklaşınca iptal (0: kapalı) */
  cancelTicks?: number
  /** Endeks tetiği: vadeli kademe cinsinden hareket ve pencere (ms) */
  trigTicks?: number
  trigWindow?: number
  /** Liste: yalnızca bu kontrat (varsayılan) ya da tüm kontratlar */
  allSymbols?: boolean
  /** Gönderim modu: true = canlı (borsaya gider), aksi halde dry-run (engine simüle eder) */
  live?: boolean
  /** Liste filtresi */
  modeFilter?: ModeFilter
}

interface OctOrder {
  live: boolean
  buy: boolean
  qty: number
  leaves: number
  filled: number
  px: number | null
  pending: boolean
}

/** OctBot::ReportLocked */
interface OctReport {
  reason?: string
  dry_run?: boolean
  halted?: boolean
  symbol?: string
  continuous?: boolean
  bid?: number | null
  ask?: number | null
  phase?: string
  tp?: number | null
  sl?: number | null
  entry?: OctOrder | null
  exit?: OctOrder | null
  exit_failures?: number
  realized_pnl?: number
  unrealized_pnl?: number | null
  pos?: number
  avg?: number | null
  /** Giriş / çıkış gerçekleşmelerinin ortalama fiyatı */
  entry_avg?: number | null
  exit_avg?: number | null
  trigger?: OctTrigger
  updated?: number
}

interface OctTrigger {
  index: string
  ticks: number
  window_ms: number
  armed: boolean
  fired: boolean
  threshold: number
  idx_bid: number | null
  idx_ask: number | null
  idx_valid: boolean
  max_up_ticks: number
  max_down_ticks: number
  fired_move: number | null
  fired_idx: number | null
  fired_at: number | null
}

interface OctParams {
  symbol: string
  side: 'B' | 'S'
  entry: 'limit' | 'market'
  qty: number
  tp_ticks: number
  sl_ticks: number
  cancel_ticks?: number
  dry_run: boolean
  trigger_index?: string
  trigger_ticks?: number
  trigger_window_ms?: number
}

const PHASE_LABEL: Record<string, string> = {
  new: 'Yeni',
  armed: 'Tetik bekliyor',
  entry: 'Giriş bekliyor',
  protect: 'TP bekliyor',
  stopping: 'Stop',
  closing: 'Kapatılıyor',
  done: 'Bitti',
  canceled: 'İptal',
  halted: 'Takipsiz (restart)',
}

function parse<T>(s: string | null | undefined): T | null {
  try {
    return s ? (JSON.parse(s) as T) : null
  } catch {
    return null
  }
}

// ---- Bildirimler: SL tetiklenince / bracket hatayla bitince (panel sayısından bağımsız, bir kez)
const lastPhase = new Map<number, string>()
let toastsBound = false
function bindToasts() {
  if (toastsBound) return
  toastsBound = true
  onServerEvent('job', (j) => {
    if (j.jobType !== JOB_TYPE) return
    const r = parse<OctReport>(j.report)
    const p = parse<OctParams>(j.parameters)
    const phase = r?.phase ?? ''
    const prev = lastPhase.get(j.jobID)
    if (phase === prev) return
    lastPhase.set(j.jobID, phase)
    const name = p ? `${p.symbol} ${p.side === 'B' ? 'AL' : 'SAT'} ${p.qty}` : `#${j.jobID}`
    if (prev === 'armed' && phase !== 'armed' && r?.trigger?.fired) {
      const t = r.trigger
      notify(
        'info',
        `Endeks tetiklendi: ${p?.symbol ?? ''} ${p?.side === 'B' ? 'AL' : 'SAT'} ${p?.qty ?? ''}`,
        `${t.index} ${fmtNumber(t.fired_move ?? 0, 2)} puan / ${t.window_ms} ms (eşik ${fmtNumber(t.threshold, 2)})`,
      )
    } else if (phase === 'stopping') notify('warning', `SL tetiklendi: ${name}`, r?.reason)
    else if (j.status === 'canceled' && r?.reason?.startsWith('Giriş iptal:')) notify('info', `Giriş iptal edildi: ${name}`, r.reason)
    else if (j.status === 'canceled' && r?.reason && !/^Kullanıcı/.test(r.reason)) notify('error', `Tıklama iptal: ${name}`, r.reason)
    else if (phase === 'done' && prev && prev !== 'done') {
      const pnl = r?.realized_pnl ?? 0
      notify(pnl >= 0 ? 'success' : 'info', `Tıklama kapandı: ${name}`, `K/Z ${fmtNumber(pnl, 0)} ₺${r?.reason ? ` — ${r.reason}` : ''}`)
    }
  })
}

const startOfToday = () => {
  const d = new Date()
  d.setHours(0, 0, 0, 0)
  return d.getTime()
}

export function OneClick({ api, params }: IDockviewPanelProps<OneClickParams>) {
  const accountId = useAccounts((s) => s.selectedId)
  const symbols = useMarket((s) => s.symbols)
  const settings = useLadderSettings()
  const bots = useBots((s) => (accountId != null ? s.byAccount[accountId] : undefined))
  const loadBots = useBots((s) => s.load)

  const [code, setCode] = useState(params.symbol ?? '')
  const [qty, setQty] = useState<number | null>(params.qty ?? 1)
  const [tp, setTp] = useState<number | null>(params.tp ?? 5)
  const [sl, setSl] = useState<number | null>(params.sl ?? 5)
  const [cancelTicks, setCancelTicks] = useState<number | null>(params.cancelTicks ?? 0)
  const [trigTicks, setTrigTicks] = useState<number | null>(params.trigTicks ?? 2)
  const [trigWindow, setTrigWindow] = useState<number | null>(params.trigWindow ?? 50)
  const [allSymbols, setAllSymbols] = useState(!!params.allSymbols)
  const [live, setLive] = useState(!!params.live)
  const [modeFilter, setModeFilter] = useState<ModeFilter>(params.modeFilter ?? 'all')
  // Her açılışta kilitli başlar
  const [locked, setLocked] = useState(true)
  const [sending, setSending] = useState(false)

  const persist = (p: Partial<OneClickParams>) => api.updateParameters({ ...api.getParameters(), ...p })

  useEffect(() => void settings.load(), [settings])
  useEffect(() => bindToasts(), [])
  useEffect(() => {
    if (accountId != null && !bots) void loadBots(accountId)
  }, [accountId, bots, loadBots])

  const sym = useMemo(() => [...symbols.values()].find((s) => s.code === code), [symbols, code])
  const quote = useBestQuote(sym?.orderbookId)
  const digits = sym ? Math.max(0, Math.round(Math.log10(sym.priceMultiplier || 100))) : 2
  const fmtPx = (v: number | null | undefined) => (v ? fmtNumber(v, digits) : '—')

  const chooseSymbol = (c: string) => {
    setCode(c)
    persist({ symbol: c })
    settings.touchRecent(c)
  }

  const valid = !!sym && isViop(sym) && accountId != null && (qty ?? 0) > 0 && (tp ?? 0) > 0 && (sl ?? 0) > 0
  const canTrade = valid && !locked && !sending

  const send = async (side: 'B' | 'S', entry: 'limit' | 'market') => {
    if (!canTrade || !sym || accountId == null) return
    const px = entry === 'limit' ? (side === 'B' ? quote?.bid : quote?.ask) : side === 'B' ? quote?.ask : quote?.bid
    if (!px) {
      notify('error', 'Fiyat yok', `${sym.code} için ${entry === 'limit' ? 'kendi tarafında' : 'karşı tarafta'} fiyat yok`)
      return
    }
    const p: OctParams = { symbol: sym.code, side, entry, qty: qty!, tp_ticks: tp!, sl_ticks: sl!, cancel_ticks: cancelTicks ?? 0, dry_run: !live }
    setSending(true)
    try {
      await commands.updateJob({
        accountId,
        jobId: null,
        jobType: JOB_TYPE,
        jobName: `${sym.code} ${side === 'B' ? 'AL' : 'SAT'} ${entry === 'limit' ? 'L' : 'M'} ${qty}${live ? '' : ' [dry]'}`,
        status: 'start',
        parameters: JSON.stringify(p),
      })
    } finally {
      setSending(false)
    }
  }

  const todayRows = useMemo(() => {
    const today = startOfToday()
    return [...(bots?.values() ?? [])]
      .filter((j) => j.jobType === JOB_TYPE)
      .map((j) => ({ job: j, r: parse<OctReport>(j.report), p: parse<OctParams>(j.parameters) }))
      .filter(({ job, r, p }) => {
        if (!allSymbols && p?.symbol !== code) return false
        const dry = r?.dry_run ?? p?.dry_run ?? true
        if (modeFilter === 'live' && dry) return false
        if (modeFilter === 'dry' && !dry) return false
        const finished = job.status === 'done' || job.status === 'canceled'
        return !finished || (r?.updated ?? 0) >= today
      })
      .sort((a, b) => b.job.jobID - a.job.jobID)
  }, [bots, allSymbols, code, modeFilter])
  // Liste en yeni 100 satırı gösterir; günlük toplam hepsinden
  const rows = useMemo(() => todayRows.slice(0, 100), [todayRows])

  // Endeks tetiği (yalnızca desteklenen kontratlarda): tek seferlik, Market giriş, yön harekete göre
  const trigIndex = sym ? triggerIndexFor(sym.code) : undefined
  const canArm = canTrade && !!trigIndex && (trigTicks ?? 0) > 0 && (trigWindow ?? 0) > 0
  const arm = async () => {
    if (!canArm || !sym || accountId == null) return
    const p: OctParams = {
      symbol: sym.code,
      side: 'B', // tetikte harekete göre belirlenir
      entry: 'market',
      qty: qty!,
      tp_ticks: tp!,
      sl_ticks: sl!,
      cancel_ticks: cancelTicks ?? 0,
      dry_run: !live,
      trigger_index: trigIndex,
      trigger_ticks: trigTicks!,
      trigger_window_ms: trigWindow!,
    }
    setSending(true)
    try {
      await commands.updateJob({
        accountId,
        jobId: null,
        jobType: JOB_TYPE,
        jobName: `${sym.code} ⚡ ${qty}${live ? '' : ' [dry]'}`,
        status: 'start',
        parameters: JSON.stringify(p),
      })
    } finally {
      setSending(false)
    }
  }

  // Grafikte bu kontrattaki aktif tıklamaların ort./TP/SL çizgileri
  const levels = useMemo(() => {
    const out: TickLevel[] = []
    for (const j of bots?.values() ?? []) {
      if (j.jobType !== JOB_TYPE || (j.status !== 'running' && j.status !== 'paused')) continue
      const r = parse<OctReport>(j.report)
      if ((r?.symbol ?? parse<OctParams>(j.parameters)?.symbol) !== code || !r?.pos) continue
      if (r.avg) out.push({ price: r.avg, kind: 'avg' })
      if (r.tp) out.push({ price: r.tp, kind: 'tp' })
      if (r.sl) out.push({ price: r.sl, kind: 'sl' })
    }
    return out
  }, [bots, code])

  // Dip toplam: listelenen bracket'lerin gerçekleşen + açık K/Z'si
  const totals = useMemo(() => {
    let realized = 0
    let unrealized = 0
    let open = 0
    for (const { r } of todayRows) {
      realized += r?.realized_pnl ?? 0
      unrealized += r?.unrealized_pnl ?? 0
      open += r?.pos ?? 0
    }
    return { realized, unrealized, total: realized + unrealized, open, count: todayRows.length }
  }, [todayRows])

  const toggleMode = () => {
    const next = !live
    if (next && !confirm('CANLI moda geçilsin mi?\nBu panelden gönderilen emirler borsaya gidecek.')) return
    setLive(next)
    persist({ live: next })
  }

  const act = (j: BotJob, status: 'cancel' | 'realign') =>
    accountId != null &&
    commands.updateJob({
      accountId,
      jobId: j.jobID,
      jobType: JOB_TYPE,
      jobName: j.jobName ?? '',
      status,
      parameters: j.parameters ?? '{}',
    })

  const btn = (side: 'B' | 'S', entry: 'limit' | 'market') => {
    const px = entry === 'limit' ? (side === 'B' ? quote?.bid : quote?.ask) : side === 'B' ? quote?.ask : quote?.bid
    return (
      <button
        className={`oc-btn ${side === 'B' ? 'buy' : 'sell'}`}
        disabled={!canTrade || !px}
        onClick={() => void send(side, entry)}
        title={
          entry === 'limit'
            ? `${side === 'B' ? 'En iyi alış' : 'En iyi satış'} fiyatından ${side === 'B' ? 'alış' : 'satış'}`
            : `${side === 'B' ? 'En iyi satış' : 'En iyi alış'} fiyatından (karşı taraf) ${side === 'B' ? 'alış' : 'satış'}`
        }
      >
        <span className="oc-btn-label">
          {side === 'B' ? 'Buy' : 'Sell'} {entry === 'limit' ? 'Limit' : 'Market'}
        </span>
        <span className="oc-btn-px num">{fmtPx(px)}</span>
      </button>
    )
  }

  return (
    <div className={`panel oneclick ${locked ? 'locked' : 'unlocked'} ${live ? 'live' : 'dry'}`}>
      <div className="panel-toolbar">
        <SymbolPicker value={code} symbols={symbols} recent={settings.recent.filter((c) => c.startsWith('F_'))} onChoose={chooseSymbol} filter={isViop} placeholder="VİOP kontrat…" />
        <button
          className={`sp-btn oc-lock ${locked ? '' : 'danger'}`}
          onClick={() => setLocked((l) => !l)}
          title={locked ? 'Kilitli: butonlar çalışmaz. Açmak için tıklayın.' : 'Açık: emirler onaysız gider. Kilitlemek için tıklayın.'}
        >
          {locked ? '🔒 Kilitli' : '🔓 Açık'}
        </button>
        <button
          className={`sp-btn oc-mode ${live ? 'live' : ''}`}
          onClick={toggleMode}
          title={live ? 'CANLI: emirler borsaya gider. Dry-run için tıklayın.' : 'DRY-RUN: emirler borsaya gitmez, engine dolumları simüle eder. Canlı için tıklayın.'}
        >
          {live ? '● CANLI' : 'DRY-RUN'}
        </button>
        <div style={{ flex: 1 }} />
        {sym && quote && (
          <span className="panel-sub num">
            {fmtPx(quote.bid)} / {fmtPx(quote.ask)}
          </span>
        )}
      </div>

      <div className="oc-body">
        <div className="oc-inputs">
          <label>
            <span>Miktar</span>
            <NumSpin className="sp-input" value={qty} min={1} max={10000} onChange={(v) => (setQty(v), persist({ qty: v ?? undefined }))} title="Kontrat" />
          </label>
          <label>
            <span>TP kademe</span>
            <NumSpin className="sp-input" value={tp} min={1} max={500} onChange={(v) => (setTp(v), persist({ tp: v ?? undefined }))} />
          </label>
          <label>
            <span>SL kademe</span>
            <NumSpin className="sp-input" value={sl} min={1} max={500} onChange={(v) => (setSl(v), persist({ sl: v ?? undefined }))} />
          </label>
          <label title="Bekleyen giriş emri, fiyat giriş fiyatından bu kadar kademe aleyhe uzaklaşınca iptal edilir (alışta yukarı, satışta aşağı). 0: kapalı">
            <span>İptal kademe</span>
            <NumSpin
              className="sp-input"
              value={cancelTicks}
              min={0}
              max={500}
              onChange={(v) => (setCancelTicks(v), persist({ cancelTicks: v ?? 0 }))}
            />
          </label>
        </div>

        {!sym ? (
          <div className="placeholder muted">VİOP kontratı seçin</div>
        ) : (
          <div className="oc-top">
            <div className="oc-btns">
              {btn('B', 'limit')}
              {btn('S', 'limit')}
              {btn('B', 'market')}
              {btn('S', 'market')}
            </div>
            <TickChart quote={quote} resetKey={sym.orderbookId} digits={digits} levels={levels} />
          </div>
        )}

        {sym && trigIndex && (
          <div className="oc-trigger" title={`Sentetik ${trigIndex} endeksi pencere içinde vadelinin seçilen kademesi kadar hareket ederse o yönde Market giriş açılır (yukarı: endeks alış, aşağı: endeks satış). Tek seferlik.`}>
            <span className="oc-trigger-label">⚡ {trigIndex} tetik</span>
            <label>
              <span>Kademe</span>
              <NumSpin className="sp-input" value={trigTicks} min={1} max={100} onChange={(v) => (setTrigTicks(v), persist({ trigTicks: v ?? undefined }))} />
            </label>
            <label>
              <span>Pencere ms</span>
              <NumSpin className="sp-input" value={trigWindow} min={5} max={10000} onChange={(v) => (setTrigWindow(v), persist({ trigWindow: v ?? undefined }))} />
            </label>
            <button className="sp-btn oc-arm" disabled={!canArm} onClick={() => void arm()}>
              Tetik kur
            </button>
          </div>
        )}

        <div className="oc-list-head">
          <span className="panel-sub">Tıklamalar</span>
          <div style={{ flex: 1 }} />
          <select
            className="sp-input oc-filter"
            value={modeFilter}
            onChange={(e) => {
              const v = e.target.value as ModeFilter
              setModeFilter(v)
              persist({ modeFilter: v })
            }}
            title="Listelenen tıklamalar"
          >
            <option value="all">Canlı + Dry</option>
            <option value="live">Canlı</option>
            <option value="dry">Dry-run</option>
          </select>
          <label className="panel-sub" style={{ display: 'flex', gap: 4, alignItems: 'center' }}>
            <input type="checkbox" checked={allSymbols} onChange={(e) => (setAllSymbols(e.target.checked), persist({ allSymbols: e.target.checked }))} />
            Tüm kontratlar
          </label>
        </div>
        <div className="oc-list">
          {rows.length === 0 ? (
            <div className="placeholder muted">Bugün tıklama yok</div>
          ) : (
            <table className="sp-table" style={{ width: '100%' }}>
              <thead>
                <tr>
                  {allSymbols && <th>Kontrat</th>}
                  <th>Yön</th>
                  <th className="num">Miktar</th>
                  <th>Durum</th>
                  <th className="num">Poz.</th>
                  <th className="num" title="Giriş gerçekleşmelerinin ortalaması">Giriş</th>
                  <th className="num" title="Çıkış gerçekleşmelerinin ortalaması">Çıkış</th>
                  <th className="num">TP</th>
                  <th className="num">SL</th>
                  <th className="num">K/Z</th>
                  <th />
                </tr>
              </thead>
              <tbody>
                {rows.map(({ job, r, p }) => {
                  const phase = r?.phase ?? job.status ?? ''
                  const active = job.status === 'running' || job.status === 'paused'
                  const pnl = (r?.realized_pnl ?? 0) + (r?.unrealized_pnl ?? 0)
                  return (
                    <tr key={job.jobID} className={active ? '' : 'muted'} title={r?.reason || undefined}>
                      {allSymbols && <td>{p?.symbol}</td>}
                      {phase === 'armed' ? (
                        <td title={`${r?.trigger?.index} ${r?.trigger?.ticks} kademe / ${r?.trigger?.window_ms} ms`}>⚡ ?</td>
                      ) : (
                        <td className={p?.side === 'B' ? 'cell-buy' : 'cell-sell'}>
                          {r?.trigger?.fired ? '⚡ ' : ''}
                          {p?.side === 'B' ? 'AL' : 'SAT'} {p?.entry === 'market' ? 'M' : 'L'}
                        </td>
                      )}
                      <td className="num">
                        {r?.entry ? `${fmtNumber(r.entry.filled, 0)}/` : ''}
                        {fmtNumber(p?.qty ?? 0, 0)}
                      </td>
                      <td className={phase === 'stopping' || (r?.exit_failures ?? 0) > 0 || phase === 'halted' ? 'down' : ''}>
                        {PHASE_LABEL[phase] ?? phase}
                        {phase === 'armed' && r?.trigger && (
                          <span
                            className="muted"
                            title={`Kurulumdan beri ${r.trigger.window_ms} ms içinde görülen en büyük endeks hareketi (vadeli kademe). Endeks alış/satış: ${fmtNumber(r.trigger.idx_bid ?? 0, 2)} / ${fmtNumber(r.trigger.idx_ask ?? 0, 2)}${r.trigger.idx_valid ? '' : ' (geçersiz/yedek fiyatlı)'}`}
                          >
                            {' '}
                            ↑{fmtNumber(r.trigger.max_up_ticks, 1)} ↓{fmtNumber(r.trigger.max_down_ticks, 1)} / {r.trigger.ticks}
                          </span>
                        )}
                        {r?.dry_run ? <span className="muted"> · dry</span> : null}
                      </td>
                      <td className="num">{r?.pos ? fmtNumber(r.pos, 0) : ''}</td>
                      <td className="num">{fmtPx(r?.entry_avg ?? r?.avg)}</td>
                      <td className="num">{fmtPx(r?.exit_avg)}</td>
                      <td className="num">{fmtPx(r?.tp)}</td>
                      <td className="num">{fmtPx(r?.sl)}</td>
                      <td className={`num ${pnl > 0 ? 'up' : pnl < 0 ? 'down' : ''}`}>{r?.pos || r?.realized_pnl ? fmtNumber(pnl, 0) : ''}</td>
                      <td className="oc-actions">
                        {active && phase === 'entry' && (
                          <button className="mini" disabled={locked} onClick={() => void act(job, 'realign')} title="Bekleyen girişi güncel fiyata çek">
                            Hizala
                          </button>
                        )}
                        {active && (
                          <button
                            className="mini danger"
                            disabled={locked}
                            onClick={() => void act(job, 'cancel')}
                            title={r?.pos ? 'Pozisyonu karşı fiyattan kapat' : 'Bekleyen girişi iptal et'}
                          >
                            {r?.pos ? 'Kapat' : 'İptal'}
                          </button>
                        )}
                      </td>
                    </tr>
                  )
                })}
              </tbody>
              <tfoot>
                <tr className="oc-total">
                  {allSymbols && <td />}
                  <td colSpan={3} title={totals.count > rows.length ? `Listede son ${rows.length} tıklama; toplam bugünkü ${totals.count} tıklamanın` : undefined}>
                    Günlük toplam ({totals.count})
                  </td>
                  <td className="num">{totals.open ? fmtNumber(totals.open, 0) : ''}</td>
                  <td colSpan={4} className="num muted" title="Gerçekleşen / açık pozisyon K/Z">
                    {fmtNumber(totals.realized, 0)} / {fmtNumber(totals.unrealized, 0)}
                  </td>
                  <td className={`num ${totals.total > 0 ? 'up' : totals.total < 0 ? 'down' : ''}`}>{fmtNumber(totals.total, 0)}</td>
                  <td />
                </tr>
              </tfoot>
            </table>
          )}
        </div>
      </div>
    </div>
  )
}
