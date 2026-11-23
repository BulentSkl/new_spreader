using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks.VIOP
{
    public class VIOP_TEMINAT_RESP
    {
        public string musteri_no { get; private set; }
        public decimal gunbasi_bul_gereken_tem { get; private set; }
        public decimal takasbank_nakit_teminat { get; private set; }
        public decimal bulunmasi_gereken_teminat { get; private set; }
        public decimal t_cekilebilir_teminat { get; private set; }
        public decimal kullanilabilir_bakiye { get; private set; }
        public decimal takasbank_risk_seviyesi { get; private set; }
        public decimal opsiyon_degeri { get; private set; }
        public decimal fiziki_teslimat_teminati { get; private set; }

        public bool Success { get; set; }
        public string Hata { get; set; }

        public static VIOP_TEMINAT_RESP Parse(string data)
        {
            VIOP_TEMINAT_RESP ret = new VIOP_TEMINAT_RESP();

            using (StringReader reader = new StringReader(data))
            {
                string line;
                while ((line = reader.ReadLine()) != null)
                {
                    // if ((line = reader.ReadLine()) != null)

                    line = line.Trim();

                    if (line == "FAIL")
                    {
                        line = reader.ReadLine();
                        ret.Hata = line;
                        ret.Success = false;
                        return ret;
                    }

                    if (line == "OK")
                    {
                        ret.Hata = "";
                        ret.Success = true;
                        reader.ReadLine(); //msg success
                        string header_line = reader.ReadLine();
                        string value_line = reader.ReadLine();

                        var headers = header_line.Split('|');
                        var values = value_line.Split('|');
                        if (values.Length < 9)
                        {
                            ret.Success = false;
                            return ret;
                        }
                        if (headers[0] == "musteri_no"
                            || headers[1] == "gunbasi_bul_gereken_tem")
                        {
                            ret.musteri_no = values[0];
                            ret.gunbasi_bul_gereken_tem = Helper.ParseDecimal(values[1]);
                            ret.takasbank_nakit_teminat = Helper.ParseDecimal(values[2]);
                            ret.bulunmasi_gereken_teminat = Helper.ParseDecimal(values[3]);
                            ret.t_cekilebilir_teminat = Helper.ParseDecimal(values[4]);
                            ret.kullanilabilir_bakiye = Helper.ParseDecimal(values[5]);
                            ret.takasbank_risk_seviyesi = Helper.ParseDecimal(values[6]);
                            ret.opsiyon_degeri = Helper.ParseDecimal(values[7]);
                            ret.fiziki_teslimat_teminati = Helper.ParseDecimal(values[8]);
                            break;
                        }

                    }

                }
            }

            return ret;
        }

    }
}

/*OK
MSG:Success
musteri_no|
gunbasi_bul_gereken_tem|
takasbank_nakit_teminat|
bulunmasi_gereken_teminat|
t_cekilebilir_teminat|
kullanilabilir_bakiye|
takasbank_risk_seviyesi|
opsiyon_degeri|
fiziki_teslimat_teminati|
hesap_ozellik|
hesap_turu|
unvan
51018|0|20,29|0|20,29|20,29|0|0||||
*/
