import { useState } from 'react'
import { useSession } from '../stores/session'

export function LoginPage() {
  const login = useSession((s) => s.login)
  const [userName, setUserName] = useState(() => localStorage.getItem('sp.lastUser') ?? '')
  const [password, setPassword] = useState('')
  const [error, setError] = useState<string | null>(null)
  const [busy, setBusy] = useState(false)

  const submit = async (e: React.FormEvent) => {
    e.preventDefault()
    setBusy(true)
    setError(null)
    try {
      await login(userName.trim(), password)
      try {
        localStorage.setItem('sp.lastUser', userName.trim())
      } catch {
        /* yoksay */
      }
    } catch (err) {
      setError((err as Error).message)
      setBusy(false)
    }
  }

  return (
    <div className="login-wrap">
      <form className="login-card" onSubmit={submit}>
        <div className="brand">
          <span className="brand-mark" />
          <h1>SPREAD</h1>
        </div>
        <label>
          Kullanıcı adı
          <input className="sp-input" autoFocus={!userName} autoComplete="username" value={userName}
            onChange={(e) => setUserName(e.target.value)} />
        </label>
        <label>
          Şifre
          <input className="sp-input" type="password" autoFocus={!!userName} autoComplete="current-password"
            value={password} onChange={(e) => setPassword(e.target.value)} />
        </label>
        <div className="login-error">{error}</div>
        <button className="sp-btn primary" type="submit" disabled={busy || !userName || !password}>
          {busy ? 'Giriş yapılıyor…' : 'Giriş'}
        </button>
      </form>
    </div>
  )
}
