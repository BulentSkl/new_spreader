import { useEffect } from 'react'
import { useSession } from './stores/session'
import { LoginPage } from './components/LoginPage'
import { NoticeBar, TopBar } from './components/TopBar'
import { Workspace } from './workspace/Workspace'
import { ConfirmHost, Toasts } from './components/Dialogs'
import { useAccounts } from './stores/account'
import { useSettings } from './stores/settings'
import { useMarket } from './stores/market'
import { useTheme } from './stores/theme'

export default function App() {
  const me = useSession((s) => s.me)
  const checking = useSession((s) => s.checking)
  const check = useSession((s) => s.check)

  useEffect(() => {
    void check()
  }, [check])

  // Oturum açılınca kullanıcıya bağlı verileri yükle
  useEffect(() => {
    if (!me) return
    useAccounts.getState().init(me.userId, me.accounts.map((a) => a.accountId))
    void useSettings.getState().load()
    void useTheme.getState().load()
    void useMarket.getState().loadSymbols()
    void useMarket.getState().loadPairs()
  }, [me])

  if (checking) return null
  if (!me) return <LoginPage />

  return (
    <div className="app">
      <TopBar />
      <NoticeBar />
      {/* Kullanıcı değişince workspace sıfırdan kurulsun */}
      <Workspace key={me.userId} />
      <Toasts />
      <ConfirmHost />
    </div>
  )
}
