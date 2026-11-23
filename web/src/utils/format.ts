/**
 * Uygulama genelinde tek sayı biçimi: ondalık ayırıcı nokta, binlik ayırıcı virgül
 * (1,250,000.50). Tarih/saat biçimleri Türkçe kalır.
 */
const cache = new Map<number, Intl.NumberFormat>()

function formatter(digits: number) {
  let f = cache.get(digits)
  if (!f) {
    f = new Intl.NumberFormat('en-US', { minimumFractionDigits: digits, maximumFractionDigits: digits })
    cache.set(digits, f)
  }
  return f
}

/** Sayıyı sabit ondalık basamakla biçimler; sayı değilse boş metin döner. */
export function fmtNumber(v: unknown, digits = 0): string {
  return typeof v === 'number' && Number.isFinite(v) ? formatter(digits).format(v) : ''
}
