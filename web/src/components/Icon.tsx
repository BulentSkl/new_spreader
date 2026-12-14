// Küçük, bağımlılıksız ikon seti (stroke tabanlı, currentColor)
const paths: Record<string, string> = {
  plus: 'M12 5v14M5 12h14',
  float: 'M4 8h10v10H4zM8 4h12v12',
  dock: 'M4 4h16v16H4zM4 12h16',
  popout: 'M14 4h6v6M20 4l-8 8M18 14v6H4V6h6',
  maximize: 'M4 9V4h5M20 9V4h-5M4 15v5h5M20 15v5h-5',
  restore: 'M9 4v5H4M15 4v5h5M9 20v-5H4M15 20v-5h5',
  chevron: 'M6 9l6 6 6-6',
  layout: 'M4 4h16v16H4zM4 10h16M10 10v10',
  user: 'M12 12a4 4 0 100-8 4 4 0 000 8zM4 20a8 8 0 0116 0',
  logout: 'M15 4h4v16h-4M10 8l-4 4 4 4M6 12h10',
  close: 'M6 6l12 12M18 6L6 18',
  save: 'M5 4h11l3 3v13H5zM8 4v5h7V4M8 20v-6h8v6',
  info: 'M12 8h.01M11 12h1v5h1M12 21a9 9 0 100-18 9 9 0 000 18z',
  check: 'M5 12l5 5 9-10',
  search: 'M11 18a7 7 0 100-14 7 7 0 000 14zM20 20l-4-4',
}

export function Icon({ name, size = 14 }: { name: keyof typeof paths | string; size?: number }) {
  return (
    <svg width={size} height={size} viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth={1.8}
      strokeLinecap="round" strokeLinejoin="round" aria-hidden="true">
      <path d={paths[name] ?? ''} />
    </svg>
  )
}
