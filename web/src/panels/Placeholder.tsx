import type { IDockviewPanelProps } from 'dockview-react'
import { PANEL_MAP } from '../workspace/panelRegistry'

/** Henüz web'e taşınmamış paneller için yer tutucu (layout'ta yeri ve boyutu korunur). */
export function Placeholder({ api }: IDockviewPanelProps) {
  const def = PANEL_MAP[api.component]
  return (
    <div className="panel">
      <div className="placeholder">
        <div>
          <h3>{def?.title ?? api.component}</h3>
          <div className="muted">
            Bu panel {def?.plannedPhase ? `Faz ${def.plannedPhase}` : 'ileriki fazlarda'} kapsamında taşınacak.
          </div>
          <div className="muted" style={{ marginTop: 4, fontSize: 12 }}>
            Yerleşimini şimdiden ayarlayıp profilinize kaydedebilirsiniz.
          </div>
        </div>
      </div>
    </div>
  )
}
