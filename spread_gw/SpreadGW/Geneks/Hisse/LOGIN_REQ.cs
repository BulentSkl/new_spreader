namespace SpreadGW.Geneks.Hisse
{
    public class LOGIN_REQ
    {
        private const string komut = "LOGIN";

        public string getCmd(AccountDetail acc) => "komut=LOGIN&parameter1=" + acc.KullaniciKodu 
            + "&parameter3=" + acc.EncPassword
            //+ "&parameter2=0"
            + "&parameter38=" + acc.ClientIP 
            + "&parameter17=0"
            + "&parameter40=" + acc.GenerateUID(false) 
            + "&parameter41=" + acc.GenerateUID(true) 
            + "&p0=" + acc.VendorID + "&p1=" + acc.VendorPass;
    }
}
