using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks
{
    public class Portfolio
    {
        public int ChannelID { get; set; }
        public string Symbol { get; set; }
        public string SymbolType { get; set; }
        public decimal Qty { get; set; }
        public decimal Cost { get; set; }
        public decimal LastPrice { get; set; }
        public decimal Amount { get; set; }
        public decimal PL { get; set; }
        public decimal DayPL { get; set; }
    }
}
