using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks.Hisse
{
    public class HISSEEMIRSIL_REQ
    {
        private const string komut = "HISSEEMIRSIL";


        public string ReferansNo { get; set; }
        public decimal Miktar { get; set; }
        public decimal Fiyat { get; set; }
        public string Sure { get; set; }
        public string FiyatTipi { get; set; }

        public string GetCmd(AccountDetail acc)
        {
            string MiktarStr = Miktar.ToString().Replace(',', '.');
            string FiyatStr = Fiyat.ToString().Replace(',', '.');

            return $"komut={komut}"
                  + $"&{Params.KullaniciKodu}={acc.KullaniciKodu}" 
                  + $"&{Params.HesapNo}={acc.HesapNo}"                  
                  + $"&{Params.Sifre}={acc.EncPassword}"
                  + $"&{Params.Miktar1}={MiktarStr}"
                  + $"&{Params.Fiyat1}={FiyatStr}"
                  + $"&{Params.RefNo}={ReferansNo}"
                  + $"&{Params.Sure}={Sure}"
                  + $"&{Params.FiyatTipi}={FiyatTipi}"
                  + $"&{Params.ClientIP}={acc.ClientIP}"
                  + $"&{Params.SMSSifre}="
                  + $"&{Params.Param40}={acc.GenerateUID(false)}"
                  + $"&{Params.Param41}={acc.GenerateUID(true)}"
                  + $"&{Params.VendorID}={acc.VendorID}"
                  + $"&{Params.VendorPass}={acc.VendorPass}";

            /*
                       komut = HISSEEMIRSIL 
                       parameter1 = ***
                       parameter2 = 11599 
                       parameter3 = *****
                       parameter5 = 1
                       parameter6 = 4.030 
                       parameter7 = 52967960 
                       parameter8 = 0 
                       parameter10 = 2 
                       parameter18 = 
                       parameter38 = 192.168.1.33:55958 & 
                       parameter39 = 
                       parameter40 = 31409779571cc8551dd4807c1dd14e40 
                       parameter41 = f1b441f08056420f8981dd1cc2cab891 
                       p0 = FRX 
                       & p1 = 190707 &
             */
        }
    }
}
