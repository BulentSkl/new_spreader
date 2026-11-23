import type { SerializedDockview } from 'dockview-react'
import { PANEL_MAP } from './panelRegistry'

/**
 * Başka bir çözünürlükte / cihazda kaydedilmiş layout'u mevcut ekrana uyarlar.
 *
 *  - Dock edilmiş (grid) kısım dockview tarafından oransal ölçeklenir; burada dokunulmaz.
 *  - Floating pencereler yeni alana oransal taşınır ve taşmayacak şekilde kırpılır.
 *  - Popout pencereler, açılışta tarayıcı popup engelleyicisine takılacağı için
 *    floating pencereye çevrilir (kullanıcı tek tıkla tekrar dışarı alabilir).
 *  - Kayıt sonrası kaldırılmış / bilinmeyen panel tipleri ve yetkisiz paneller ayıklanır.
 */
export function normalizeLayout(
  input: SerializedDockview,
  target: { width: number; height: number },
  isAdmin: boolean,
): { layout: SerializedDockview; changes: string[] } {
  const layout: SerializedDockview = structuredClone(input)
  const changes: string[] = []

  // --- bilinmeyen / yetkisiz paneller ---
  const removed = new Set<string>()
  for (const [id, p] of Object.entries(layout.panels ?? {})) {
    const comp = (p as { contentComponent?: string }).contentComponent
    const def = comp ? PANEL_MAP[comp] : undefined
    if (!def || (def.adminOnly && !isAdmin)) {
      removed.add(id)
      delete layout.panels[id]
    }
  }
  if (removed.size) {
    changes.push(`${removed.size} panel bu kullanıcı/sürüm için kullanılamadığından kaldırıldı`)
    stripPanels(layout, removed)
  }

  const srcW = layout.grid?.width || target.width
  const srcH = layout.grid?.height || target.height
  const sx = target.width / srcW
  const sy = target.height / srcH

  // --- popout → floating ---
  if (layout.popoutGroups?.length) {
    layout.floatingGroups ??= []
    for (const pg of layout.popoutGroups) {
      const w = Math.round(Math.min(pg.position?.width ?? 600, target.width * 0.6))
      const h = Math.round(Math.min(pg.position?.height ?? 400, target.height * 0.6))
      layout.floatingGroups.push({
        data: pg.data,
        grid: pg.grid,
        position: { left: Math.round((target.width - w) / 2), top: Math.round((target.height - h) / 2), width: w, height: h },
      })
    }
    changes.push(`${layout.popoutGroups.length} ayrı pencere, bu ekranda yüzen panele çevrildi`)
    layout.popoutGroups = []
  }

  // --- floating pencereleri ölçekle ve sığdır ---
  for (const fg of layout.floatingGroups ?? []) {
    const p = fg.position as Record<string, number>
    let width = Math.min(Math.round(p.width * sx), Math.round(target.width * 0.95))
    let height = Math.min(Math.round(p.height * sy), Math.round(target.height * 0.95))
    width = Math.max(width, 200)
    height = Math.max(height, 120)

    const left0 = 'left' in p ? p.left : srcW - p.right - p.width
    const top0 = 'top' in p ? p.top : srcH - p.bottom - p.height
    const left = clamp(Math.round(left0 * sx), 0, Math.max(0, target.width - width))
    const top = clamp(Math.round(top0 * sy), 0, Math.max(0, target.height - height))
    fg.position = { left, top, width, height }
  }

  return { layout, changes }
}

function clamp(v: number, min: number, max: number) {
  return Math.min(Math.max(v, min), max)
}

/** Grup görünümlerinden silinen panel id'lerini temizler. */
function stripPanels(layout: SerializedDockview, removed: Set<string>) {
  const fixGroup = (g: { views?: string[]; activeView?: string } | undefined) => {
    if (!g?.views) return
    g.views = g.views.filter((v) => !removed.has(v))
    if (g.activeView && removed.has(g.activeView)) g.activeView = g.views[0]
  }
  const walk = (node: unknown) => {
    if (!node || typeof node !== 'object') return
    const n = node as { type?: string; data?: unknown }
    if (n.type === 'leaf') fixGroup(n.data as never)
    else if (Array.isArray(n.data)) n.data.forEach(walk)
  }
  walk(layout.grid?.root)
  for (const fg of layout.floatingGroups ?? []) {
    fixGroup(fg.data as never)
    if (fg.grid) walk(fg.grid.root)
  }
  for (const pg of layout.popoutGroups ?? []) {
    fixGroup(pg.data as never)
    if (pg.grid) walk(pg.grid.root)
  }
}
