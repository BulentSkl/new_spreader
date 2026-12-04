// Sunucu DTO'ları (spread_gw/SpreadGW/Web/*.cs ile senkron tutulmalı)

export type Role = 'admin' | 'trader'

export interface AccountInfo {
  accountId: number
  accountName: string
}

export interface Me {
  userId: number
  userName: string
  role: Role
  shortCode: string | null
  accounts: AccountInfo[]
}

export interface PairTick {
  pairId: number
  spotBid: number
  spotAsk: number
  futureBid: number
  futureAsk: number
  bidSpreadMM: number
  askSpreadMM: number
  bidSpreadLM: number
  askSpreadLM: number
  bidYieldMM: number
  askYieldMM: number
  bidYieldLM: number
  askYieldLM: number
}

export interface PairRow {
  pairId: number
  pairType: number
  spotSymbol: string
  futureSymbol: string
  futureExpireDate: string | null
  daysToExpire: number
  spotOrderbookId: number
  futureOrderbookId: number
  last: PairTick
}

export interface SymbolInfo {
  orderbookId: number
  code: string
  productType: number
  contractSize: number
  priceMultiplier: number
  expireDate: string
  bid: number
  ask: number
}

export interface LayoutSummary {
  id: number
  name: string
  isDefault: boolean
  screenWidth: number | null
  screenHeight: number | null
  updatedAt: string
}

export interface LayoutDoc extends LayoutSummary {
  layout: unknown
}

// ---------------- Hesap olayları (spread_gw/SpreadGW/Web/Dtos.cs) ----------------

export interface Ticket {
  ticketId: number
  accountId: number
  pairId: number
  ticker: string
  side: 'Buy' | 'Sell' | string
  quantity: number
  cumQty: number
  leavesQty: number
  spread: number
  avgSpread: number
  timeStamp: string
  status: string
  owner: string
  reason: string
  execType: number
  execParams: string
}

export interface Order {
  orderBookId: number
  symbol: string
  orderToken: string
  origOrderToken: string
  channel: string
  ticketId: number
  pairId: number
  accountId: number
  side: string
  orderId: number
  quantity: number
  cumQty: number
  leavesQty: number
  price: number
  avgPrice: number
  timeInForce: number
  orderState: number
  orderStatus: string
  description: string
  cancelReason: number
  timeStamp: string
}

export interface PairPosition {
  pairId: number
  accountId: number
  futureQty: number
  spotQty: number
  avgSpread: number
  adjAvgSpread: number
  lastUpdate: string
  hasError: boolean
  errorMessage: string
}

export interface SymbolPosition {
  accountId: number
  symbol: string
  market: string
  side: string
  openQty: number
  avgPrice: number
}

export interface Margin {
  accountID: number
  accountName: string
  channelName: string
  overall: number
  cash: number
  t1Cash: number
  t2Cash: number
  used: number
  available: number
  withdrawableCash: number
  creditLimit: number
  creditAvailable: number
  intradayNet: number
  fundAmount: number
  apiConnected: boolean
  updateTime: string
}

export interface StopOrder {
  stopOrderId: number
  orderbookId: number
  side: string
  qty: number
  ruleType: number
  ruleValue: number
  status: number
  accountId: number
}

export interface LadderLevel {
  price: number
  qty: number
  count: number
}

export interface LadderSnapshot {
  orderbookId: number
  symbol: string
  upperLimit: number
  lowerLimit: number
  vwap: number
  bids: LadderLevel[]
  asks: LadderLevel[]
}

export interface LadderDelta {
  orderbookId: number
  vwap: number
  bids: LadderLevel[]
  asks: LadderLevel[]
}

export interface CommandResult {
  ok: boolean
  error: string | null
  id: number | null
}

export interface AccountSnapshot {
  accountId: number
  tickets: Ticket[]
  orders: Order[]
  pairPositions: PairPosition[]
  symbolPositions: SymbolPosition[]
  margins: Margin[]
  stopOrders: StopOrder[]
}

// ---------------- Admin: pair tanımları ----------------

export interface PairDefRow {
  pairId: number
  pairType: number
  spotOrderbookId: number
  spotSymbol: string
  futureOrderbookId: number
  futureSymbol: string
  futureExpireDate: string | null
  expired: boolean
  bookMissing: boolean
}

/** pairType 1 (vadeli↔vadeli) için spot* alanları yakın vadeli kontrattır */
export interface PairCandidate {
  pairType: number
  underlying: string
  spotOrderbookId: number
  spotSymbol: string
  spotExpireDate: string | null
  futureOrderbookId: number
  futureSymbol: string
  futureExpireDate: string
}

export interface SettleDateRow {
  expireDate: string
  settleDate: string | null
  contracts: number
  pairs: number
  past: boolean
}

export interface MissingSettleDate {
  expireDate: string
  suggested: string
  contracts: number
  pairs: number
}

export interface PairChangeResult {
  count: number
  engineNotified: boolean
  warning: string | null
}

export interface IndiceStockRow {
  id: number
  indiceName: string
  stockCode: string
  shares: number
}

export interface ImportIndiceStocksResult {
  inserted: number
  updated: number
  unchanged: number
  deleted: number
  engineNotified: boolean
  warning: string | null
}

/** Endeks tanımı; divisor tanımsızsa engine endeksi hesaplamaz */
export interface IndiceRow {
  indiceName: string
  divisor: number | null
  updatedAt: string | null
  updatedBy: string | null
  stocks: number
}

export interface IndiceChangeResult {
  count: number
  engineNotified: boolean
  warning: string | null
}

/**
 * Engine'de hesaplanan endeks: Σ(fiyat × pay adedi) / divisor.
 * missingBid/Ask > 0: o taraftaki bazı hisselerde fiyat yok, yedek fiyat (son işlem/referans) kullanıldı.
 * valid = false: divisor tanımsız ya da orderbook'u bulunamayan bileşen var.
 */
export interface IndexValue {
  name: string
  last: number
  bid: number
  ask: number
  mid: number
  divisor: number
  components: number
  unresolved: number
  missingBid: number
  missingAsk: number
  missingLast: number
  valid: boolean
  time: string
}
