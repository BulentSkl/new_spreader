import { useState } from 'react'
import { Menu } from './Menu'
import { Icon } from './Icon'
import { PromptDialog } from './PromptDialog'
import { useSession } from '../stores/session'
import { useConnection } from '../stores/connection'
import { useLayout } from '../workspace/layoutStore'
import { visiblePanels, type PanelDef } from '../workspace/panelRegistry'
import { addPanelOfType } from '../workspace/defaultLayout'
import { useAccounts } from '../stores/account'
import { THEMES, useTheme } from '../stores/theme'
import { TopBarAccSummary } from '../panels/AccSummary'

const statusText = {
  connected: 'Bağlı',
  connecting: 'Bağlanıyor…',
  reconnecting: 'Yeniden bağlanıyor…',
  disconnected: 'Bağlantı yok',
} as const

function formatMarketTime(sec: number | null) {
  if (sec == null) return null
  const s = ((sec % 86400) + 86400) % 86400
  const p = (n: number) => String(n).padStart(2, '0')
  return `${p(Math.floor(s / 3600))}:${p(Math.floor((s % 3600) / 60))}:${p(s % 60)}`
}

function AddPanelMenu() {
  const api = useLayout((s) => s.api)
  const isAdmin = useSession((s) => s.me?.role === 'admin')
  const groups = visiblePanels(isAdmin).reduce<Record<string, PanelDef[]>>((acc, p) => {
    ;(acc[p.category] ??= []).push(p)
    return acc
  }, {})

  return (
    <Menu
      trigger={(_, toggle) => (
        <button className="sp-btn" onClick={toggle}>
          <Icon name="plus" /> Panel ekle
        </button>
      )}
    >
      {(close) =>
        Object.entries(groups).map(([cat, items]) => (
          <div key={cat}>
            <div className="sp-menu-label">{cat}</div>
            {items.map((p) => (
              <button
                key={p.id}
                className="sp-menu-item"
                onClick={(e) => {
                  if (api) addPanelOfType(api, p.id, { floating: e.shiftKey })
                  close()
                }}
                title="Shift+tık: yüzen pencere olarak aç"
              >
                <span>{p.title}</span>
                {p.plannedPhase ? <span className="sp-badge">Faz {p.plannedPhase}</span> : null}
              </button>
            ))}
          </div>
        ))
      }
    </Menu>
  )
}

function ProfileMenu() {
  const s = useLayout()
  const [dialog, setDialog] = useState<null | 'saveAs'>(null)

  const suggest = `${s.current.id == null ? 'Profil' : s.current.name} ${window.innerWidth}×${window.innerHeight}`

  const run = (fn: () => Promise<unknown> | void) => async () => {
    try {
      await fn()
    } catch (e) {
      alert((e as Error).message)
    }
  }

  return (
    <>
      <Menu
        trigger={(_, toggle) => (
          <button className="sp-btn" onClick={toggle} title="Ekran düzeni profili">
            <Icon name="layout" />
            {s.current.name}
            {s.dirty && <span className="dirty-dot" title="Kaydedilmemiş değişiklik var" />}
            <Icon name="chevron" size={12} />
          </button>
        )}
      >
        {(close) => (
          <>
            <button
              className="sp-menu-item"
              disabled={s.busy || s.current.id == null}
              onClick={() => {
                close()
                void run(s.save)()
              }}
            >
              <span>Kaydet</span>
              <span className="muted">{s.dirty ? 'değişiklik var' : ''}</span>
            </button>
            <button
              className="sp-menu-item"
              onClick={() => {
                close()
                setDialog('saveAs')
              }}
            >
              Farklı kaydet…
            </button>
            {s.dirty && (
              <button
                className="sp-menu-item"
                onClick={() => {
                  close()
                  void run(s.discardChanges)()
                }}
              >
                Değişiklikleri geri al
              </button>
            )}
            <div className="sp-menu-sep" />
            <div className="sp-menu-label">Profiller</div>
            {s.profiles.length === 0 && <div className="sp-menu-item muted">Kayıtlı profil yok</div>}
            {s.profiles.map((p) => (
              <div key={p.id} style={{ display: 'flex', alignItems: 'center' }}>
                <button
                  className="sp-menu-item"
                  style={{ flex: 1 }}
                  onClick={() => {
                    if (s.dirty && !confirm('Kaydedilmemiş değişiklikler kaybolacak. Devam edilsin mi?')) return
                    close()
                    void run(() => s.openProfile(p.id))()
                  }}
                >
                  <span>
                    {p.id === s.current.id ? '● ' : ''}
                    {p.name}
                  </span>
                  <span className="muted" style={{ fontSize: 11 }}>
                    {p.isDefault ? 'varsayılan · ' : ''}
                    {p.screenWidth ? `${p.screenWidth}×${p.screenHeight}` : ''}
                  </span>
                </button>
                {!p.isDefault && (
                  <button className="ga-btn" title="Varsayılan yap" onClick={run(() => s.setDefault(p.id))}>
                    ★
                  </button>
                )}
                <button
                  className="ga-btn"
                  title="Sil"
                  onClick={run(() => (confirm(`"${p.name}" profili silinsin mi?`) ? s.deleteProfile(p.id) : undefined))}
                >
                  <Icon name="close" size={12} />
                </button>
              </div>
            ))}
            <div className="sp-menu-sep" />
            <button
              className="sp-menu-item"
              onClick={() => {
                close()
                s.resetToDefault()
              }}
            >
              Varsayılan düzene sıfırla
            </button>
          </>
        )}
      </Menu>
      {dialog === 'saveAs' && (
        <PromptDialog
          title="Düzeni farklı kaydet"
          label="Profil adı (aynı ad varsa üzerine yazılır)"
          initial={suggest}
          onCancel={() => setDialog(null)}
          onOk={async (name) => {
            await s.saveAs(name)
            setDialog(null)
          }}
        />
      )}
    </>
  )
}

