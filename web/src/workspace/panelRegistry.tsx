import type { FunctionComponent } from 'react'
import type { IDockviewPanelProps } from 'dockview-react'
import { MarketView } from '../panels/MarketView'
import { Placeholder } from '../panels/Placeholder'
import { Trader } from '../panels/Trader'
import { OMS } from '../panels/OMS'
import { Positions } from '../panels/Positions'
import { AccSummary } from '../panels/AccSummary'
import { PairList } from '../panels/PairList'
import { SettleDates } from '../panels/SettleDates'
import { IndiceStocks } from '../panels/IndiceStocks'
import { IndexArb } from '../panels/IndexArb'
import { Ladder } from '../panels/Ladder'
import { OneClick } from '../panels/OneClick'
import { SpreadChart } from '../panels/SpreadChart'

export interface PanelDef {
  /** dockview component id; layout JSON'una yazılır — değiştirilmemeli */
  id: string
  title: string
  category: 'Piyasa' | 'İşlem' | 'Pozisyon' | 'Bot' | 'Tanımlar'
  component: FunctionComponent<IDockviewPanelProps>
  /** Birden fazla örneği açılabilir mi (ör. farklı pair'ler için birden çok grafik) */
  multi: boolean
  adminOnly?: boolean
  /** Henüz taşınmadı: hangi fazda geleceği */
  plannedPhase?: number
  minimumWidth?: number
  minimumHeight?: number
}

const ph = (phase: number) => ({ component: Placeholder, plannedPhase: phase })

/**
 * WinForms client'taki panel tipleri (PanelContentManager) ile birebir eşleşir.
 * Yeni panel eklemek için buraya bir satır eklemek yeterli.
 */
export const PANELS: PanelDef[] = [
  { id: 'MarketView', title: 'Market View', category: 'Piyasa', component: MarketView, multi: true, minimumWidth: 320, minimumHeight: 160 },
  { id: 'SpreadChart', title: 'Spread Chart', category: 'Piyasa', component: SpreadChart, multi: true, minimumWidth: 360, minimumHeight: 200 },
  { id: 'Ladder', title: 'Ladder', category: 'Piyasa', component: Ladder, multi: true, minimumWidth: 300, minimumHeight: 200 },

  { id: 'SpreadTrader', title: 'Trader', category: 'İşlem', component: Trader, multi: true, minimumWidth: 420 },
  { id: 'OneClick', title: 'One-Click', category: 'İşlem', component: OneClick, multi: true, minimumWidth: 340, minimumHeight: 220 },
  { id: 'OMS', title: 'OMS / Tickets', category: 'İşlem', component: OMS, multi: true, minimumWidth: 360 },
  { id: 'StopOrders', title: 'Stop Orders', category: 'İşlem', multi: false, ...ph(4) },
  { id: 'RepExecutions', title: 'Execution Report', category: 'İşlem', multi: false, ...ph(5) },

  { id: 'Positions', title: 'Positions', category: 'Pozisyon', component: Positions, multi: true, minimumWidth: 360 },
  { id: 'AccSummary', title: 'Account Summary', category: 'Pozisyon', component: AccSummary, multi: false, minimumWidth: 260 },

  { id: 'IndexArb', title: 'Index Arb', category: 'Bot', component: IndexArb, multi: false, minimumWidth: 520, minimumHeight: 240 },
  { id: 'BotJobs', title: 'Bots / Jobs', category: 'Bot', multi: false, ...ph(5) },
  { id: 'FRABots', title: 'FRA Bots', category: 'Bot', multi: false, ...ph(5) },
  { id: 'RVTRatios', title: 'RVT Ratios', category: 'Bot', multi: false, ...ph(5) },

  { id: 'PairGroups', title: 'Pair Groups', category: 'Tanımlar', multi: false, ...ph(5) },
  { id: 'PairList', title: 'Pairs', category: 'Tanımlar', component: PairList, multi: false, adminOnly: true, minimumWidth: 420 },
  { id: 'SettleDates', title: 'Settle Dates', category: 'Tanımlar', component: SettleDates, multi: false, adminOnly: true, minimumWidth: 360 },
  { id: 'IndiceStocks', title: 'Index Stocks', category: 'Tanımlar', component: IndiceStocks, multi: false, adminOnly: true, minimumWidth: 420 },
]

export const PANEL_MAP: Record<string, PanelDef> = Object.fromEntries(PANELS.map((p) => [p.id, p]))

/** dockview `components` prop'u */
export const DOCK_COMPONENTS: Record<string, FunctionComponent<IDockviewPanelProps>> = Object.fromEntries(
  PANELS.map((p) => [p.id, p.component]),
)

export function visiblePanels(isAdmin: boolean) {
  return PANELS.filter((p) => !p.adminOnly || isAdmin)
}
