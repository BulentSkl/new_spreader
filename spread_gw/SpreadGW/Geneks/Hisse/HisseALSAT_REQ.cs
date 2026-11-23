using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks.Hisse
{
    public class HISSEALSAT_REQ
    {
        private const string alis_komut = "HISSEAL";
        private const string satis_komut = "HISSESAT";

        public string AlSat { get; set; }
        public string Hisse { get; set; }
        public decimal Miktar { get; set; }
        public decimal Fiyat { get; set; }
        public string Sure { get; set; }
        public string FiyatTipi { get; set; }

        public string GetCmd(AccountDetail acc)
        {
            string komut = AlSat == "AL" ? alis_komut : satis_komut;

            string MiktarStr = Miktar.ToString();
            MiktarStr = MiktarStr.Replace(',', '.');

            string FiyatStr = Fiyat.ToString();
            FiyatStr = FiyatStr.Replace(',', '.');

            return $"komut={komut}"
                  + $"&{Params.KullaniciKodu}={acc.KullaniciKodu}"
                  + $"&{Params.HesapNo}={acc.HesapNo}"                
                  + $"&{Params.Sifre}={acc.EncPassword}"
                  + $"&{Params.Hisse}={Hisse}"
                  + $"&{Params.Miktar1}={MiktarStr}"
                  + $"&{Params.Fiyat1}={FiyatStr}"
                  + $"&{Params.Sure}={Sure}"
                  + $"&{Params.FiyatTipi}={FiyatTipi}"                
                  + $"&{Params.ClientIP}={acc.ClientIP}"
                  + $"&{Params.SMSSifre}="
                  + $"&{Params.Param40}={acc.GenerateUID(false)}"
                  + $"&{Params.Param41}={acc.GenerateUID(true)}"
                  + $"&{Params.VendorID}={acc.VendorID}"
                  + $"&{Params.VendorPass}={acc.VendorPass}";

            /*
            komut=HISSEAL
            parameter1=***
            parameter2=11599
            parameter3=*****
            parameter4=TAVHL
            parameter5=5000
            parameter6=38.740
            parameter8=0
            parameter10=2
            parameter18=
            parameter38=192.168.1.31:49872
            parameter39=
            parameter40=7050255647485f2a01a48f0b2e5fc83b
            parameter41=d4b87ebc-fdb2-47ef-a3b2-317d4d869e94
            p0=FRX
            p1=190707&
             */
        }
    }
}