export function TopBar() {
  const me = useSession((s) => s.me)!
  const logout = useSession((s) => s.logout)
  const status = useConnection((s) => s.status)
  const theme = useTheme((s) => s.theme)
  const setTheme = useTheme((s) => s.set)
  const marketTime = formatMarketTime(useConnection((s) => s.marketTime))

  return (
    <header className="topbar">
      <div className="brand">
        <span className="brand-mark" />
        SPREAD
      </div>
      <AddPanelMenu />
      <ProfileMenu />
      <AccountSelect />
      <TopBarAccSummary />
      <div className="topbar-spacer" />
      {marketTime && <span className="num muted" title="Piyasa saati">{marketTime}</span>}
      <span className={`conn ${status}`}>
        <span className="conn-dot" />
        {statusText[status]}
      </span>
      <div className="sep" />
      <Menu
        align="right"
        trigger={(_, toggle) => (
          <button className="sp-btn ghost" onClick={toggle}>
            <Icon name="user" /> {me.userName}
            {me.role === 'admin' && <span className="sp-badge admin">ADMIN</span>}
          </button>
        )}
      >
        {(close) => (
          <>
            <div className="sp-menu-label">Hesaplar</div>
            {me.accounts.length === 0 && <div className="sp-menu-item muted">Tanımlı hesap yok</div>}
            {me.accounts.map((a) => (
              <div key={a.accountId} className="sp-menu-item">
                {a.accountName} <span className="muted">#{a.accountId}</span>
              </div>
            ))}
            <div className="sp-menu-sep" />
            <div className="sp-menu-label">Tema</div>
            {THEMES.map((t) => (
              <button
                key={t.id}
                className={`sp-menu-item ${theme === t.id ? 'on' : ''}`}
                onClick={() => setTheme(t.id)}
              >
                <span>{t.label}</span>
                {theme === t.id && <Icon name="check" />}
              </button>
            ))}
            <div className="sp-menu-sep" />
            <button
              className="sp-menu-item"
              onClick={() => {
                close()
                if (useLayout.getState().dirty && !confirm('Kaydedilmemiş düzen değişiklikleri var. Çıkılsın mı?')) return
                void logout()
              }}
            >
              <span>Çıkış</span>
              <Icon name="logout" />
            </button>
          </>
        )}
      </Menu>
    </header>
  )
}

export function NoticeBar() {
  const notice = useLayout((s) => s.notice)
  const dismiss = useLayout((s) => s.dismissNotice)
  if (!notice) return null
  return (
    <div className="notice">
      <Icon name="info" />
      <span style={{ flex: 1 }}>{notice}</span>
      <button className="sp-btn ghost" onClick={dismiss}>
        Tamam
      </button>
    </div>
  )
}

/** Emirlerin gönderileceği ve panellerin gösterdiği hesap (cihazda hatırlanır). */
function AccountSelect() {
  const accounts = useSession((s) => s.me?.accounts ?? [])
  const selected = useAccounts((s) => s.selectedId)
  const select = useAccounts((s) => s.select)
  if (accounts.length === 0) return <span className="sp-badge warn">Hesap tanımlı değil</span>
  return (
    <select
      className="sp-input account-select"
      value={selected ?? ''}
      onChange={(e) => select(Number(e.target.value))}
      title="Aktif hesap"
    >
      {accounts.map((a) => (
        <option key={a.accountId} value={a.accountId}>
          {a.accountName}
        </option>
      ))}
    </select>
  )
}
