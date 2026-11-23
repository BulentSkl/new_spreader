import { useEffect, useRef, useState, type ReactNode } from 'react'
import { create } from 'zustand'
import { useNotify } from '../stores/notify'
import { Icon } from './Icon'

// ---------------- Onay penceresi (promise tabanlı) ----------------

interface ConfirmReq {
  title: string
  body: ReactNode
  okText: string
  danger: boolean
  resolve: (ok: boolean) => void
}

const useConfirmStore = create<{ req: ConfirmReq | null }>(() => ({ req: null }))

/** `if (await confirmDialog({...}))` — Enter onaylar, Esc vazgeçer. */
export function confirmDialog(opts: { title: string; body: ReactNode; okText?: string; danger?: boolean }) {
  return new Promise<boolean>((resolve) =>
    useConfirmStore.setState({ req: { okText: 'Onayla', danger: false, ...opts, resolve } }),
  )
}

export function ConfirmHost() {
  const req = useConfirmStore((s) => s.req)
  const okRef = useRef<HTMLButtonElement>(null)

  useEffect(() => {
    if (!req) return
    okRef.current?.focus()
    const onKey = (e: KeyboardEvent) => e.key === 'Escape' && close(false)
    document.addEventListener('keydown', onKey)
    return () => document.removeEventListener('keydown', onKey)
  })

  if (!req) return null
  function close(ok: boolean) {
    req!.resolve(ok)
    useConfirmStore.setState({ req: null })
  }
  return (
    <div className="dialog-backdrop" onMouseDown={() => close(false)}>
      <div className="dialog" onMouseDown={(e) => e.stopPropagation()}>
        <h3>{req.title}</h3>
        <div>{req.body}</div>
        <div className="dialog-actions">
          <button className="sp-btn ghost" onClick={() => close(false)}>
            Vazgeç
          </button>
          <button ref={okRef} className={`sp-btn ${req.danger ? 'danger' : 'primary'}`} onClick={() => close(true)}>
            {req.okText}
          </button>
        </div>
      </div>
    </div>
  )
}

// ---------------- Form diyaloğu ----------------

/** Basit form penceresi: alanlar `children`, onay `onOk` (hata fırlatırsa mesaj gösterilir). */
export function FormDialog({
  title,
  children,
  okText = 'Kaydet',
  onOk,
  onCancel,
}: {
  title: string
  children: ReactNode
  okText?: string
  onOk: () => Promise<void> | void
  onCancel: () => void
}) {
  const [error, setError] = useState<string | null>(null)
  const [busy, setBusy] = useState(false)
  return (
    <div className="dialog-backdrop" onMouseDown={onCancel}>
      <form
        className="dialog"
        onMouseDown={(e) => e.stopPropagation()}
        onKeyDown={(e) => e.key === 'Escape' && onCancel()}
        onSubmit={async (e) => {
          e.preventDefault()
          setBusy(true)
          try {
            await onOk()
          } catch (err) {
            setError((err as Error).message)
            setBusy(false)
          }
        }}
      >
        <h3>{title}</h3>
        <div className="form-grid">{children}</div>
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

// ---------------- Bildirimler ----------------

export function Toasts() {
  const items = useNotify((s) => s.items)
  const dismiss = useNotify((s) => s.dismiss)
  return (
    <div className="toasts">
      {items.map((n) => (
        <div key={n.id} className={`toast ${n.kind}`} onClick={() => dismiss(n.id)}>
          <div className="toast-title">{n.title}</div>
          {n.detail && <div className="toast-detail">{n.detail}</div>}
          <span className="toast-x">
            <Icon name="close" size={12} />
          </span>
        </div>
      ))}
    </div>
  )
}
