using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks.Hisse
{
    public class HESAPPORTFOYG_REQ
    {
        private const string komut = "HESAPPORTFOYG";

        public string GetCmd(AccountDetail acc)
        {
            return $"komut={komut}"
                  + $"&{Params.KullaniciKodu}={acc.KullaniciKodu}"
                  + $"&{Params.HesapNo}={acc.HesapNo}"
                  + $"&{Params.Sifre}={acc.EncPassword}"
                  + $"&{Params.SessionID}={acc.SessionID}"
                  + $"&{Params.ClientIP}={acc.ClientIP}"
                  + $"&{Params.SMSSifre}="
                  + $"&{Params.Param40}={acc.GenerateUID(false)}"
                  + $"&{Params.Param41}={acc.GenerateUID(true)}"
                  + $"&{Params.VendorID}={acc.VendorID}"
                  + $"&{Params.VendorPass}={acc.VendorPass}";
        }
    }
}
/*
 
 komut=HESAPPORTFOYG
parameter1=***
parameter2=121667
parameter3=*****
parameter16=
parameter17=0
parameter18=
parameter38=192.168.1.101:55703
parameter39=
parameter40=be395027fcabc52b375a8d0cb31b2846
parameter41=fa8e38fd-ea77-4ce0-8d40-d33f20bf73cf
p0=FTRADER
p1=190707&

 */