using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.ClientService.Outgoing
{
    internal class SPManualOrderResponse
    {
        public string ToUser { get; set; }
        public string ClientRef { get; set; }
        public bool Sent { get; set; }
        public string Description { get; set; }
    }

}
