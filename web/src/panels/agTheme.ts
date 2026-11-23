import { AllCommunityModule, ModuleRegistry, colorSchemeDark, provideGlobalGridOptions, themeQuartz } from 'ag-grid-community'

ModuleRegistry.registerModules([AllCommunityModule])

// Sayısal kolon tipi: `type: 'numeric'`. Yerleşik 'rightAligned' hizalamayı cellClass ile verir ve
// kolonlardaki kendi cellClass'ımız ('num', K/Z rengi vb.) onu ezdiği için değerler solda kalıyordu;
// burada hizalama cellClassRules ile verilir (cellClass ile çakışmaz).
provideGlobalGridOptions({
  columnTypes: {
    numeric: { headerClass: 'ag-right-aligned-header', cellClassRules: { 'ag-right-aligned-cell': () => true } },
  },
})

/** theme.css token'larıyla uyumlu AG Grid teması (CSS değişkenlerini doğrudan kullanır). */
export const gridTheme = themeQuartz.withPart(colorSchemeDark).withParams({
  backgroundColor: 'var(--sp-surface)',
  foregroundColor: 'var(--sp-text)',
  chromeBackgroundColor: 'var(--sp-surface-2)',
  headerBackgroundColor: 'var(--sp-surface-2)',
  headerTextColor: 'var(--sp-text-muted)',
  borderColor: 'var(--sp-border)',
  accentColor: 'var(--sp-accent)',
  rowHoverColor: 'var(--sp-surface-3)',
  oddRowBackgroundColor: 'var(--sp-surface)',
  fontFamily: 'var(--sp-font)',
  fontSize: 12,
  headerFontSize: 11,
  headerFontWeight: 600,
  rowHeight: 26,
  headerHeight: 30,
  spacing: 4,
  cellHorizontalPadding: 8,
  wrapperBorder: false,
  wrapperBorderRadius: 0,
  columnBorder: false,
  rowBorder: { color: 'var(--sp-border)', width: 1, style: 'solid' },
})
