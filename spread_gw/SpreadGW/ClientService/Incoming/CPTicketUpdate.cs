using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.ClientService.Incoming
{
    public class CPTicketUpdate
    {
        public long TicketID { get; set; }
        public long AccountID { get; set; }

        public long PairID { get; set; }
        public string Ticker { get; set; }
        public string Side { get; set; }
        public long Quantity { get; set; }
        public double Spread { get; set; }
        public string Owner { get; set; }
        public byte ExecType { get; set; }
        public string ExecParams { get; set; }
    }
}
