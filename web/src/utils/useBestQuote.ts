import { useEffect, useState } from 'react'
import { onServerEvent, subscribeLadder, unsubscribeLadder } from '../api/hub'
import type { LadderLevel } from '../api/types'

export interface BestQuote {
  bid: number
  ask: number
}

/** Bir orderbook'un en iyi alış/satış fiyatı (ladder aboneliğiyle, canlı). orderbookId yoksa null. */
export function useBestQuote(orderbookId: number | null | undefined): BestQuote | null {
  const [q, setQ] = useState<BestQuote | null>(null)

  useEffect(() => {
    setQ(null)
    if (!orderbookId) return
    const bids = new Map<number, number>()
    const asks = new Map<number, number>()
    const apply = (m: Map<number, number>, levels: LadderLevel[]) => {
      for (const l of levels) {
        if (l.qty > 0) m.set(l.price, l.qty)
        else m.delete(l.price)
      }
    }
    const publish = () => {
      let bid = 0
      let ask = 0
      bids.forEach((_, p) => (bid = Math.max(bid, p)))
      asks.forEach((_, p) => (ask = ask === 0 ? p : Math.min(ask, p)))
      setQ((o) => (o && o.bid === bid && o.ask === ask ? o : { bid, ask }))
    }
    const offSnap = onServerEvent('ladderSnapshot', (s) => {
      if (s.orderbookId !== orderbookId) return
      bids.clear()
      asks.clear()
      apply(bids, s.bids)
      apply(asks, s.asks)
      publish()
    })
    const offDelta = onServerEvent('ladderDelta', (d) => {
      if (d.orderbookId !== orderbookId) return
      apply(bids, d.bids)
      apply(asks, d.asks)
      publish()
    })
    void subscribeLadder(orderbookId)
    return () => {
      offSnap()
      offDelta()
      void unsubscribeLadder(orderbookId)
    }
  }, [orderbookId])

  return q
}
