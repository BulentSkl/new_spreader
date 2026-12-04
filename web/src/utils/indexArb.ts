import type { IdxParams, IdxReport } from '../api/types'

// Endeks arbitrajı hesapları — engine'deki spread_engine/bots/IndexArbMath.hpp ile aynı formüller.
//   1 kontrat = multiplier × endeks (TL);  q_i(C) = pay_i × multiplier × C / divisor  (fiyattan bağımsız)

/** C kontrata karşılık hisse adedi (tam değer, yuvarlanmamış) */
export const basketQtyExact = (shares: number, contracts: number, multiplier: number, divisor: number) =>
  divisor > 0 && shares > 0 && contracts > 0 ? (shares * multiplier * contracts) / divisor : 0

/** Engine'deki gibi en yakın tam sayıya yuvarlanmış adet (llround: .5 sıfırdan uzağa) */
export const basketQty = (shares: number, contracts: number, multiplier: number, divisor: number) =>
  Math.round(basketQtyExact(shares, contracts, multiplier, divisor))

/** Tutar karşılığı kontrat (aşağı yuvarlanır) */
export const contractsForAmount = (amount: number, index: number, multiplier: number) =>
  amount > 0 && index > 0 && multiplier > 0 ? Math.floor(amount / (index * multiplier)) : 0

export const DEFAULT_IDX_PARAMS: IdxParams = {
  index: 'XU030',
  future: '',
  open_basis: 0,
  close_basis: 0,
  max_contracts: 10,
  batch_contracts: 1,
  ticks: 3,
  close_only: false,
  close_only_days: 2,
  dry_run: true,
  multiplier: 10,
  max_retries: 5,
  retry_delay_ms: 200,
  batch_interval_ms: 1000,
}

/** Engine'deki idx_parameter::Parse kuralları; geçersizse hata metni */
export function validateIdxParams(p: IdxParams): string | null {
  const num = (v: number) => typeof v === 'number' && Number.isFinite(v)
  const int = (v: number) => num(v) && Number.isInteger(v)
  if (!p.index.trim()) return 'Endeks adı boş'
  if (!p.future.trim()) return 'Vadeli kontrat seçilmedi'
  if (!num(p.open_basis) || !num(p.close_basis)) return 'Baz değerleri sayı olmalı'
  if (!int(p.max_contracts) || p.max_contracts <= 0) return 'Maksimum kontrat pozitif tam sayı olmalı'
  if (!int(p.batch_contracts) || p.batch_contracts <= 0 || p.batch_contracts > p.max_contracts)
    return 'Parti büyüklüğü 1 ile maksimum kontrat arasında olmalı'
  if (!(p.open_basis > p.close_basis)) return 'Açılış bazı kapanış bazından büyük olmalı'
  if (!int(p.ticks) || p.ticks < 0 || p.ticks > 20) return 'Kademe 0–20 arasında olmalı'
  if (!int(p.close_only_days) || p.close_only_days < 0 || p.close_only_days > 30) return 'Close-only gün sayısı 0–30 arasında olmalı'
  if (!num(p.multiplier) || !(p.multiplier > 0)) return 'Kontrat çarpanı pozitif olmalı'
  if (!int(p.max_retries) || p.max_retries < 0 || p.max_retries > 100) return 'Yeniden deneme 0–100 arasında olmalı'
  if (!int(p.retry_delay_ms) || !int(p.batch_interval_ms) || p.retry_delay_ms < 0 || p.batch_interval_ms < 0)
    return 'Bekleme süreleri negatif olmayan tam sayı olmalı'
  return null
}

function parse<T>(s: string | null | undefined): T | null {
  if (!s) return null
  try {
    const v = JSON.parse(s)
    return v && typeof v === 'object' ? (v as T) : null
  } catch {
    return null
  }
}

/** Parametre JSON'u; eksik alanlar varsayılanla tamamlanır. Boş/geçersizse null. */
export function parseIdxParams(s: string | null | undefined): IdxParams | null {
  const p = parse<Partial<IdxParams>>(s)
  return p && p.future ? { ...DEFAULT_IDX_PARAMS, ...p } : null
}

export const parseIdxReport = (s: string | null | undefined) => parse<IdxReport>(s)

/** Botun pozisyonu var mı (iptal ve bazı parametre değişiklikleri engellenir) */
export const idxHasPosition = (r: IdxReport | null) =>
  !!r && (r.fut.qty !== 0 || r.stocks.some((s) => s.qty !== 0) || r.plan != null || r.inflight > 0)

/** YYYYMMDD → gg.aa.yyyy */
export const fmtYmd = (ymd: number) =>
  ymd > 0 ? `${String(ymd % 100).padStart(2, '0')}.${String(Math.floor(ymd / 100) % 100).padStart(2, '0')}.${Math.floor(ymd / 10000)}` : ''
