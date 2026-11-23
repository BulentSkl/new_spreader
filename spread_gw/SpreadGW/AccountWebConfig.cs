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
    }
}