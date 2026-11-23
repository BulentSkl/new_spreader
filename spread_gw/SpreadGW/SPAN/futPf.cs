using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.SPAN
{
    public class futPf
    {
        public string pfCode { get; set; }
        public string valueMeth { get; set; }
        public string priceMeth { get; set; }
        public string setlMeth { get; set; }
        public List<fut> futs = new List<fut>();
    }
}
