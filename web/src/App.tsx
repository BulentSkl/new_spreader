import { useEffect } from 'react'
import { useSession } from './stores/session'
import { LoginPage } from './components/LoginPage'
import { NoticeBar, TopBar } from './components/TopBar'
import { Workspace } from './workspace/Workspace'

export default function App() {
  const me = useSession((s) => s.me)
  const checking = useSession((s) => s.checking)
  const check = useSession((s) => s.check)

  useEffect(() => {
    void check()
  }, [check])

  if (checking) return null
  if (!me) return <LoginPage />

  return (
    <div className="app">
      <TopBar />
      <NoticeBar />
      {/* Kullanıcı değişince workspace sıfırdan kurulsun */}
      <Workspace key={me.userId} />
    </div>
  )
}
