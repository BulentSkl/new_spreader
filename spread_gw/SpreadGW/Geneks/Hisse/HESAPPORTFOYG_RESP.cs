
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks.Hisse
{
    public class HESAPPORTFOYG_RESP
    {
        public List<Portfolio> Portfoy = new List<Portfolio>();
        public bool Success { get; set; }
        public string Message { get; set; }

        public static HESAPPORTFOYG_RESP Parse(string data)
        {
            HESAPPORTFOYG_RESP ret = new HESAPPORTFOYG_RESP();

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

                        ret.Message = "";
                        ret.Success = true;
                        continue;
                    }

                    if (line == "FAIL")
                    {
                        line = reader.ReadLine();
                        ret.Message = line;
                        ret.Success = false;
                        return ret;
                    }

                    if (ok && line.StartsWith("HSP:"))
                    {
                        line = line.Substring(4);
                        var items = line.Split('|');
                        Portfolio p = new Portfolio
                        {
                            Symbol = items[2],
                            LastPrice = Helper.ParseDecimal(items[3]),
                            Qty = Helper.ParseDecimal(items[4]),
                            Amount = Helper.ParseDecimal(items[5]),
                            Cost = Helper.ParseDecimal(items[7])
                        };
                        ret.Portfoy.Add(p);
                    }

                }
            }

            return ret;
        }
    }
}
/*
 OK
MSG:Success
HSP:11599|FON|ICE|29,289124|50|1464,4562|50|29,18523|
HSP:11599|HS|AKBNK|10,49|50000|524500|50000|9,09|
HSP:11599|HS|ARCLK|67,45|5000|337250|5000|66,79|
HSP:11599|HS|DOHOL|4,45|80000|356000|80000|4,16|
HSP:11599|HS|FROTO|335,2|1000|335200|1000|305,2|
HSP:11599|HS|GARAN|18,88|20000|377600|20000|16,16|
HSP:11599|HS|ISCTR|6,09|75000|456750|75000|5,3|
HSP:11599|HS|KCHOL|42,38|10000|423800|10000|39,64|
HSP:11599|HS|PETKM|10,44|27000|281880|27000|9,94|
HSP:11599|HS|TOASO|82|1|82|1|66,5|
HSP:11599|HS|YKBNK|5,49|80000|439200|80000|5,03|
ISL:171995,08
ASY:0
ASL:0
AVL:0
*/
