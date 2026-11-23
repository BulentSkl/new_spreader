using SpreadGW.DB;

namespace SpreadGW.Positions
{
    public class PairPosition
    {
        public long PairID { get; set; }
        public long AccountID { get; set; }

        public long Future_Quantity { get; set; }
        public long Spot_Quantity { get; set; }

        public double AvgSpread { get; set; }
        public double AdjAvgSpread { get; set; }
        public DateTime LastUpdate { get; set; }
        
        public int HasError { get; set; }
        public string ErrorMessage { get; set; }

        public void UpdatePosition(bool isFuture, string side, long qty)
        {
            long pos_effect = side == "B" ? qty : -qty;
            if (isFuture)
                Future_Quantity += pos_effect;
            else
                Spot_Quantity += pos_effect;

            LastUpdate = DateTime.Now;
        }


    }
}