namespace SpreadGW.Geneks.VIOP
{
    public class OTPLOGIN_REQ
    {
        private const string komut = "OTPLOGIN";

        public string getCmd(AccountDetail acc, string otp_sms) => "komut=OTPLOGIN&parameter1=" + acc.KullaniciKodu + "&parameter3=" + acc.EncPassword + "&parameter38=" + acc.ClientIP + "&parameter4=" + otp_sms + "&parameter40=" + acc.GenerateUID(false) + "&parameter41=" + acc.GenerateUID(true) + "&p0=" + acc.VendorID + "&p1=" + acc.VendorPass;
    }
}