import { StrictMode } from 'react'
import { createRoot } from 'react-dom/client'
import 'dockview-react/dist/styles/dockview.css'
import '@fontsource/roboto/400.css'
import '@fontsource/roboto/500.css'
import '@fontsource/roboto/600.css'
import './styles/tt-themes.css'
import './styles/theme.css'
import './styles/app.css'
import App from './App'
import './stores/theme' // kayıtlı temayı ilk boyamadan önce uygular

createRoot(document.getElementById('root')!).render(
  <StrictMode>
    <App />
  </StrictMode>,
)
