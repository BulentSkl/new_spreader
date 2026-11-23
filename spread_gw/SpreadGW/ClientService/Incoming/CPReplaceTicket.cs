using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.ClientService.Incoming
{
    public class CPReplaceTicket
    {
        public long TicketID { get; set; }
        public long AccountID { get; set; }

        public double Spread { get; set; }
        public string Sender { get; set; }
    }
}
