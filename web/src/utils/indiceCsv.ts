/**
 * Endeks bileşenleri CSV ayrıştırıcısı.
 *
 * Varsayılan kolon sırası: hisse, endeks, pay adedi (örn. `ASELS,XU030,1185600000`).
 * - Ayraç otomatik: `;`, TAB veya `,`. Çift tırnaklı alanlar desteklenir.
 * - Başlık satırı isteğe bağlı; varsa kolonlar adlarından bulunur
 *   (endeks: indice/index/endeks, hisse: stock/hisse/kod/code/sembol, adet: shares/pay/adet/lot).
 * - Başlık yoksa ve ilk kolon endekse benziyorsa (X ile başlıyor, ikinci kolon başlamıyor) kolonlar yer değiştirir.
 * - Pay adedinde binlik ayraç (`1.185.600.000`, `1,185,600,000`) ve `,00` / `.00` kuruş kısmı kabul edilir.
 */

export interface IndiceCsvItem {
  indiceName: string
  stockCode: string
  shares: number
  line: number
}

export interface IndiceCsvResult {
  items: IndiceCsvItem[]
  errors: { line: number; msg: string }[]
  /** Dosyada birden çok geçen endeks+hisse (son değer geçerli) */
  duplicates: number
  /** Kullanılan kolon sırası, kullanıcıya gösterilir */
  layout: string
}

const CODE_RX = /^[A-Z0-9][A-Z0-9._-]{0,31}$/

export const normCode = (s: string | null | undefined) => {
  const v = (s ?? '').trim().toLocaleUpperCase('en-US')
  return CODE_RX.test(v) ? v : null
}

/** Pay adedi → tamsayı; geçersizse null */
export function parseShares(raw: string): number | null {
  const s = raw.replace(/[\s '_]/g, '')
  let digits: string | null = null
  if (/^\d+$/.test(s)) digits = s
  else if (/^\d{1,3}([.,]\d{3})+$/.test(s) && new Set(s.match(/[.,]/g)).size === 1) digits = s.replace(/[.,]/g, '')
  else if (/^\d{1,3}([.,]\d{3})*[.,]0{1,2}$/.test(s)) digits = s.slice(0, -s.match(/[.,]0+$/)![0].length).replace(/[.,]/g, '')
  if (digits == null) return null
  const n = Number(digits)
  return Number.isSafeInteger(n) ? n : null
}

function splitLine(line: string, sep: string): string[] {
  const out: string[] = []
  let cur = ''
  let q = false
  for (let i = 0; i < line.length; i++) {
    const ch = line[i]
    if (q) {
      if (ch === '"' && line[i + 1] === '"') (cur += '"'), i++
      else if (ch === '"') q = false
      else cur += ch
    } else if (ch === '"') q = true
    else if (ch === sep) out.push(cur), (cur = '')
    else cur += ch
  }
  out.push(cur)
  return out.map((f) => f.trim())
}

function detectSep(line: string): string {
  const noQuotes = line.replace(/"[^"]*"/g, '')
  if (noQuotes.includes(';')) return ';'
  if (noQuotes.includes('\t')) return '\t'
  return ','
}

const HEAD = {
  indice: /^(indice|index|endeks|endex|idx)/i,
  stock: /^(stock|hisse|kod|code|sembol|symbol|ticker|pay_?kod)/i,
  shares: /^(shares|share|pay|adet|lot|miktar|quantity|qty)/i,
}

export function parseIndiceCsv(text: string): IndiceCsvResult {
  const lines = text.replace(/^﻿/, '').split(/\r\n|\n|\r/)
  const errors: IndiceCsvResult['errors'] = []
  const first = lines.findIndex((l) => l.trim() !== '')
  if (first < 0) return { items: [], errors: [{ line: 0, msg: 'Dosya boş' }], duplicates: 0, layout: '' }
  const sep = detectSep(lines[first])

  const rows: { line: number; f: string[] }[] = []
  lines.forEach((l, i) => {
    if (l.trim() === '' || l.trim().startsWith('#')) return
    rows.push({ line: i + 1, f: splitLine(l, sep) })
  })

  // Başlık: kolon adlarından en az biri tanınıyorsa veya 3. alan sayı değilse
  let ci = 1, cs = 0, cn = 2
  const h = rows[0].f
  const find = (rx: RegExp) => h.findIndex((x) => rx.test(x.replace(/[\s"]/g, '')))
  const hasHeader = find(HEAD.indice) >= 0 || find(HEAD.stock) >= 0 || find(HEAD.shares) >= 0 || (h.length >= 3 && parseShares(h[2]) == null && parseShares(h[0]) == null && parseShares(h[1]) == null)
  if (hasHeader) {
    const hi = find(HEAD.indice), hs = h.findIndex((x, i) => i !== hi && HEAD.stock.test(x.replace(/[\s"]/g, ''))), hn = find(HEAD.shares)
    if (hi >= 0 && hs >= 0 && hn >= 0) (ci = hi), (cs = hs), (cn = hn)
    rows.shift()
  } else {
    // Başlıksız: X ile başlayan kolon endekstir (XU030, XBANK…)
    const xFirst = rows.filter((r) => /^X/i.test(r.f[0] ?? '') && !/^X/i.test(r.f[1] ?? '')).length
    if (xFirst > rows.length / 2) (ci = 0), (cs = 1)
  }
  const names = ['', '', '']
  names[ci] = 'endeks'
  names[cs] = 'hisse'
  names[cn] = 'pay adedi'
  const layout = (hasHeader ? 'başlıklı: ' : '') + names.filter(Boolean).join(sep === '\t' ? ' ⇥ ' : ` ${sep} `)

  const map = new Map<string, IndiceCsvItem>()
  let duplicates = 0
  for (const { line, f } of rows) {
    let fields = f
    // Başlıksız ve virgül ayraçlı: tırnaksız binlik ayraçlı sayı ("1,185,600,000") alanlara bölünmüş olabilir
    if (sep === ',' && fields.length > 3 && cn === 2 && fields.slice(3).every((x) => /^\d{3}$/.test(x)))
      fields = [...fields.slice(0, 2), fields.slice(2).join(',')]
    const indice = normCode(fields[ci])
    const stock = normCode(fields[cs])
    const shares = parseShares(fields[cn] ?? '')
    if (!indice) errors.push({ line, msg: `Geçersiz endeks: "${fields[ci] ?? ''}"` })
    else if (!stock) errors.push({ line, msg: `Geçersiz hisse: "${fields[cs] ?? ''}"` })
    else if (shares == null) errors.push({ line, msg: `Geçersiz pay adedi: "${fields[cn] ?? ''}"` })
    else {
      const key = `${indice}|${stock}`
      if (map.has(key)) {
        duplicates++
        map.delete(key)
      }
      map.set(key, { indiceName: indice, stockCode: stock, shares, line })
    }
  }
  return { items: [...map.values()], errors, duplicates, layout }
}
