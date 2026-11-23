using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.ClientService
{
    public class CPManualOrder
    {
        public string Username { get; set; }
        public string Market { get; set; }
        public long PairID { get; set; }
        public string Side { get; set; }
        public long AccountID { get; set; }
        public long OrderbookID { get; set; }
        public int Price { get; set; }
        public int Qty { get; set; }
        public int OffHours { get; set; }
        public string OrderToken { get; set; }
    }
}
