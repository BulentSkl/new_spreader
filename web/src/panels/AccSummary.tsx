import { fmtNumber } from '../utils/format'
import { useSelectedAccountData } from '../stores/account'
import { useSession } from '../stores/session'
import { commands } from '../api/commands'
import { notify } from '../stores/notify'
import type { Margin } from '../api/types'

/** Hesap özeti (eski ucAccSummary): SPOT T / T+1 / T+2 / gün içi net, VİOP kullanılabilir teminat. */

const tl = (v: number | undefined) =>
  v == null || !Number.isFinite(v) ? '—' : `${fmtNumber(v, 0)} ₺`

export function AccSummary() {
  const [accountId, data] = useSelectedAccountData()
  const accounts = useSession((s) => s.me?.accounts ?? [])
  const name = accounts.find((a) => a.accountId === accountId)?.accountName ?? '—'
  const spot: Margin | undefined = data.margins.get('SPOT')
  const viop: Margin | undefined = data.margins.get('VIOP')
  const updated = spot?.updateTime ? new Date(spot.updateTime).toLocaleTimeString('tr-TR', { hour: '2-digit', minute: '2-digit' }) : '—'

  const relogin = async () => {
    if (accountId == null) return
    const r = await commands.brokerLogin(accountId)
    if (r.ok) notify('success', 'Aracı kurum bağlantısı yeniden başlatıldı')
    else notify('error', 'Bağlantı başlatılamadı', r.error ?? '')
  }

  return (
    <div className="panel acc-summary">
      <div className="panel-toolbar">
        <span className="panel-title">{name}</span>
        <span className={`api-dot ${spot?.apiConnected ? 'on' : ''}`} title={spot?.apiConnected ? 'Aracı kurum API bağlı' : 'Aracı kurum API bağlı değil'} />
        <div style={{ flex: 1 }} />
        <span className="panel-sub num">{updated}</span>
        {!spot?.apiConnected && accountId != null && (
          <button className="sp-btn ghost" onClick={() => void relogin()}>
            Bağlan
          </button>
        )}
      </div>
      <div className="panel-body kpis">
        <Kpi label="T" value={tl(spot?.available)} />
        <Kpi label="T+1" value={tl(spot?.t1Cash)} />
        <Kpi label="T+2" value={tl(spot?.t2Cash)} />
        <Kpi label="Gün içi net" value={tl(spot?.intradayNet)} tone={spot ? (spot.intradayNet >= 0 ? 'up' : 'down') : undefined} />
        <Kpi label="VİOP" value={tl(viop?.available)} />
      </div>
    </div>
  )
}

function Kpi({ label, value, tone }: { label: string; value: string; tone?: 'up' | 'down' }) {
  return (
    <div className="kpi">
      <div className="kpi-label">{label}</div>
      <div className={`kpi-value num ${tone ?? ''}`}>{value}</div>
    </div>
  )
}

/** Üst bardaki satır içi hesap özeti: "T 1.234  T+1 5.678 …" (seçili hesap). */
export function TopBarAccSummary() {
  const [accountId, data] = useSelectedAccountData()
  if (accountId == null) return null
  const spot: Margin | undefined = data.margins.get('SPOT')
  const viop: Margin | undefined = data.margins.get('VIOP')
  const num = (v: number | undefined) => (v == null || !Number.isFinite(v) ? '—' : fmtNumber(v, 0))
  const items: [string, number | undefined, string?][] = [
    ['T', spot?.available],
    ['T+1', spot?.t1Cash],
    ['T+2', spot?.t2Cash],
    ['Gün içi', spot?.intradayNet, spot ? (spot.intradayNet >= 0 ? 'up' : 'down') : undefined],
    ['VİOP', viop?.available],
  ]
  return (
    <div className="tb-acc" title={spot?.apiConnected ? 'Aracı kurum API bağlı' : 'Aracı kurum API bağlı değil'}>
      <span className={`api-dot ${spot?.apiConnected ? 'on' : ''}`} />
      {items.map(([label, v, tone]) => (
        <span key={label} className="tb-acc-item">
          <span className="tb-acc-label">{label}</span>
          <span className={`num ${tone ?? ''}`}>{num(v)}</span>
        </span>
      ))}
    </div>
  )
}
