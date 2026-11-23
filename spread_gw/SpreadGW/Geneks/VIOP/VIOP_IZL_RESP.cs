using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks.VIOP
{
    public class VIOP_IZL_RESP
    {
        public List<VIOPEmir> Emirler = new List<VIOPEmir>();
        public bool Success { get; set; }
        public string Hata { get; set; }

        public static VIOP_IZL_RESP Parse(string data)
        {
            VIOP_IZL_RESP ret = new VIOP_IZL_RESP();

            using (StringReader reader = new StringReader(data))
            {
                string line;
                bool ok = false;

                while ((line = reader.ReadLine()) != null)
                {
                    line = line.Trim();

                    if (line.Length == 0) continue;

                    if ((line == "OK"))
                    {
                        ok = true;
                        line = reader.ReadLine(); //MSG:Success                        
                        ret.Hata = "";
                        ret.Success = true;
                        continue;
                    }
                    else
                    if (line == "FAIL")
                    {
                        line = reader.ReadLine();
                        ret.Hata = line;
                        ret.Success = false;
                        return ret;
                    }
                    else
                    if (ok)
                    {
                        if (!line.StartsWith("musteri_no"))
                            ret.Emirler.Add(new VIOPEmir(line));
                    }

                }
            }


            return ret;
        }
    }
}
