using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks
{
    public class Position
    {        
        public string Symbol { get; set; }
        public decimal StartOfDayLong { get; set; }
        public decimal StartOfDayShort { get; set; }
        public decimal StartOfDayCost { get; set; }
        public decimal NetPosition { get; set; }
        public decimal Cost { get; set; }
        public bool StartOfList { get; set; }    
    }
}
