namespace SpreadGW.ClientService
{
    public enum RVTSides
    {
        Buy = 0,
        Sell = 1
    }
    public class RVTParameters
    {
        public long lbookid { get; set; }
        public long rbookid { get; set; }
        public double ratio { get; set; }
        public string side { get; set; }
        public long amount { get; set; }
        public long qty { get; set; }
    }
}