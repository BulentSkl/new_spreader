namespace SpreadGW.DB
{
    public class PairDef
    {
        public long PairID { get; set; }
        public long SpotOBookID { get; set; }
        public string SpotSymbol { get; set; }
        public long FutureOBookID { get; set; }
        public string FutureSymbol { get; set; }
        public long PairType { get; set; }
        public long Deleted { get; set; }
        public DateTime FutureExpireDate { get; set; }
    }
}