using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.ClientService.Incoming
{
    public class CPAddManualExecution
    {
        public string Pair { get; set; }
        public string Symbol { get; set; }  
        public string Market { get; set; }
        public int Qty { get; set; }
        public decimal Price { get; set; }
        public string Side { get; set; }
        public DateTime ExecTime { get; set; }
    }
}
