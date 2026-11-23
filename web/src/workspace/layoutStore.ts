import { create } from 'zustand'
import type { DockviewApi, SerializedDockview } from 'dockview-react'
import { http } from '../api/http'
import type { LayoutDoc, LayoutSummary } from '../api/types'
import { normalizeLayout } from './normalizeLayout'
import { applyDefaultLayout } from './defaultLayout'

/*
 * Ekran düzeni saklama stratejisi
 * ------------------------------
 *  Sunucu  : kullanıcının isimli profilleri (ör. "Ofis 3 monitör", "Ev laptop"). Kalıcı ve her yerden erişilebilir.
 *  Tarayıcı: (1) bu cihazda en son hangi profilin açıldığı,
 *            (2) kaydedilmemiş değişikliklerin otomatik taslağı (sekme kapanırsa kaybolmasın).
 *  Cookie yerine localStorage: layout JSON'u cookie'nin 4 KB sınırını aşar ve her istekte gönderilmesine gerek yok.
 */

interface Draft {
  savedAt: string
  layout: SerializedDockview
}

const k = {
  lastProfile: (uid: number) => `sp.layout.last.${uid}`,
  draft: (uid: number, pid: number | null) => `sp.layout.draft.${uid}.${pid ?? 'new'}`,
}

function readJson<T>(key: string): T | null {
  try {
    const s = localStorage.getItem(key)
    return s ? (JSON.parse(s) as T) : null
  } catch {
    return null
  }
}
function writeJson(key: string, v: unknown) {
  try {
    localStorage.setItem(key, JSON.stringify(v))
  } catch {
    /* kota/özel mod: taslak kaydı opsiyonel */
  }
}
function remove(key: string) {
  try {
    localStorage.removeItem(key)
  } catch {
    /* yoksay */
  }
}

interface LayoutState {
  api: DockviewApi | null
  userId: number | null
  isAdmin: boolean
  profiles: LayoutSummary[]
  current: { id: number | null; name: string }
  dirty: boolean
  /** Kullanıcıya gösterilecek bilgi (ör. "farklı çözünürlükte kaydedildi") */
  notice: string | null
  busy: boolean

  attach: (api: DockviewApi, userId: number, isAdmin: boolean) => Promise<void>
  markDirty: () => void
  refreshProfiles: () => Promise<void>
  openProfile: (id: number) => Promise<void>
  save: () => Promise<void>
  saveAs: (name: string) => Promise<void>
  deleteProfile: (id: number) => Promise<void>
  setDefault: (id: number) => Promise<void>
  resetToDefault: () => void
  discardChanges: () => Promise<void>
  dismissNotice: () => void
}

let draftTimer: ReturnType<typeof setTimeout> | undefined
/** fromJSON sırasında tetiklenen layout değişikliklerini "kullanıcı değişikliği" saymamak için */
let suppressDirty = false

function containerSize(api: DockviewApi) {
  return { width: api.width || window.innerWidth, height: api.height || window.innerHeight }
}

