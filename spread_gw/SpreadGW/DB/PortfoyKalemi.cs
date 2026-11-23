namespace SpreadGW.DB
{
    public class PortfoyKalemi
    {
        public long RaporID { get; set; }
        public string Tip { get; set; }
        public string Sembol { get; set; }
        public decimal NominalDeger { get; set; }
        public decimal BirimAlisFiyati { get; set; }
        public string SatinAlisTarihi { get; set; }
        public DateTime RaporTarihi { get; set; }
    }
}
