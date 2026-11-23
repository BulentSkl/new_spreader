namespace SpreadGW.Positions
{
    // Bir gerceklesmenin defterde kapattigi lot parcasi. SymbolPositionBook netlestirmeyi
    // yaparken uretir; gerceklesen K/Z kaydi (SymbolClosedPosition) bundan olusturulur.
    public class SymbolFillClose
    {
        public string Market { get; set; } = "";
        public string Symbol { get; set; } = "";

        // Kapanan lotun yonu (gerceklesmenin yonunun tersi).
        public string OpenSide { get; set; } = "";

        public long Qty { get; set; }
        public DateTime OpeningTime { get; set; }
        public decimal OpeningPrice { get; set; }
        public DateTime ClosingTime { get; set; }
        public decimal ClosingPrice { get; set; }
        public long ContractSize { get; set; }

        public double RealizedPL()
        {
            long multiplier = ContractSize > 0 ? ContractSize : 1;
            decimal diff = OpenSide == "B" ? ClosingPrice - OpeningPrice : OpeningPrice - ClosingPrice;
            return (double)(diff * Qty * multiplier);
        }
    }
}
