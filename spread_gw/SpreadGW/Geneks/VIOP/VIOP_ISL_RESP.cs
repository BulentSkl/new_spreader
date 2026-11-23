using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks.VIOP
{
    public class VIOP_ISL_RESP
    {
        public bool Success { get; set; }
        public string Hata { get; set; }
        public string RefNo { get; set; }

        public VIOP_ISL_RESP(string data)
        {
            using (StringReader reader = new StringReader(data))
            {
                string line;

                while ((line = reader.ReadLine()) != null)
                {
                    line = line.Trim();
                    if (string.IsNullOrEmpty(line)) continue;

                    if (line == "FAIL")
                    {
                        line = reader.ReadLine();
                        Hata = line;
                        Success = false;
                        return;
                    }

                    if (line == "OK")
                    {
                        //MSG:0;1640310;;1640311;\r\n
                        line = reader.ReadLine();
                        if (line.StartsWith("MSG"))
                        {
                            var items = line.Split(';');
                            RefNo = items[1];
                        }
                        Hata = "";
                        Success = true;
                    }
                }
            }
        }
    }
}

/*
 
     OK
MSG:Success
musteri_no|record_no|emir_no|alis_satis|pazar|menkul_kodu|emir_tipi|fiyat|orj_emir_yontem|emir_yontem|sure|vade|miktar|kalan_miktar|aciklama|durum|iptal_nedeni|pozisyon_kapatma|span_durum|emir_giren|strateji_tipi|sartli_fiyat|imkb_fiyat|emir_tarihi|borsa_durum|kanal|strateji_emirno|ip_adresi|emir_no2|sart_fiyat_tipi|sart_fiyat_yon|sart_menkul|orjinal_emir_turu|divide_record_no|aksam_seansi
111|1640294|68ABF2810010F384|SATIS||F_HALKB0322|KPY|4,05|LMT|LMT|GUN| |1|0|FIX_API|9||H|Tamam|111||0|4,07|04/03/2022 15:27:30||FRX||176.54.246.191:18666--192.168.1.69:52021|68ABF2810010F384||||LMT||0
111|1640293|68ABF2810010A1AB|ALIS||F_HALKB0322|KPY|4,07|LMT|LMT|GUN| |1|0|FIX_API|9||H|Tamam|111||0|4,07|04/03/2022 15:11:57||FRX||176.54.246.191:18754--192.168.1.69:52021|68ABF2810010A1AB||||LMT|1640291|0
111|1640291|1640291|ALIS||F_HALKB0322|KPY|4,5|LMT|LMT|GUN| |1|1|FIX_API|-15||H||111||0|0|04/03/2022 15:11:34||FRX||176.54.246.191:18362--192.168.1.69:52021|1640291||||LMT||0
111|1640288|68ABF2820015587B|ALIS||F_XU0300422|KPY|2251,5|LMT|LMT|GUN| |1|1|FIX_API|-10|Ä°ptal Edildi|H||111||0|0|04/03/2022 14:33:47|W|FRX||176.54.246.191:18353--192.168.1.69:52021|68ABF2820015587B||||LMT||0
111|1640284|68ABF281000E4B13|ALIS||F_EKGYO0322|KPY|2,06|LMT|LMT|GUN| |1|0|FIX_API|9|||Tamam|oarslan||0|2|04/03/2022 12:31:44||GTD||10.7.101.51-46882-123.232.79.53-33235|68ABF281000E4B13||||LMT||0


     */
