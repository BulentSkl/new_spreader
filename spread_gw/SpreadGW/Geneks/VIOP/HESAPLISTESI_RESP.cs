using System.IO;

namespace SpreadGW.Geneks.VIOP
{
    public class HESAPLISTESI_RESP
    {
        public bool Success { get; set; }

        public string Message { get; set; }

        public HESAPLISTESI_RESP(string data)
        {
            using (StringReader stringReader = new StringReader(data))
            {
                bool flag = false;
                string str1;
                while ((str1 = stringReader.ReadLine()) != null)
                {
                    string str2 = str1.Trim();
                    string str3;
                    if (str2.Length != 0)
                    {
                        if (str2 == "OK")
                        {
                            flag = true;
                            str3 = stringReader.ReadLine();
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
                            if (flag && str2.StartsWith("HSC:"))
                                str3 = str2.Substring(4);
                        }
                    }
                }
            }
        }
    }
}
