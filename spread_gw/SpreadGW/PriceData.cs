using System;
using System.Collections.Generic;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW
{
    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct PriceData
    {
        public long OrderBookID;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)]
        public string Symbol;
        public decimal BidPrice;
        public decimal AskPrice;
        public long BidSize;
        public long AskSize;
    }
}
