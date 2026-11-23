
namespace SpreadGW.DB
{
    public class OHLC
    {
        public long PairID { get; set; }
        public string Frame { get; set; }
        public long Timestamp { get; set; }
        public double AOpen { get; set; }
        public double AHigh { get; set; }
        public double ALow { get; set; }
        public double AClose { get; set; }
        public double BOpen { get; set; }
        public double BHigh { get; set; }
        public double BLow { get; set; }
        public double BClose { get; set; }
        public double AYield { get; set; }
        public double BYield { get; set; }
        public int Volume { get; set; }

        public OHLC Clone()
        {
            return (OHLC)this.MemberwiseClone();
        }

        
    }
}