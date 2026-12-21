import { useEffect, useMemo, useState } from 'react'
import { http } from '../api/http'
import { commands } from '../api/commands'
import type { PairPosition } from '../api/types'
import { fmtNumber } from '../utils/format'

/** Pair'e bağlanmamış gerçekleşme (GET /api/accounts/{id}/pairs/{pairId}/unassigned-executions) */
interface UnassignedExecution {
  id: number
  symbol: string
  market: string
  side: string
  qty: number
  price: number
  timeStamp: string
  orderToken: string
  isFuture: boolean
}

const DAYS = [3, 10, 30] as const

/**
 * "Eksik bacağı tamamla": ladder / elle emirle gerçekleşen ve hiçbir pair'e bağlanmamış işlemleri
 * seçip spread pozisyonuna bağlar. Sembol pozisyonları değişmez (işlem oraya zaten yansımış).
 */
export function AssignLegDialog({ accountId, pos, label, onClose }: { accountId: number; pos: PairPosition; label: string; onClose: () => void }) {
  const [days, setDays] = useState<number>(10)
  const [rows, setRows] = useState<UnassignedExecution[] | null>(null)
  const [error, setError] = useState<string | null>(null)
  const [sel, setSel] = useState<Set<number>>(new Set())
  const [busy, setBusy] = useState(false)

  useEffect(() => {
    let live = true
    setRows(null)
    setError(null)
    http
      .get<UnassignedExecution[]>(`/api/accounts/${accountId}/pairs/${pos.pairId}/unassigned-executions?days=${days}`)
      .then((r) => live && (setRows(r ?? []), setSel((s) => new Set([...s].filter((id) => r?.some((x) => x.id === id))))))
      .catch((e) => live && setError((e as Error).message))
    return () => {
      live = false
    }
  }, [accountId, pos.pairId, days])

  const preview = useMemo(() => {
    let fut = pos.futureQty
    let spot = pos.spotQty
    for (const r of rows ?? []) {
      if (!sel.has(r.id)) continue
      const d = r.side === 'B' ? r.qty : -r.qty
      if (r.isFuture) fut += d
      else spot += d
    }
    return { fut, spot }
  }, [rows, sel, pos])

  const toggle = (id: number) =>
    setSel((s) => {
      const n = new Set(s)
      if (n.has(id)) n.delete(id)
      else n.add(id)
      return n
    })

  const submit = async () => {
    if (!sel.size) return
    setBusy(true)
    const r = await commands.assignExecutionsToPair({ accountId, pairId: pos.pairId, executionIds: [...sel] })
    setBusy(false)
    if (r.ok) onClose()
  }

  const qtyCell = (now: number, next: number) => (
    <span className="num">
      {fmtNumber(now, 0)}
      {next !== now && (
        <>
          {' → '}
          <b className={next === 0 ? '' : 'up'}>{fmtNumber(next, 0)}</b>
        </>
      )}
    </span>
  )

  return (
    <div className="dialog-backdrop" onMouseDown={onClose}>
      <div className="dialog" style={{ width: 640 }} onMouseDown={(e) => e.stopPropagation()} onKeyDown={(e) => e.key === 'Escape' && onClose()}>
        <h3>Eksik bacağı tamamla — {label}</h3>
        <div className="muted" style={{ fontSize: 12 }}>
          Spread'e bağlanmamış (ladder / elle emir) gerçekleşmeleri seçin. Seçilenler bu spread pozisyonuna eklenir ve ortalama spread yeniden
          hesaplanır. Sembol pozisyonları değişmez. Bir gerçekleşme yalnızca bir kez bağlanabilir.
        </div>
        <div style={{ display: 'flex', alignItems: 'center', gap: 12 }}>
          <span>Vadeli: {qtyCell(pos.futureQty, preview.fut)}</span>
          <span>Spot: {qtyCell(pos.spotQty, preview.spot)}</span>
          <div style={{ flex: 1 }} />
          <div className="seg" role="group" title="Geriye dönük gün">
            {DAYS.map((d) => (
              <button key={d} type="button" className={`sp-btn ${days === d ? 'primary' : ''}`} onClick={() => setDays(d)}>
                {d} gün
              </button>
            ))}
          </div>
        </div>
        <div style={{ maxHeight: 320, overflow: 'auto', border: '1px solid var(--sp-border)', borderRadius: 'var(--sp-radius)' }}>
          {error && <div className="placeholder down">Gerçekleşmeler alınamadı: {error}</div>}
          {!error && rows == null && <div className="placeholder muted">Yükleniyor…</div>}
          {!error && rows?.length === 0 && <div className="placeholder muted">Bu pair'in sembollerinde bağlanmamış gerçekleşme yok.</div>}
          {!error && !!rows?.length && (
            <table className="sp-table" style={{ width: '100%' }}>
              <thead>
                <tr>
                  <th />
                  <th>Zaman</th>
                  <th>Sembol</th>
                  <th>Yön</th>
                  <th className="num">Miktar</th>
                  <th className="num">Fiyat</th>
                  <th>Emir</th>
                </tr>
              </thead>
              <tbody>
                {rows.map((r) => (
                  <tr key={r.id} onClick={() => toggle(r.id)} style={{ cursor: 'pointer' }}>
                    <td>
                      <input type="checkbox" checked={sel.has(r.id)} onChange={() => toggle(r.id)} onClick={(e) => e.stopPropagation()} />
                    </td>
                    <td className="num muted">{new Date(r.timeStamp).toLocaleString('tr-TR')}</td>
                    <td>
                      {r.symbol} <span className="muted">{r.isFuture ? 'VİOP' : 'Spot'}</span>
                    </td>
                    <td className={r.side === 'B' ? 'cell-buy' : 'cell-sell'}>{r.side === 'B' ? 'Alış' : 'Satış'}</td>
                    <td className="num">{fmtNumber(r.qty, 0)}</td>
                    <td className="num">{fmtNumber(r.price, r.isFuture ? 3 : 2)}</td>
                    <td className="num muted">{r.orderToken}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          )}
        </div>
        <div className="dialog-actions">
          <button type="button" className="sp-btn ghost" onClick={onClose}>
            Vazgeç
          </button>
          <button type="button" className="sp-btn primary" disabled={busy || !sel.size} onClick={() => void submit()}>
            {sel.size ? `${sel.size} gerçekleşmeyi bağla` : 'Bağla'}
          </button>
        </div>
      </div>
    </div>
  )
}
