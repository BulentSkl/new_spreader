import { useEffect, useState } from 'react'
import { onReconnected, onServerEvent, subscribeLadder, unsubscribeLadder } from '../api/hub'
import type { LadderLevel } from '../api/types'

export interface LadderLevelState {
  qty: number
  count: number
}

/** Canlı derinlik. Anahtarlar tam sayı fiyat (fiyat × çarpan) — ondalık karşılaştırma hatası olmasın. */
export interface LadderState {
  orderbookId: number
  bids: Map<number, LadderLevelState>
  asks: Map<number, LadderLevelState>
  /** Gerçek fiyat; 0 = bilinmiyor */
  upper: number
  lower: number
  vwap: number
  bestBid: number
  bestAsk: number
  /** Her değişimde artar (React yeniden çizimi için) */
  version: number
}

/**
 * Ladder aboneliği: snapshot + delta. Güncellemeler kare başına bir kez yayınlanır.
 * mult: fiyatı tam sayıya çeviren çarpan (ör. 3 ondalık için 1000).
 */
export function useLadder(orderbookId: number | null | undefined, mult: number): LadderState | null {
  const [state, setState] = useState<LadderState | null>(null)

  useEffect(() => {
    setState(null)
    if (!orderbookId || !(mult > 0)) return
    const key = (p: number) => Math.round(p * mult)
    const s: LadderState = {
      orderbookId,
      bids: new Map(),
      asks: new Map(),
      upper: 0,
      lower: 0,
      vwap: 0,
      bestBid: 0,
      bestAsk: 0,
      version: 0,
    }
    let ready = false
    let frame = 0
    const apply = (m: Map<number, LadderLevelState>, levels: LadderLevel[]) => {
      for (const l of levels) {
        if (l.qty > 0) m.set(key(l.price), { qty: l.qty, count: l.count })
        else m.delete(key(l.price))
      }
    }
    const publish = () => {
      if (frame) return
      frame = requestAnimationFrame(() => {
        frame = 0
        let bid = 0
        let ask = 0
        s.bids.forEach((_, p) => (bid = Math.max(bid, p)))
        s.asks.forEach((_, p) => (ask = ask === 0 ? p : Math.min(ask, p)))
        s.bestBid = bid / mult
        s.bestAsk = ask / mult
        s.version++
        setState({ ...s })
      })
    }
    const offSnap = onServerEvent('ladderSnapshot', (snap) => {
      if (snap.orderbookId !== orderbookId) return
      ready = true
      s.bids.clear()
      s.asks.clear()
      apply(s.bids, snap.bids)
      apply(s.asks, snap.asks)
      s.upper = snap.upperLimit
      s.lower = snap.lowerLimit
      s.vwap = snap.vwap
      publish()
    })
    const offDelta = onServerEvent('ladderDelta', (d) => {
      if (d.orderbookId !== orderbookId || !ready) return // snapshot'sız delta anlamsız
      apply(s.bids, d.bids)
      apply(s.asks, d.asks)
      if (d.vwap) s.vwap = d.vwap
      publish()
    })
    // Yeniden bağlanınca hub aboneliği yeniler; snapshot gelene kadar delta yok sayılır
    const offRe = onReconnected(() => (ready = false))
    void subscribeLadder(orderbookId)
    return () => {
      offSnap()
      offDelta()
      offRe()
      if (frame) cancelAnimationFrame(frame)
      void unsubscribeLadder(orderbookId)
    }
  }, [orderbookId, mult])

  return state
}

export interface TickBand {
  from: number
  to: number
  tick: number
}

/**
 * Tavandan tabana fiyat ızgarası (tam sayı fiyatlar, büyükten küçüğe).
 * Kademe tablosu yoksa en küçük fiyat adımı (1 / mult) yerine derinlikteki fiyatların ortak adımı kullanılır.
 */
export function buildPriceGrid(lower: number, upper: number, bands: TickBand[], mult: number, fallbackStep: number): number[] {
  const lo = Math.round(lower * mult)
  const hi = Math.round(upper * mult)
  if (!(lo > 0) || !(hi >= lo)) return []
  const ib = bands
    .map((b) => ({ from: Math.round(b.from * mult), to: Math.round(b.to * mult), tick: Math.round(b.tick * mult) }))
    .filter((b) => b.tick > 0)
    .sort((a, b) => a.from - b.from)
  const tickAt = (p: number) => ib.find((b) => p >= b.from && p <= b.to)?.tick ?? (ib.length ? 0 : fallbackStep)
  const out: number[] = []
  let p = lo
  // Güvenlik sınırı: aşırı geniş aralıkta tarayıcıyı kilitleme
  while (p <= hi && out.length < 100_000) {
    out.push(p)
    let t = tickAt(p)
    if (!(t > 0)) {
      // Tablo bu fiyatı kapsamıyor: bir sonraki bandın başına atla
      const next = ib.find((b) => b.from > p)
      if (!next) break
      p = next.from
      continue
    }
    let n = p + t
    // Band değiştiyse yeni adımın katına hizala
    t = tickAt(n)
    if (t > 0 && n % t !== 0) n = Math.ceil(n / t) * t
    p = n
  }
  return out.reverse()
}
