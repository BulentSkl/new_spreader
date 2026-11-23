import type { DockviewApi } from 'dockview-react'
import { PANEL_MAP } from './panelRegistry'

let seq = 0
export function newPanelId(type: string) {
  return `${type}-${Date.now().toString(36)}-${(seq++).toString(36)}`
}

/** Paneli aktif grubun yanına (veya boşsa tek başına) ekler. */
export function addPanelOfType(api: DockviewApi, type: string, opts?: { floating?: boolean }) {
  const def = PANEL_MAP[type]
  if (!def) return

  // Tekil paneller zaten açıksa yeniden açmak yerine öne getir
  if (!def.multi) {
    const existing = api.panels.find((p) => p.api.component === type)
    if (existing) {
      existing.api.setActive()
      return
    }
  }

  const base = {
    id: newPanelId(type),
    component: type,
    title: def.title,
    params: {},
    minimumWidth: def.minimumWidth,
    minimumHeight: def.minimumHeight,
  }

  if (opts?.floating || api.panels.length === 0) {
    if (api.panels.length === 0) api.addPanel(base)
    else
      api.addPanel({
        ...base,
        floating: { width: Math.min(800, api.width * 0.6), height: Math.min(500, api.height * 0.6) },
      })
    return
  }

  const ref = api.activePanel ?? api.panels[api.panels.length - 1]
  api.addPanel({ ...base, position: { referencePanel: ref, direction: 'within' } })
}

/** İlk girişte (kayıtlı profil yokken) açılan düzen. */
export function applyDefaultLayout(api: DockviewApi, _isAdmin: boolean) {
  const mv = api.addPanel({
    id: newPanelId('MarketView'),
    component: 'MarketView',
    title: 'Market View',
    params: {},
    minimumWidth: 320,
  })
  const trader = api.addPanel({
    id: newPanelId('SpreadTrader'),
    component: 'SpreadTrader',
    title: 'Trader',
    position: { referencePanel: mv, direction: 'right' },
    initialWidth: Math.round(api.width * 0.35),
  })
  api.addPanel({
    id: newPanelId('OMS'),
    component: 'OMS',
    title: 'OMS / Tickets',
    position: { referencePanel: mv, direction: 'below' },
    initialHeight: Math.round(api.height * 0.35),
  })
  api.addPanel({
    id: newPanelId('Positions'),
    component: 'Positions',
    title: 'Positions',
    position: { referencePanel: trader, direction: 'below' },
  })
  mv.api.setActive()
}
