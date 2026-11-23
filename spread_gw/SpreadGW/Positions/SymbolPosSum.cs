namespace SpreadGW.Positions
{
    public class SymbolPosSum
    {
        public long AccountID { get; set; }
        public string Symbol { get; set; }
        public string Market { get; set; }
        public string Side { get; set; }
        public long OpenQty { get; set; }
        public decimal AvgPrice { get; set; }
    }
}