namespace SpreadGW
{
    public class Symbol
    {
        public string Code { get; set; }
        public long OrderBookID { get; set; }
        public long UnderOrderBookID { get; set; }
        public DateTime ExpireDate { get; set; }
        public string MonthCode { get; set; }
        public decimal Bid { get; set; }
        public long BidSize { get; set; }
        public decimal Ask { get; set; }
        public long AskSize { get; set; }
        public long ProductType { get; set; }
        public long ContractSize { get; set; }

        public Decimal PriceMultiplier { get; set; }
    }
}