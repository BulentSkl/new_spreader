using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks.Hisse
{
    public class HISSEIYILESTIR_REQ
    {

        private const string komut = "HISSEIYILESTIR";
        
        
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
                  + $"&{Params.VendorID}={acc.VendorID}"
                  + $"&{Params.VendorPass}={acc.VendorPass}";

            /*
             komut=HISSEIYILESTIR
             parameter1=***
             parameter2=11599
             parameter3=*****
             parameter5=1000       'Miktar1
             parameter6=88.500     'fiyat1
             parameter7=51992615   'ref no
             parameter8=0          'sure   
             //parameter10=2         'Fiyat Tipi
             //parameter12=1000      'EskiMiktar
             parameter18=
             parameter38=192.168.1.26:62426
             parameter39=
             parameter40=3e34033172aa7e0e4c56bd179bf91632
             parameter41=f5f9f8a9-bac7-4f2e-b961-43c2cb8d0263
             p0=FRX
             p1=190707&
             */
        }
    }
}
