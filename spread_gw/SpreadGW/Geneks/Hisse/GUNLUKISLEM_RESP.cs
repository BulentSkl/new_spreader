using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks.Hisse
{
    public class GUNLUKISLEM_RESP
    {

        public string Data { get; set; }
        public List<HisseEmir> Emirler = new List<HisseEmir>();
        public bool Success { get; set; }
        public string Hata { get; set; }

        public GUNLUKISLEM_RESP()
        {

        }

        public static GUNLUKISLEM_RESP Parse(string data)
        {
            GUNLUKISLEM_RESP ret = new GUNLUKISLEM_RESP();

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
                        line = reader.ReadLine();
                   
                        ret.Hata = "";
                        ret.Success = true;
                        continue;
                    }

                    if (line == "FAIL")
                    {
                        line = reader.ReadLine();
                        ret.Hata = line;
                        ret.Success = false;
                        return ret;
                    }

                    if (ok && line.StartsWith("HGI:"))
                    {
                        line = line.Substring(4);
                        ret.Emirler.Add(new HisseEmir(line));
                    }

                }
            }

            return ret;
        }
    }
}