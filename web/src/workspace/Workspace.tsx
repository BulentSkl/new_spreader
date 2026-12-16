import { useCallback, useEffect, useMemo, useRef } from 'react'
import { DockviewReact, type DockviewApi, type DockviewReadyEvent, type IWatermarkPanelProps, type DockviewTheme } from 'dockview-react'
import { DOCK_COMPONENTS, visiblePanels } from './panelRegistry'
import { GroupActions } from './GroupActions'
import { useLayout } from './layoutStore'
import { addPanelOfType } from './defaultLayout'
import { useSession } from '../stores/session'
import { applyThemeTo, isDarkTheme, useTheme } from '../stores/theme'

const spreadTheme = (dark: boolean): DockviewTheme => ({
  name: 'spread',
  className: 'dockview-theme-spread',
  colorScheme: dark ? 'dark' : 'light',
  gap: 3,
  dndOverlayMounting: 'absolute',
  dndPanelOverlay: 'group',
  dndTabIndicator: 'line',
})

/** Boş grup / boş çalışma alanı: hızlı panel ekleme */
function Watermark({ containerApi }: IWatermarkPanelProps) {
  const isAdmin = useSession((s) => s.me?.role === 'admin')
  const panels = visiblePanels(isAdmin).filter((p) => !p.plannedPhase)
  return (
    <div className="watermark">
      <div className="watermark-title">Çalışma alanı boş</div>
      <div className="muted">Üst menüden “Panel ekle” ile başlayın veya:</div>
      <div className="watermark-actions">
        {panels.map((p) => (
          <button key={p.id} className="sp-btn" onClick={() => addPanelOfType(containerApi, p.id)}>
            {p.title}
          </button>
        ))}
      </div>
    </div>
  )
}

export function Workspace() {
  const me = useSession((s) => s.me)!
  const attach = useLayout((s) => s.attach)
  const markDirty = useLayout((s) => s.markDirty)
  const disposers = useRef<(() => void)[]>([])
  const dark = useTheme((s) => isDarkTheme(s.theme))
  const dvTheme = useMemo(() => spreadTheme(dark), [dark])
  const theme = useTheme((s) => s.theme)
  const apiRef = useRef<DockviewApi | null>(null)

  const onReady = useCallback(
    (e: DockviewReadyEvent) => {
      // Sadece aktif panel değişimi (tıklama) kaydedilecek bir değişiklik sayılmaz
      const d = e.api.onDidLayoutChange((ev) => {
        if ([...ev.reasons].some((r) => r !== 'activePanel')) markDirty()
      })
      disposers.current.push(() => d.dispose())
      // Pop-out pencere ayrı belge: tema sınıfı onun <html>'ine de konmalı
      apiRef.current = e.api
      const p = e.api.onDidAddPopoutGroup((pg) => applyThemeTo(pg.window.document, useTheme.getState().theme))
      disposers.current.push(() => p.dispose())
      void attach(e.api, me.userId, me.role === 'admin')
    },
    [attach, markDirty, me.userId, me.role],
  )

  useEffect(() => () => disposers.current.forEach((fn) => fn()), [])

  // Tema değişince açık pop-out pencereler de güncellensin
  useEffect(() => {
    for (const pg of apiRef.current?.getPopouts() ?? []) applyThemeTo(pg.window.document, theme)
  }, [theme])

  // Kaydedilmemiş değişiklik varken sekme kapatılırsa uyar (taslak yine de localStorage'da)
  useEffect(() => {
    const h = (ev: BeforeUnloadEvent) => {
      if (useLayout.getState().dirty) ev.preventDefault()
    }
    window.addEventListener('beforeunload', h)
    return () => window.removeEventListener('beforeunload', h)
  }, [])

  return (
    <div className="workspace">
      <DockviewReact
        theme={dvTheme}
        components={DOCK_COMPONENTS}
        rightHeaderActionsComponent={GroupActions}
        watermarkComponent={Watermark}
        onReady={onReady}
        popoutUrl="/popout.html"
        floatingGroupBounds="boundedWithinViewport"
      />
    </div>
  )
}
