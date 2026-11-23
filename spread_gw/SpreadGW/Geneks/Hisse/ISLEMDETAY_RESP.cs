using System.Collections.Generic;
using System.IO;

namespace SpreadGW.Geneks.Hisse
{
    public class ISLEMDETAY_RESP
    {
        public List<HisseIslem> Islemler = new List<HisseIslem>();

        public string Data { get; set; }

        public bool Success { get; set; }

        public string Hata { get; set; }

        public static ISLEMDETAY_RESP Parse(string data)
        {
            ISLEMDETAY_RESP islemdetayResp = new ISLEMDETAY_RESP();
            using (StringReader stringReader = new StringReader(data))
            {
                bool flag = false;
                int num = 0;
                string str1;
                while ((str1 = stringReader.ReadLine()) != null)
                {
                    string str2 = str1.Trim();
                    if (str2.Length != 0)
                    {
                        if (str2 == "OK")
                        {
                            flag = true;
                            stringReader.ReadLine();
                            islemdetayResp.Hata = "";
                            islemdetayResp.Success = true;
                        }
                        else
                        {
                            if (str2 == "FAIL")
                            {
                                string str3 = stringReader.ReadLine();
                                islemdetayResp.Hata = str3;
                                islemdetayResp.Success = false;
                                return islemdetayResp;
                            }
                            if (flag && str2.StartsWith("HID:"))
                            {
                                string data1 = str2.Substring(4);
                                ++num;
                                islemdetayResp.Islemler.Add(new HisseIslem(data1)
                                {
                                    SatirNo = num
                                });
                            }
                        }
                    }
                }
            }
            return islemdetayResp;
        }
    }
}
