using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.ClientService.Incoming
{
    public class CPReplaceOrder
    {
        public string Username { get; set; }
        public long AccountID { get; set; }
        public string Market { get; set; }
        public string OrderToken { get; set; }
        public string Side { get; set; }
        public string Channel { get; set; }
        public long OrderBookID { get; set; }
        public int Price { get; set; }
        public int Qty { get; set; }       
    }
}