export const useLayout = create<LayoutState>((set, get) => {
  function load(layout: SerializedDockview, info?: { screenWidth: number | null; screenHeight: number | null }) {
    const { api, isAdmin } = get()
    if (!api) return
    const { layout: fixed, changes } = normalizeLayout(layout, containerSize(api), isAdmin)

    const notes = [...changes]
    if (info?.screenWidth && info.screenHeight) {
      const dw = Math.abs(info.screenWidth - window.innerWidth) / info.screenWidth
      const dh = Math.abs(info.screenHeight - window.innerHeight) / info.screenHeight
      if (dw > 0.15 || dh > 0.15)
        notes.unshift(
          `Bu profil ${info.screenWidth}×${info.screenHeight} ekranda kaydedildi; ` +
            `${window.innerWidth}×${window.innerHeight} için oranlar korunarak ölçeklendi. ` +
            `Bu cihaza özel düzen için "Farklı kaydet" kullanabilirsiniz.`,
        )
    }

    suppressDirty = true
    try {
      api.fromJSON(fixed)
    } catch (e) {
      console.error('Layout yüklenemedi, varsayılana dönülüyor', e)
      api.clear()
      applyDefaultLayout(api, isAdmin)
      notes.unshift('Kayıtlı düzen okunamadı; varsayılan düzen açıldı.')
    } finally {
      // dockview değişiklik olaylarını asenkron birleştirerek gönderiyor
      setTimeout(() => (suppressDirty = false), 300)
    }
    set({ notice: notes.length ? notes.join(' ') : null })
  }

  function rememberProfile(id: number | null) {
    const uid = get().userId
    if (uid == null) return
    if (id == null) remove(k.lastProfile(uid))
    else writeJson(k.lastProfile(uid), id)
  }

  async function fetchDoc(id: number) {
    return http.get<LayoutDoc>(`/api/layouts/${id}`)
  }

  return {
    api: null,
    userId: null,
    isAdmin: false,
    profiles: [],
    current: { id: null, name: 'Varsayılan' },
    dirty: false,
    notice: null,
    busy: false,

    attach: async (api, userId, isAdmin) => {
      set({ api, userId, isAdmin })

      let profiles: LayoutSummary[] = []
      try {
        profiles = await http.get<LayoutSummary[]>('/api/layouts')
      } catch (e) {
        console.warn('Profiller alınamadı', e)
      }
      set({ profiles })

      // Öncelik: bu cihazda son açılan → kullanıcının varsayılanı → ilk profil → yerleşik varsayılan
      const lastId = readJson<number>(k.lastProfile(userId))
      const chosen =
        profiles.find((p) => p.id === lastId) ?? profiles.find((p) => p.isDefault) ?? profiles[0] ?? null

      const draft = readJson<Draft>(k.draft(userId, chosen?.id ?? null))

      if (chosen) {
        set({ current: { id: chosen.id, name: chosen.name } })
        // Kaydedilmemiş taslak sunucudaki sürümden yeniyse onu aç
        if (draft && new Date(draft.savedAt) > new Date(chosen.updatedAt)) {
          load(draft.layout)
          set({ dirty: true })
          return
        }
        try {
          const doc = await fetchDoc(chosen.id)
          load(doc.layout as SerializedDockview, doc)
        } catch {
          applyDefaultLayout(api, isAdmin)
        }
      } else if (draft) {
        load(draft.layout)
        set({ dirty: true })
      } else {
        suppressDirty = true
        applyDefaultLayout(api, isAdmin)
        setTimeout(() => (suppressDirty = false), 300)
      }
    },

    markDirty: () => {
      if (suppressDirty) return
      const { api, userId, current } = get()
      if (!api || userId == null) return
      if (!get().dirty) set({ dirty: true })
      clearTimeout(draftTimer)
      draftTimer = setTimeout(() => {
        writeJson(k.draft(userId, current.id), { savedAt: new Date().toISOString(), layout: api.toJSON() } satisfies Draft)
      }, 800)
    },

    refreshProfiles: async () => {
      set({ profiles: await http.get<LayoutSummary[]>('/api/layouts') })
    },

    openProfile: async (id) => {
      const { userId } = get()
      set({ busy: true })
      try {
        const doc = await fetchDoc(id)
        load(doc.layout as SerializedDockview, doc)
        set({ current: { id: doc.id, name: doc.name }, dirty: false })
        rememberProfile(doc.id)
        if (userId != null) remove(k.draft(userId, doc.id))
      } finally {
        set({ busy: false })
      }
    },

    save: async () => {
      const { current } = get()
      if (current.id == null) throw new Error('Önce profil adı verin (Farklı kaydet).')
      await get().saveAs(current.name)
    },

    saveAs: async (name) => {
      const { api, userId, current } = get()
      if (!api || userId == null) return
      set({ busy: true })
      try {
        const res = await http.post<{ id: number }>('/api/layouts', {
          name,
          layout: api.toJSON(),
          screenWidth: window.innerWidth,
          screenHeight: window.innerHeight,
        })
        remove(k.draft(userId, current.id))
        set({ current: { id: res.id, name }, dirty: false, notice: null })
        rememberProfile(res.id)
        await get().refreshProfiles()
      } finally {
        set({ busy: false })
      }
    },

    deleteProfile: async (id) => {
      const { userId, current } = get()
      await http.del(`/api/layouts/${id}`)
      if (userId != null) remove(k.draft(userId, id))
      if (current.id === id) {
        set({ current: { id: null, name: 'Varsayılan' }, dirty: true })
        rememberProfile(null)
      }
      await get().refreshProfiles()
    },

    setDefault: async (id) => {
      await http.post(`/api/layouts/${id}/default`)
      await get().refreshProfiles()
    },

    resetToDefault: () => {
      const { api, isAdmin } = get()
      if (!api) return
      api.clear()
      applyDefaultLayout(api, isAdmin)
      set({ dirty: true, notice: null })
    },

    discardChanges: async () => {
      const { current, userId } = get()
      if (userId != null) remove(k.draft(userId, current.id))
      if (current.id != null) await get().openProfile(current.id)
      else {
        get().resetToDefault()
        set({ dirty: false })
      }
    },

    dismissNotice: () => set({ notice: null }),
  }
})
