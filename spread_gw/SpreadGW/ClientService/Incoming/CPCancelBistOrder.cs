using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.ClientService.Incoming
{
    public class CPCancelBistOrder
    {
        public long AccountID { get; set; }
        public string OrderToken { get; set; }
        public string Channel { get; set; }
        public string Username { get; set; }
        public string Market { get; set; }
    }
}
