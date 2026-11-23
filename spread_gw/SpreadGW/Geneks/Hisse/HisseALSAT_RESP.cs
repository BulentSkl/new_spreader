using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks.Hisse
{

    public class HISSEALSAT_RESP
    {
        public string Data { get; set; }
        public bool Success { get; set; }
        public string Mesaj { get; set; }
        public string Referans { get; set; }

        public HISSEALSAT_RESP(string data)
        {
            Data = data;
            Parse();
        }

        public void Parse()
        {
            using (StringReader reader = new StringReader(Data))
            {
                string line;
                bool ok = false;

                while ((line = reader.ReadLine()) != null)
                {
                    line = line.Trim();

                    if (line.Length == 0) continue;

                    if (line == "OK")
                    {
                        Success = true;
                        continue;
                    }
                    else
                    if (line == "FAIL")
                    {
                        Success = false;
                        continue;
                    }

                    if (line.StartsWith("MSG:"))
                        Mesaj = line.Substring(4);

                    if (line.StartsWith("HSR:"))
                    {
                        var arr = line.Split(';');
                        Referans = arr[1];
                    }
                }
            }
        }
    }
}
