using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks.VIOP
{
    public class VIOP_GER_RESP
    {
        public List<VIOPIslem> Islemler = new List<VIOPIslem>();

        public bool Success { get; set; }
        public string Hata { get; set; }


        public static VIOP_GER_RESP Parse(string data)
        {
            VIOP_GER_RESP ret = new VIOP_GER_RESP();
            using (StringReader reader = new StringReader(data))
            {
                string line;
                bool ok = false;
                int num = 0;
                while ((line = reader.ReadLine()) != null)
                {
                    line = line.Trim();

                    if (line.Length == 0) continue;

                    if ((line == "OK"))
                    {
                        ok = true;
                        line = reader.ReadLine(); //MSG:Success       
                        line = reader.ReadLine(); //Header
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
                        ++num;
                        ret.Islemler.Add(new VIOPIslem(line));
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
musteri_no|menkul_kodu|alis_satis|emir_numarasi|miktar|fiyat|aciklama|uye|temsilci|karsi_uye|karsi_temsilci|karsi_hesap_numarasi|referans_no|tip|seans_no|tarih|saat|emir_numarasi2
111|F_EKGYO0322|ALIS|68ABF281000E4B13|1|2|||||||1640285|T|0|04/03/2022|12:31:44|
111|F_HALKB0322|ALIS|68ABF2810010A1AB|1|4,07|||||||1640292|T|0|04/03/2022|15:27:30|
111|F_HALKB0322|SATIS|68ABF2810010F384|1|4,07|||||||1640295|T|0|04/03/2022|15:27:30|
     */
