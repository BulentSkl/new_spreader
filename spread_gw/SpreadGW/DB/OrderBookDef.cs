namespace SpreadGW.DB
{
    public class OrderBookDef
    {
        public long OrderBookID { get; set; }
        public string Symbol { get; set; }
        public string LongName { get; set; }
        public string UnderliyingSec { get; set; }

        public DateTime ExpireDate { get; set; }
        public long Product { get; set; }
        public long DecimalInPrice { get; set; }
        public bool IsSpreadTicker{ get; set; }
        public long ContractSize { get; internal set; }
    }
}