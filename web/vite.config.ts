import react from '@vitejs/plugin-react'
import { defineConfig } from 'vite'

// Geliştirme: Vite (5173) → SpreadServer (https://localhost:7443) proxy.
// Prod: `npm run build` çıktısı doğrudan sunucunun wwwroot klasörüne yazılır.
const backend = process.env.SPREAD_BACKEND ?? 'https://localhost:7443'

export default defineConfig({
  plugins: [react()],
  server: {
    port: 5173,
    proxy: {
      '/api': { target: backend, secure: false, changeOrigin: true },
      '/hub': { target: backend, secure: false, changeOrigin: true, ws: true },
    },
  },
  build: {
    outDir: '../spread_gw/SpreadGW/wwwroot',
    emptyOutDir: true,
    chunkSizeWarningLimit: 2000,
  },
})
