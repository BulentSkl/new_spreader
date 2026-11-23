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
  last: PairTick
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
