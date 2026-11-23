namespace SpreadGW.Geneks.VIOP

{
    public class HESAPLISTESI_REQ
    {
        private const string komut = "HESAPLISTESI";

        public string GetCmd(AccountDetail acc) => "komut=HESAPLISTESI&parameter1=" + acc.KullaniciKodu + "&parameter2=" + acc.HesapNo + "&parameter3=" + acc.EncPassword + "&parameter45=" + acc.SessionID + "&parameter38=" + acc.ClientIP + "&parameter40=" + acc.GenerateUID(false) + "&parameter41=" + acc.GenerateUID(true) + "&p0=" + acc.VendorID + "&p1=" + acc.VendorPass;
    }
}
