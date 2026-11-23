import { create } from 'zustand'

export type ConnStatus = 'disconnected' | 'connecting' | 'connected' | 'reconnecting'

interface ConnectionState {
  status: ConnStatus
  /** Engine'den gelen piyasa saati (saniye); Gateway kapalıysa null. */
  marketTime: number | null
  setStatus: (s: ConnStatus) => void
  setMarketTime: (t: number | null) => void
}

export const useConnection = create<ConnectionState>((set) => ({
  status: 'disconnected',
  marketTime: null,
  setStatus: (status) => set({ status }),
  setMarketTime: (marketTime) => set({ marketTime }),
}))
