namespace SpreadGW.Geneks.VIOP
{
    public class EXPSURE_REQ
    {
        private const string komut = "EXPSURE";

        public string GetCmd(AccountDetail acc) => "komut=EXPSURE&parameter1=" + acc.KullaniciKodu + "&parameter2=" + acc.HesapNo + "&parameter3=" + acc.EncPassword + "&parameter17=1&parameter38=" + acc.ClientIP + "&parameter40=" + acc.GenerateUID(false) + "&parameter41=" + acc.GenerateUID(true) + "&p0=" + acc.VendorID + "&p1=" + acc.VendorPass + "&parameter45=" + acc.SessionID;
    }
}
