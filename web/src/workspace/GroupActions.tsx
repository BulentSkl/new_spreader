import { useEffect, useState } from 'react'
import type { IDockviewHeaderActionsProps } from 'dockview-react'
import { Icon } from '../components/Icon'

/**
 * Her panel grubunun sağ üstündeki butonlar: yüzdür/yerleştir, ayrı pencere, büyüt.
 * (WinForms DockManager'daki float / dock / maximize davranışlarının karşılığı)
 */
export function GroupActions({ api, containerApi, group }: IDockviewHeaderActionsProps) {
  const [location, setLocation] = useState(api.location.type)
  const [maximized, setMaximized] = useState(() => api.isMaximized())

  useEffect(() => {
    const d1 = api.onDidLocationChange((e) => setLocation(e.location.type))
    const d2 = containerApi.onDidMaximizedGroupChange(() => setMaximized(api.isMaximized()))
    return () => {
      d1.dispose()
      d2.dispose()
    }
  }, [api, containerApi])

  const isFloating = location === 'floating'
  const isPopout = location === 'popout'

  const toggleFloat = () => {
    if (isFloating) {
      // Yüzen grubu ana düzene geri yerleştir (sağ kenara)
      group.api.moveTo({ position: 'right' })
    } else {
      containerApi.addFloatingGroup(group, {
        width: Math.min(720, containerApi.width * 0.6),
        height: Math.min(480, containerApi.height * 0.6),
      })
    }
  }

  const popout = () => {
    void containerApi.addPopoutGroup(group, { popoutUrl: '/popout.html' })
  }

  const toggleMax = () => (maximized ? api.exitMaximized() : api.maximize())

  return (
    <div className="group-actions">
      {!isPopout && (
        <button className="ga-btn" title={isFloating ? 'Yerleştir' : 'Yüzdür'} onClick={toggleFloat}>
          <Icon name={isFloating ? 'dock' : 'float'} />
        </button>
      )}
      {!isPopout && (
        <button className="ga-btn" title="Ayrı pencerede aç (diğer monitör)" onClick={popout}>
          <Icon name="popout" />
        </button>
      )}
      {location === 'grid' && (
        <button className="ga-btn" title={maximized ? 'Küçült' : 'Büyüt'} onClick={toggleMax}>
          <Icon name={maximized ? 'restore' : 'maximize'} />
        </button>
      )}
    </div>
  )
}
