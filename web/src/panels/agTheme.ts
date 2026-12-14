import { AllCommunityModule, ModuleRegistry, colorSchemeVariable, provideGlobalGridOptions, themeQuartz } from 'ag-grid-community'

ModuleRegistry.registerModules([AllCommunityModule])

// Sayısal kolon tipi: `type: 'numeric'`. Yerleşik 'rightAligned' hizalamayı cellClass ile verir ve
// kolonlardaki kendi cellClass'ımız ('num', K/Z rengi vb.) onu ezdiği için değerler solda kalıyordu;
// burada hizalama cellClassRules ile verilir (cellClass ile çakışmaz).
// Değeri 0 olan sayısal hücreler soluk (--t4) ve dolgusuz gösterilir (TT görünümü A4).
provideGlobalGridOptions({
  columnTypes: {
    numeric: {
      headerClass: 'ag-right-aligned-header',
      cellClassRules: { 'ag-right-aligned-cell': () => true, 'cell-zero': (p) => p.value === 0 },
    },
  },
})

/**
 * theme.css token'larıyla uyumlu AG Grid teması (CSS değişkenlerini doğrudan kullanır).
 * Açık/koyu mod body[data-ag-theme-mode] ile tema seçiminden gelir (stores/theme.ts).
 */
export const gridTheme = themeQuartz.withPart(colorSchemeVariable).withParams({
  backgroundColor: 'var(--sp-surface)',
  foregroundColor: 'var(--sp-text)',
  chromeBackgroundColor: 'var(--sp-surface-2)',
  headerBackgroundColor: 'var(--sp-surface-2)',
  headerTextColor: 'var(--sp-text-muted)',
  borderColor: 'var(--sp-border)',
  accentColor: 'var(--sp-accent)',
  rowHoverColor: 'var(--sp-surface-3)',
  // "Değer değişti" yanması: mavi/kırmızıyla karışmasın diye nötr gri
  valueChangeValueHighlightBackgroundColor: 'var(--hv)',
  selectedRowBackgroundColor: 'var(--sel)',
  inputBackgroundColor: 'var(--sp-input)',
  menuBackgroundColor: 'var(--mn)',
  borderRadius: 2,
  wrapperBorderRadius: 0,
  oddRowBackgroundColor: 'var(--sp-surface)',
  fontFamily: 'var(--sp-font)',
  fontSize: 13,
  headerFontSize: 12,
  headerFontWeight: 500,
  rowHeight: 26,
  headerHeight: 25,
  spacing: 4,
  cellHorizontalPadding: 8,
  wrapperBorder: false,
  columnBorder: false,
  rowBorder: { color: 'var(--sp-border)', width: 1, style: 'solid' },
})
