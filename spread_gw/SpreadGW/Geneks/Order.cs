using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks
{
    public class Order
    {
        public int ChannelID { get; set; }

        public string OrderID { get; set; }

        public string RefNo { get; set; }

        public string ClOrdID { get; set; }

        public string Symbol { get; set; }

        public Decimal Price { get; set; }

        public Decimal Qty { get; set; }

        public Decimal CumQty { get; set; }

        public Decimal LeavesQty { get; set; }

        public OrderSide Side { get; set; }

        public OrderType OrdType { get; set; }

        public OrderStatus OrdStatus { get; set; }

        public OrderTimeInForce TimeInForce { get; set; }

        public Decimal AvgPx { get; set; }

        public DateTime GTD { get; set; }

        public DateTime OrderTime { get; set; }

        public DateTime LastTransactTime { get; set; }

        public string Description { get; set; }

        public string Sender { get; set; }
    }
}
