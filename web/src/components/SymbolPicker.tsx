import { useEffect, useMemo, useRef, useState } from 'react'
import type { SymbolInfo } from '../api/types'

/**
 * Vadesi geçmiş kontrat mı? Spot sembollerde (productType 5) vade alanı sabit eski bir tarih
 * (1988) olduğu için yalnızca vadeli ürünlere bakılır. Vade günü hâlâ işlem görür.
 */
export function isExpired(s: SymbolInfo, today: Date): boolean {
  if (s.productType === 5 || !s.expireDate) return false
  const d = new Date(s.expireDate)
  return !Number.isNaN(d.getTime()) && d.getFullYear() > 2000 && d < today
}

/** VİOP kontratı mı (vadeli: productType 3, opsiyon: 1) */
export const isViop = (s: SymbolInfo) => s.productType === 3 || s.productType === 1

/** Sembol arama kutusu: tüm hisse + vadeli (vadesi geçmişler hariç), boşken son kullanılanlar. */
export function SymbolPicker({
  value,
  symbols,
  recent,
  onChoose,
  filter,
  placeholder = 'Sembol ara…',
}: {
  value: string
  symbols: Map<number, SymbolInfo>
  recent: string[]
  onChoose: (code: string) => void
  /** Yalnızca bu sembolleri listele (ör. sadece VİOP) */
  filter?: (s: SymbolInfo) => boolean
  placeholder?: string
}) {
  const [open, setOpen] = useState(false)
  const [q, setQ] = useState('')
  const [hi, setHi] = useState(0)
  const ref = useRef<HTMLDivElement>(null)

  const list = useMemo(() => {
    const term = q.trim().toUpperCase()
    const today = new Date()
    today.setHours(0, 0, 0, 0)
    // Vadesi geçmiş kontratlar listelenmez (sunucu pozisyonlar için onları da tutuyor)
    const all = [...symbols.values()].filter((s) => !isExpired(s, today) && (!filter || filter(s))).map((s) => s.code)
    if (!term) {
      const codes = new Set(all)
      return recent.filter((c) => codes.has(c)).slice(0, 15)
    }
    const starts = all.filter((c) => c.startsWith(term)).sort()
    const contains = all.filter((c) => !c.startsWith(term) && c.includes(term)).sort()
    return [...starts, ...contains].slice(0, 50)
  }, [q, symbols, recent, filter])

  useEffect(() => {
    if (!open) return
    const off = (e: MouseEvent) => !ref.current?.contains(e.target as Node) && setOpen(false)
    document.addEventListener('mousedown', off)
    return () => document.removeEventListener('mousedown', off)
  }, [open])

  const pick = (c: string) => {
    onChoose(c)
    setOpen(false)
    setQ('')
  }

  return (
    <div className="ld-picker" ref={ref}>
      <input
        className="sp-input"
        placeholder={value || placeholder}
        value={open ? q : value}
        onFocus={() => (setOpen(true), setHi(0))}
        onChange={(e) => (setQ(e.target.value), setHi(0), setOpen(true))}
        onKeyDown={(e) => {
          if (e.key === 'ArrowDown') {
            e.preventDefault()
            setHi((h) => Math.min(h + 1, list.length - 1))
          } else if (e.key === 'ArrowUp') {
            e.preventDefault()
            setHi((h) => Math.max(h - 1, 0))
          } else if (e.key === 'Enter' && list[hi]) pick(list[hi])
          else if (e.key === 'Escape') {
            setOpen(false)
            ;(e.target as HTMLInputElement).blur()
          }
        }}
      />
      {open && list.length > 0 && (
        <div className="sp-menu ld-picker-menu">
          {!q.trim() && <div className="sp-menu-label">Son kullanılanlar</div>}
          {list.map((c, i) => (
            <button key={c} className={`sp-menu-item ${i === hi ? 'on' : ''}`} onMouseDown={(e) => (e.preventDefault(), pick(c))}>
              {c}
            </button>
          ))}
        </div>
      )}
    </div>
  )
}
