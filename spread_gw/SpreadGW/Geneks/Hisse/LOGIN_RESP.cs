using System.IO;

namespace SpreadGW.Geneks.Hisse
{
    public class LOGIN_RESP
    {
        public bool Success { get; set; }

        public string Message { get; set; }

        public int OTP { get; set; }

        public string OTPNO { get; set; }

        public string SID { get; set; }

        public string ZAS { get; set; }

        public LOGIN_RESP(string data)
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
                                if (strArray.Length == 2)
                                {
                                    if (strArray[0] == nameof(OTP))
                                        this.OTP = Helper.ParseInt(strArray[1]);
                                    else if (strArray[0] == nameof(OTPNO))
                                        this.OTPNO = strArray[1];
                                    else if (strArray[0] == nameof(SID))
                                        this.SID = strArray[1];
                                    else if (strArray[0] == nameof(ZAS))
                                        this.ZAS = strArray[1];
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
