using System.Collections.Concurrent;
using System.Text;

namespace SpreadGW.DB
{
    public class BIST_Order
    {
        public long OrderBookID { get; set; }
        public string Symbol { get; set; }
        public string OrderToken { get; set; }
        public string OrigOrderToken { get; set; }
        public string Channel { get; set; }
        public long TicketID { get; set; }        
        public long PairID { get; set; }
        public long AccountID { get; set; }
        public string AlgoRef { get; set; }
        public string Side { get; set; }
        public string ClientAccount { get; set; } = "";
        public long OrderID { get; set; } = 0;
        public long Quantity { get; set; }
        public long CumQty { get; set; }
        public long LeavesQty { get; set; }
        public decimal Price { get; set; }
        public decimal AvgPrice { get; set; }
        public long TimeInForce { get; set; }
        public long OrderState { get; set; }
        public string OrderStatus { get; set; } = "";
        public string Description { get; set; } = "";
        public long CancelReason { get; set; }
        public DateTime TimeStamp { get; set; }          
    }
}