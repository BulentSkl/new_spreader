using System.Text;

namespace SpreadGW.DB
{
    public class BIST_Execution
    {
        public string OrderToken { get; set; }
        public long OrderID { get; set; }
        public long TicketID { get; set; }
        public long PairID { get; set; }
        public long AccountID { get; set; }
        public long OrderBookID { get; set; }
        public string Symbol { get; set; }
        public long Qty { get; set; }
        public decimal Price { get; set; }
        public string MatchID { get; set; }
        public DateTime TimeStamp { get; set; }
        public string Side { get; set; } = "";
        public string Market { get; set; } = "";
        public long ContractSize { get; set; }       
    }
}