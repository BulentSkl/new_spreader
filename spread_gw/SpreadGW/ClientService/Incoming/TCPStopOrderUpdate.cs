
namespace SpreadGW.ClientService
{
    public class TCPStopOrderUpdate
    {
        public long stop_order_id;
        public long orderbook_id;
        public string side;
        public int qty;
        public int rule_type;
        public decimal rule_value;
        public int status;
        public int account_id;
    }
}