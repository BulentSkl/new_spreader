namespace SpreadGW.Geneks.Hisse
{
    /// <summary>
    /// Dealer (aracı kurum kullanıcısı) girişi: LOGIN ile aynı parametreler, komut DEALERLOGIN.
    /// Başarılı yanıt doğrudan oturum açar; ardından OTPLOGIN gönderilmez.
    /// </summary>
    public class DEALERLOGIN_REQ
    {
        private const string komut = "DEALERLOGIN";

        public string getCmd(AccountDetail acc) => "komut=" + komut + "&parameter1=" + acc.KullaniciKodu
            + "&parameter3=" + acc.EncPassword
            + "&parameter38=" + acc.ClientIP
            + "&parameter17=0"
            + "&parameter40=" + acc.GenerateUID(false)
            + "&parameter41=" + acc.GenerateUID(true)
            + "&p0=" + acc.VendorID + "&p1=" + acc.VendorPass;
    }
}
