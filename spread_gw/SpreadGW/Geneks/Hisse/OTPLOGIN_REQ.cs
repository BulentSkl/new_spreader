namespace SpreadGW.Geneks.Hisse
{
    public class OTPLOGIN_REQ
    {
        private const string komut = "OTPLOGIN";

        public string getCmd(AccountDetail acc, string otp_sms, string sid) => "komut=OTPLOGIN&parameter1=" + acc.KullaniciKodu 
            + "&parameter3=" + acc.EncPassword 
            + "&parameter38=" + acc.ClientIP 
            + "&parameter4=" + otp_sms 
            + "&parameter40=" + acc.GenerateUID(false) 
            + "&parameter41=" + acc.GenerateUID(true) 
            + "&parameter16=" + sid 
            + "&p0=" + acc.VendorID 
            + "&p1=" + acc.VendorPass;
    }
}
