using System;

namespace SpreadGW.Geneks.Hisse
{
    public class AccountDetail
    {
        public string Parameter40 = "afbff729aaf8451efe6dcd75b6afc238";
        public string Parameter41 = "6bcbcca4-e0c4-4135-a027-8239ba6117e8";

        public string HesapNo { get; set; }

        public string KullaniciKodu { get; set; }

        public string Password { get; set; }

        public string EncPassword { get; set; }

        public string SessionID { get; set; }

        public string ClientIP { get; set; }

        public string VendorID { get; set; }

        public string VendorPass { get; set; }

        public string GenerateUID(bool seperated)
        {
            string uid = Guid.NewGuid().ToString();
            if (!seperated)
                uid = uid.Replace("-", "");
            return uid;
        }
    }
}

//https://ebroker.icbcyatirim.com.tr/gendexweb/jsps/gendex_internet_api.jsp?komut=HESAPBILGI&parameter1=neeksi&parameter2=51018&parameter3=ICBC2021&parameter18=&parameter38=192.168.1.37:51096&parameter39=&parameter40=afbff729aaf8451efe6dcd75b6afc238&parameter41=6bcbcca4-e0c4-4135-a027-8239ba6117e8