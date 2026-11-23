using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.ClientService.Outgoing
{
    public class SymBackOfficePos
    {
        public string Market { get; set; }
        public string Symbol { get; set; }
        public int NetPos { get; set; }
        public int Flag { get; set; } //0 = start, 1 = end
    }
}
