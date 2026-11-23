import { useState } from 'react'

export function PromptDialog({
  title,
  label,
  initial,
  okText = 'Kaydet',
  onOk,
  onCancel,
}: {
  title: string
  label: string
  initial: string
  okText?: string
  onOk: (value: string) => Promise<void> | void
  onCancel: () => void
}) {
  const [value, setValue] = useState(initial)
  const [error, setError] = useState<string | null>(null)
  const [busy, setBusy] = useState(false)

  const submit = async () => {
    const v = value.trim()
    if (!v) return setError('Boş olamaz')
    setBusy(true)
    try {
      await onOk(v)
    } catch (e) {
      setError((e as Error).message)
      setBusy(false)
    }
  }

  return (
    <div className="dialog-backdrop" onMouseDown={onCancel}>
      <form
        className="dialog"
        onMouseDown={(e) => e.stopPropagation()}
        onSubmit={(e) => {
          e.preventDefault()
          void submit()
        }}
      >
        <h3>{title}</h3>
        <label className="muted" style={{ display: 'flex', flexDirection: 'column', gap: 6, fontSize: 12 }}>
          {label}
          <input className="sp-input" autoFocus maxLength={64} value={value} onChange={(e) => setValue(e.target.value)} />
        </label>
        <div className="login-error">{error}</div>
        <div className="dialog-actions">
          <button type="button" className="sp-btn ghost" onClick={onCancel}>
            Vazgeç
          </button>
          <button type="submit" className="sp-btn primary" disabled={busy}>
            {okText}
          </button>
        </div>
      </form>
    </div>
  )
}
