namespace SpreadGW.Positions
{
    // Hesabin sembol bazli acik pozisyon lotu (symbolopenpositions tablosu).
    //
    // PairID tasimaz: bir hesabin semboldeki gercek pozisyonu, o sembolun pair'ler arasindaki
    // dagilimindan bagimsizdir. Pair kirilimi canli akista Exch_execution.PairID uzerinden
    // ayrica islenir; bu defter yalnizca kurumdaki net pozisyonu temsil eder.
    public class SymbolOpenPosition
    {
        public string PosID { get; set; } = "";
        public long AccountID { get; set; }
        public string Market { get; set; } = "";
        public string Symbol { get; set; } = "";
        public string Side { get; set; } = "";

        public DateTime OpeningTime { get; set; }
        public decimal OpeningPrice { get; set; }
        public long Qty { get; set; }
        public long OpenQuantity { get; set; }
        public long ContractSize { get; set; }
    }
}
