import { useState } from 'react'
import type { GridApi } from 'ag-grid-community'
import { Menu } from './Menu'
import { Icon } from './Icon'

/**
 * Tablo kolon menüsü (C3): kolon göster / gizle, kolonları içeriğe göre sığdır, paneli doldur.
 * Değişiklikten sonra onChange çağrılır: panel kolon durumunu layout'a kaydeder
 * (grid olayları bu işlemlerde kaynak 'api' bildirdiği için panellerin 'ui' filtresine takılır).
 */
export function ColumnsMenu({ grid, onChange }: { grid: () => GridApi | null | undefined; onChange: () => void }) {
  // Menü açıkken onay kutularının yeniden çizilmesi için
  const [, setVer] = useState(0)
  const refresh = () => {
    setVer((v) => v + 1)
    onChange()
  }

  return (
    <Menu
      align="right"
      trigger={(_, toggle) => (
        <button className="sp-btn ghost" title="Kolonları göster / gizle, genişlikleri ayarla" onClick={toggle}>
          Kolonlar <Icon name="chevron" size={12} />
        </button>
      )}
    >
      {() => {
        const api = grid()
        if (!api || api.isDestroyed()) return <div className="sp-menu-item muted">Tablo hazır değil</div>
        const cols = api.getColumns() ?? []
        const visible = cols.filter((c) => c.isVisible()).length
        return (
          <>
            <div className="sp-menu-label">Kolonlar</div>
            {cols.map((c) => {
              const on = c.isVisible()
              const name = c.getColDef().headerName || c.getColId()
              return (
                <label key={c.getColId()} className="sp-menu-item cols-item">
                  <span>{name}</span>
                  <input
                    type="checkbox"
                    checked={on}
                    // Son görünen kolon gizlenmesin
                    disabled={on && visible <= 1}
                    onChange={(e) => {
                      api.setColumnsVisible([c], e.target.checked)
                      refresh()
                    }}
                  />
                </label>
              )
            })}
            <div className="sp-menu-sep" />
            <button className="sp-menu-item" onClick={() => (api.autoSizeAllColumns(), onChange())}>
              Kolonları içeriğe sığdır
            </button>
            <button className="sp-menu-item" onClick={() => (api.sizeColumnsToFit(), onChange())}>
              Paneli doldur
            </button>
            <button
              className="sp-menu-item"
              onClick={() => {
                api.resetColumnState()
                refresh()
              }}
            >
              Varsayılana dön
            </button>
          </>
        )
      }}
    </Menu>
  )
}
