namespace SpreadGW.Geneks.Hisse
{
    public class ISLEMDETAY_REQ
    {
        private const string komut = "ISLEMDETAY";

        public string RefNo { get; set; }

        public string GetCmd(AccountDetail acc) => "komut=ISLEMDETAY&parameter1=" + acc.KullaniciKodu 
            + "&parameter2=" + acc.HesapNo 
            + "&parameter3=" + acc.EncPassword
            + $"&{Params.SessionID}={acc.SessionID}"
            + "&parameter38=" + acc.ClientIP             
            + "&parameter39=&parameter7=" + this.RefNo 
            + "&parameter40=" + acc.GenerateUID(false) 
            + "&parameter41=" + acc.GenerateUID(true) 
            + "&p0=" + acc.VendorID 
            + "&p1=" + acc.VendorPass;

        public ISLEMDETAY_REQ(string refNo) => this.RefNo = refNo;
    }
}
