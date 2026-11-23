import { create } from 'zustand'

export type NotifyKind = 'info' | 'success' | 'warning' | 'error'

export interface Notification {
  id: number
  kind: NotifyKind
  title: string
  detail?: string
}

interface NotifyState {
  items: Notification[]
  dismiss: (id: number) => void
}

let seq = 0

export const useNotify = create<NotifyState>((set) => ({
  items: [],
  dismiss: (id) => set((s) => ({ items: s.items.filter((n) => n.id !== id) })),
}))

/** Sağ altta kısa bildirim gösterir (hatalar daha uzun kalır). */
export function notify(kind: NotifyKind, title: string, detail?: string) {
  const id = ++seq
  useNotify.setState((s) => ({ items: [...s.items.slice(-4), { id, kind, title, detail }] }))
  setTimeout(() => useNotify.getState().dismiss(id), kind === 'error' ? 8000 : 3500)
}
