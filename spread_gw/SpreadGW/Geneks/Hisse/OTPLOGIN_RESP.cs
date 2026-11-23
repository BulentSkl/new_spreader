using System.IO;

namespace SpreadGW.Geneks.Hisse
{
    public class OTPLOGIN_RESP
    {
        public bool Success { get; set; }

        public string Message { get; set; }

        public int HesapSayisi { get; set; }

        public OTPLOGIN_RESP(string data)
        {
            using (StringReader stringReader = new StringReader(data))
            {
                bool flag = false;
                string str1;
                while ((str1 = stringReader.ReadLine()) != null)
                {
                    string str2 = str1.Trim();
                    if (str2.Length != 0)
                    {
                        if (str2 == "OK")
                        {
                            flag = true;
                            this.Message = "";
                            this.Success = true;
                        }
                        else
                        {
                            if (str2 == "FAIL")
                            {
                                this.Message = stringReader.ReadLine();
                                this.Success = false;
                                break;
                            }
                            if (flag && str2.Contains(":"))
                            {
                                string[] strArray = str2.Split(':');
                                if (strArray.Length != 2 || strArray[0] == "HSC" || !(strArray[0] == "HSN"))
                                    ;
                            }
                        }
                    }
                }
            }
        }
    }
}
