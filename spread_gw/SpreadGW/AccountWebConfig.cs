namespace SpreadGW
{
    public class AccountWebConfig
    {
        public int account_id { get; set; }
        public string url { get; set; }
        public string user_name { get; set; }
        public string password { get; set; }
        public string account_no { get; set; }
        public string vendor_id { get; set; }
        public string vendor_pass { get; set; }
        public string static_otp { get; set; }
        public string src_ip { get; set; }
        public int enabled { get; set; }
        /// <summary>1: LOGIN + OTPLOGIN yerine DEALERLOGIN ile giriş (şimdilik yalnızca spot kanal).</summary>
        public int dealer_login { get; set; }
        /// <summary>Şifre gönderim biçimi: 0 açık, 1 MD5, 2 SHA-256. Yoksa 2 (önceki davranış).</summary>
        public int? hashing_type { get; set; }
    }
}