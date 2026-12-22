import { useMemo } from 'react'
import type { PairRow } from '../api/types'

/** Vade düğmesi: ay kodu (eski client GetMonthCode) */
export const monthCode = (iso: string) => String(new Date(iso).getMonth() + 1).padStart(2, '0')
export const EXPIRY_SLOTS = 3
/** Takvim (vadeli ↔ vadeli) pair'lerinin filtre anahtarı */
export const CAL = 'CAL'

/** Spot-vadeli pair'lerin en yakın 3 vadesi (ISO tarih) ve takvim pair'i olup olmadığı. */
export function useExpiryOptions(rows: Pick<PairRow, 'pairType' | 'futureExpireDate'>[]) {
  const options = useMemo(() => {
    const dates = [...new Set(rows.filter((r) => r.pairType !== 1 && r.futureExpireDate).map((r) => r.futureExpireDate!))]
    dates.sort()
    return dates.slice(0, EXPIRY_SLOTS)
  }, [rows])
  const hasCal = rows.some((r) => r.pairType === 1)
  return { options, hasCal }
}

/** Satır seçili vadelerden birinde mi (takvim pair'leri CAL ile). */
export const matchesExpiry = (r: Pick<PairRow, 'pairType' | 'futureExpireDate'>, active: string[]) =>
  r.pairType === 1 ? active.includes(CAL) : active.includes(r.futureExpireDate ?? '')

/** Seçimi aç/kapa (checkbox mantığı: birden fazla vade aynı anda seçili olabilir). */
export const toggleExpiry = (active: string[], e: string) => (active.includes(e) ? active.filter((x) => x !== e) : [...active, e])

/** 3 vade düğmesi + CAL (Trader ve Market View). */
export function ExpiryFilter({
  options,
  hasCal,
  active,
  onToggle,
}: {
  options: string[]
  hasCal: boolean
  active: string[]
  onToggle: (e: string) => void
}) {
  return (
    <div className="tr-exp">
      {Array.from({ length: EXPIRY_SLOTS }, (_, i) => options[i]).map((d, i) =>
        d ? (
          <button
            key={d}
            className={`sp-btn tr-tool ${active.includes(d) ? 'primary' : ''}`}
            title={new Date(d).toLocaleDateString('tr-TR')}
            onClick={() => onToggle(d)}
          >
            {monthCode(d)}
          </button>
        ) : (
          <button key={`empty-${i}`} className="sp-btn tr-tool" disabled>
            –
          </button>
        ),
      )}
      <button
        className={`sp-btn tr-tool ${active.includes(CAL) ? 'primary' : ''}`}
        title="Takvim (vadeli ↔ vadeli) pair'leri"
        disabled={!hasCal}
        onClick={() => onToggle(CAL)}
      >
        CAL
      </button>
    </div>
  )
}
