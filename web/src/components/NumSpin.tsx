import { useEffect, useRef, useState, type CSSProperties } from 'react'
import { fmtNumber } from '../utils/format'

/**
 * Ok tuşlu tam sayı kutusu (eski client SpinEdit): ↑/↓ ±1, Shift ile ±10;
 * binlik ayırıcıyla gösterilir.
 */
export function NumSpin({
  value,
  onChange,
  min,
  max,
  className = '',
  style,
  title,
  autoFocus,
}: {
  value: number | null
  onChange: (v: number | null) => void
  min?: number
  max?: number
  className?: string
  style?: CSSProperties
  title?: string
  autoFocus?: boolean
}) {
  const fmt = (v: number | null) => (v == null ? '' : fmtNumber(v, 0))
  const [text, setText] = useState(() => fmt(value))
  const ref = useRef<HTMLInputElement>(null)

  useEffect(() => {
    if (autoFocus) ref.current?.select()
  }, [autoFocus])

  const parse = (s: string) => {
    const raw = s.replace(/[^\d-]/g, '')
    if (raw === '' || raw === '-') return null
    const n = Number(raw)
    return Number.isFinite(n) ? n : null
  }
  const set = (n: number | null) => {
    if (n != null && min != null && n < min) n = min
    if (n != null && max != null && n > max) n = max
    setText(fmt(n))
    onChange(n)
  }
  const step = (d: number) => set((parse(text) ?? 0) + d)

  return (
    <span className={`num-spin ${className}`} style={style} title={title}>
      <input
        ref={ref}
        className="num"
        inputMode="numeric"
        autoFocus={autoFocus}
        value={text}
        onChange={(e) => {
          setText(e.target.value)
          onChange(parse(e.target.value))
        }}
        onBlur={() => setText(fmt(parse(text)))}
        onKeyDown={(e) => {
          if (e.key === 'ArrowUp' || e.key === 'ArrowDown') {
            e.preventDefault()
            step((e.key === 'ArrowUp' ? 1 : -1) * (e.shiftKey ? 10 : 1))
          }
        }}
      />
      <span className="num-spin-arrows">
        <button type="button" tabIndex={-1} onClick={() => step(1)} aria-label="Artır">▲</button>
        <button type="button" tabIndex={-1} onClick={() => step(-1)} aria-label="Azalt">▼</button>
      </span>
    </span>
  )
}
