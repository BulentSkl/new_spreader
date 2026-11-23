using SpreadGW.ClientService.Outgoing;
using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW
{
    public class SpreadPair
    {
        public long PairID { get; set; }
        public SpreadCalcType CalcType { get; set; }
        public string SpotTicker { get; set; }
        public string FutureSymCode { get; set; }
        public int DaysToExpire { get; set; }
        public string UnderliyingSec { get; set; }
        public Symbol SpotSymbol { get; set; }
        public Symbol FutureSymbol { get; set; }
        public decimal SpotBid { get; set; }
        public decimal SpotAsk { get; set; }
        public decimal FutureBid { get; set; }
        public decimal FutureAsk { get; set; }        
        public double BidSpread_MM { get; set; }
        public double AskSpread_MM { get; set; }
        public double BidSpread_LM { get; set; }
        public double AskSpread_LM { get; set; }
        public double BidYield_LM { get; set; }
        public double AskYield_LM { get; set; }
        public double BidYield_MM { get; set; }
        public double AskYield_MM { get; set; }
        public long PairType { get; set; }

        public object calc_lock = new object();

        public SpreadPair(long pair_id, Symbol spot_symbol, Symbol future_symbol,  int days_to_expire)
        {
            try
            {
                PairID = pair_id;
                SpotSymbol = spot_symbol;
                FutureSymbol = future_symbol;
               
                SpotTicker = spot_symbol.Code;
                FutureSymCode = future_symbol.Code;
                DaysToExpire = days_to_expire;
            }
            catch (Exception) { }
        }

        public Struct_Pair ToStruct()
        {
            Struct_Pair pair = new Struct_Pair
            {
                PairID = PairID,
                CalcType = (byte)CalcType,
                SpotTicker = SpotTicker,
                FutureSymbol = FutureSymCode,
                SpotBid = SpotBid,
                SpotAsk = SpotAsk,
                AskSpread_LM = AskSpread_LM,
                AskSpread_MM = AskSpread_MM,
                AskYield_LM = AskYield_LM,
                AskYield_MM = AskYield_MM,
                BidSpread_LM = BidSpread_LM,
                BidSpread_MM = BidSpread_MM,
                BidYield_LM = BidYield_LM,
                BidYield_MM = BidYield_MM,
                FutureAsk = FutureAsk,
                FutureBid = FutureBid,
            };
            return pair;
        }
    }
}
