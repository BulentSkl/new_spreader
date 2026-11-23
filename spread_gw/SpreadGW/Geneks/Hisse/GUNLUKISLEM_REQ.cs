using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks.Hisse
{ 
    public class GUNLUKISLEM_REQ
    {

        private const string komut = "HESAPGUNLUKISLEM";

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
 komut=HESAPGUNLUKISLEM
parameter1=***
parameter2=121667
parameter3=*****
parameter16=
parameter17=0
parameter18=
parameter38=192.168.1.101:55703
parameter39=
parameter40=3fc4466b31c4c65a5eee3d34be07c12e
parameter41=37d89b95-bd71-40a8-a044-fe3560c0bb31
p0=FTRADER
p1=190707&
 
 */