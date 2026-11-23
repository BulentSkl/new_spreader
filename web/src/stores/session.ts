import { create } from 'zustand'
import { http, HttpError, setUnauthorizedHandler } from '../api/http'
import type { Me } from '../api/types'
import { startHub, stopHub } from '../api/hub'

interface SessionState {
  me: Me | null
  /** Uygulama açılışında mevcut cookie kontrol ediliyor mu */
  checking: boolean
  check: () => Promise<void>
  login: (userName: string, password: string) => Promise<void>
  logout: () => Promise<void>
  isAdmin: () => boolean
}

export const useSession = create<SessionState>((set, get) => ({
  me: null,
  checking: true,

  check: async () => {
    try {
      const me = await http.get<Me>('/api/auth/me')
      set({ me })
      void startHub()
    } catch (e) {
      if (!(e instanceof HttpError && e.status === 401)) console.warn('Oturum kontrolü başarısız', e)
      set({ me: null })
    } finally {
      set({ checking: false })
    }
  },

  login: async (userName, password) => {
    const me = await http.post<Me>('/api/auth/login', { userName, password })
    set({ me })
    void startHub()
  },

  logout: async () => {
    try {
      await http.post('/api/auth/logout')
    } finally {
      await stopHub()
      set({ me: null })
    }
  },

  isAdmin: () => get().me?.role === 'admin',
}))

// Herhangi bir API çağrısı 401 dönerse (cookie süresi doldu vb.) login ekranına dön.
setUnauthorizedHandler(() => {
  if (useSession.getState().me) {
    void stopHub()
    useSession.setState({ me: null })
  }
})
