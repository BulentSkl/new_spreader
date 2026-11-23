
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks.Hisse
{
    public class HESAPBILGI_RESP
    {
        public bool Success { get; set; }
        public string Message { get; set; }
        public decimal CariBakiye { get; set; }
        public decimal Overall { get; set; }
        public decimal KrediBakiyesi { get; set; }
        public decimal KrediLimiti { get; set; }
        public decimal T1 { get; set; }
        public decimal T2 { get; set; }
        public decimal ASN { get; set; }

        public void Parse(string data)
        {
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
                        Message = "";
                        Success = true;
                        continue;
                    }

                    if (line == "FAIL")
                    {
                        line = reader.ReadLine();
                        Message = line;
                        Success = false;
                        return;
                    }

                    if (ok && line.Contains(":"))
                    {
                        var part1 = line.Split(':');
                        if (part1.Length == 2)
                        {
                            var part2 = part1[1].Split('|');

                            if (part1[0] == "CBK")
                            {
                                CariBakiye = Helper.ParseDecimal(part2[0]);
                            }
                            else if (part1[0] == "KBK")
                            {
                                KrediBakiyesi = Helper.ParseDecimal(part2[0]);
                            }
                            else if (part1[0] == "T1B")
                            {
                                T1 = Helper.ParseDecimal(part2[0]);
                            }

                            else if (part1[0] == "T2B")
                            {
                                T2 = Helper.ParseDecimal(part2[0]);
                            }
                            else if (part1[0] == "ASN")
                            {
                                ASN = Helper.ParseDecimal(part2[0]);
                            }
                            else if (part1[0] == "OAL")
                            {
                                Overall = Helper.ParseDecimal(part2[0]);
                            }
                            else if (part1[0] == "KKL")
                            {
                                KrediLimiti = Helper.ParseDecimal(part2[0]);
                            }
                        }

                    }

                }
            }
        }
    }
}
/*
OK
MSG:Success
HOT:N|Normal
CBK:272,56|Cari Bakiye|
KBK:0|Kredi Bakiye|
OAL:2256541,69|Overall|
T1B:888438,46|T1|
T1B:888438,46|T1(NET)|
T2B:2352,35|T2(NET)|
OZK:100|Özkaynak Orani|
OZK1:100|Özkaynak Orani(T+1)|
OZK2:100|Özkaynak Orani(T+2)|
KKL:0|Kredi Limiti|
*/
