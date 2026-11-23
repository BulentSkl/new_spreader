using System;
using System.Collections.Generic;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.ClientService.Outgoing
{

    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    public struct Struct_Pair
    {
        public long PairID;
        public byte CalcType;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 20)]
        public string SpotTicker; 
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 20)]
        public string FutureSymbol;
        public decimal SpotBid;
        public decimal SpotAsk;
        public decimal FutureBid;
        public decimal FutureAsk;

        public double BidSpread_MM;
        public double AskSpread_MM;
        public double BidSpread_LM;
        public double AskSpread_LM;
        public double BidYield_LM;
        public double AskYield_LM;
        public double BidYield_MM;
        public double AskYield_MM;

    }
}
