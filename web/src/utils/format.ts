/**
 * Uygulama genelinde tek sayı biçimi: ondalık ayırıcı nokta, binlik ayırıcı virgül
 * (1,250,000.50). Tarih/saat biçimleri Türkçe kalır.
 */
const cache = new Map<string, Intl.NumberFormat>()

function formatter(digits: number, maxDigits: number) {
  const key = `${digits}-${maxDigits}`
  let f = cache.get(key)
  if (!f) {
    f = new Intl.NumberFormat('en-US', { minimumFractionDigits: digits, maximumFractionDigits: maxDigits })
    cache.set(key, f)
  }
  return f
}

/**
 * Sayıyı `digits` ondalık basamakla biçimler; `maxDigits` verilirse gerektiğinde ona kadar uzar
 * (2, 4: 0.12 → 0.12, 0.1234 → 0.1234). Sayı değilse boş metin döner.
 */
export function fmtNumber(v: unknown, digits = 0, maxDigits = digits): string {
  return typeof v === 'number' && Number.isFinite(v) ? formatter(digits, maxDigits).format(v) : ''
}
