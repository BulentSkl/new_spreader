using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.ClientService.Outgoing
{
    public class BackOfficePosition
    {        
        public long AccountID { get; set; }      
        public string Market { get; set; }
        public string Symbol { get; set; }
        public decimal StartOfNet { get; set; }
        public decimal NetPosition { get; set; }
        public bool StartOfList { get; set; }    
    }
}
