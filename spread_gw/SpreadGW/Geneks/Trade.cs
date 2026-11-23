using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks
{
    public class Trade
    {
        public int ChannelID { get; set; }

        public string TradeChannel { get; set; }

        public string Symbol { get; set; }

        public string MatchID { get; set; }

        public string OrderID { get; set; }

        public string RefNo { get; set; }

        public Decimal Price { get; set; }

        public Decimal Qty { get; set; }

        public OrderSide Side { get; set; }

        public DateTime TradeTime { get; set; }
    }
}
