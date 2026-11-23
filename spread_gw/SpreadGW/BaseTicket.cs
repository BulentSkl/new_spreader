
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Diagnostics;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW
{
    public class BaseTicket
    {
        public long TicketID { get; set; }
        public long AccountID { get; set; }
        public long PairID { get; set; }
        public string Ticker { get; set; }
        public string PairCode { get; set; }
        public string Side { get; set; }
        public long Quantity { get; set; }
        public long CumQty { get; set; }
        public long LeavesQty { get; set; }
        public double Spread { get; set; }
        public double AvgSpread { get; set; }
        public DateTime TimeStamp { get; set; }
        public string Status { get; set; }
        public string PrevStatus { get; set; }
        public string Owner { get; set; }
        public string Reason { get; set; } = "";
        public DateTime FutExecReceiveTime { get; set; }
        public DateTime SpotSentTime { get; set; }
        public DateTime SpotAcceptTime { get; set; }
        public ExecutionType ExecType { get; set; }
        public string ExecParams { get; set; }  
    }
}
