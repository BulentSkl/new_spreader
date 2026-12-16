import type { DragEvent } from 'react'

/**
 * Pair sürükle-bırak (Market View / Pair List → Spread Chart).
 * Tarayıcının yerel sürükleme verisi kullanılır; tip özel olduğu için başka bırakma hedefleri etkilenmez.
 */
export const PAIR_DRAG_TYPE = 'application/x-spread-pair'

export function pairDragStart(e: DragEvent, pairId: number, label: string) {
  e.dataTransfer.setData(PAIR_DRAG_TYPE, String(pairId))
  e.dataTransfer.setData('text/plain', label)
  e.dataTransfer.effectAllowed = 'copy'
}

export const hasPairDrag = (e: DragEvent) => e.dataTransfer.types.includes(PAIR_DRAG_TYPE)

export function pairFromDrop(e: DragEvent): number | null {
  const v = Number(e.dataTransfer.getData(PAIR_DRAG_TYPE))
  return Number.isFinite(v) && v > 0 ? v : null
}
