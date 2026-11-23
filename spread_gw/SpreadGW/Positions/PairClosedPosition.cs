using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Positions
{
    public class PairClosedPosition
    {
        public long PairID { get; set; }
        public long OpeningTicketID { get; set; }
        public long ClosingTicketID { get; set; }
        public string Side { get; set; }
        public DateTime OpeningTime { get; set; }
        public DateTime ClosingTime { get; set; }
        public double OpeningPrice { get; set; }
        public double ClosingPrice { get; set; }
        public long Qty { get; set; }
        public double PL { get; set; }
    }
}
