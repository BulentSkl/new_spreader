namespace SpreadGW.Geneks.Hisse
{
    /// <summary>
    /// Dealer (aracı kurum kullanıcısı) girişi, komut DEALERLOGIN. Şifre biçimi hashing_type ile
    /// belirlenir (dealer hesaplarında genelde 0 = açık şifre).
    /// Başarılı yanıt doğrudan oturum açar; ardından OTPLOGIN gönderilmez.
    /// </summary>
    public class DEALERLOGIN_REQ
    {
        private const string komut = "DEALERLOGIN";

        public string getCmd(AccountDetail acc) => "komut=" + komut + "&parameter1=" + acc.KullaniciKodu
            + "&parameter2=" + acc.HesapNo
            + "&parameter3=" + acc.EncPassword
            + "&parameter38=" + acc.ClientIP
            + "&parameter17=0"
            + "&parameter40=" + acc.GenerateUID(false)
            + "&parameter41=" + acc.GenerateUID(true)
            + "&p0=" + acc.VendorID + "&p1=" + acc.VendorPass;
    }
}
