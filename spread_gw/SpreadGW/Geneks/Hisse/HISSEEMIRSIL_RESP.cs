using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;

namespace SpreadGW.Geneks.Hisse
{
    public class HISSEEMIRSIL_RESP
    {
        public string Data { get; set; }
        public string Sonuc { get; set; }
        public string Mesaj { get; set; }
        public string Referans { get; set; }
        public bool Success { get; set; }

        public HISSEEMIRSIL_RESP(string data)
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
                    else if (line == "FAIL")
                    {
                        Success = false;
                        continue;
                    }

                    if (line.StartsWith("MSG:"))
                        Mesaj = line.Substring(4);

                }
            }
        }
    }
}



