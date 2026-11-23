namespace SpreadGW.Positions
{
    public class PairOpenPosition
    {
        public string PosID { get; set; }
        public long TicketID { get; set; }
        public long PairID { get; set; }
        public DateTime OpeningTime { get; set; }
        public decimal OpeningPrice { get; set; }
        public string Side { get; set; }
        public long Qty { get; set; }
        public long OpenQuantity { get; set; }
    }
}