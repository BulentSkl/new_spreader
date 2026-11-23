using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks
{
    public class MarginInfo
    {
        public long AccountID { get; set; }
        public string AccountName { get; set; }
        public string ChannelName { get; set; }

        public decimal Overall { get; set; }
        public decimal Cash { get; set; }
        public decimal T1Cash { get; set; }
        public decimal T2Cash { get; set; }
        public decimal Used { get; set; }
        public decimal StockDeliveryDeposit { get; set; }
        public decimal Available { get; set; }
        public decimal WithdrawableCash { get; set; }
        public decimal CreditLimit { get; set; }
        public decimal CreditAvailable { get; set; }
        public decimal IntradayNet { get; set; }
        public Decimal FundAmount { get; set; }
        public bool APIConnected { get; set; }
        public DateTime UpdateTime { get; set; }
    }
}
