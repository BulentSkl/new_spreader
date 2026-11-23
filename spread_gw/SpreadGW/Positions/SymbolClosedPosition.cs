namespace SpreadGW.Positions
{
    public class SymbolClosedPosition
    {
        public string Symbol { get; set; }
        public string Market { get; set; }
        public long PairID { get; set; }
        public long AccountID { get; set; }
        public string Side { get; set; }
        public DateTime OpeningTime { get; set; }
        public DateTime ClosingTime { get; set; }
        public double OpeningPrice { get; set; }
        public double ClosingPrice { get; set; }
        public long Qty { get; set; }
        public double PL { get; set; }
    }
}