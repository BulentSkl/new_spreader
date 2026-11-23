using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks.Hisse
{
    public class HESAPBILGI_REQ
    {
        private const string komut = "HESAPBILGI";

        public string getCmd(AccountDetail acc)
        {
            return $"komut={komut}"
                 + $"&{Params.KullaniciKodu}={acc.KullaniciKodu}"
                 + $"&{Params.HesapNo}={acc.HesapNo}"
                 + $"&{Params.Sifre}={acc.EncPassword}"
                 + $"&{Params.SessionID}={acc.SessionID}"
                 + $"&{Params.ClientIP}={acc.ClientIP}"
                 + $"&{Params.Param40}={acc.GenerateUID(false)}"
                 + $"&{Params.Param41}={acc.GenerateUID(true)}"
                 + $"&{Params.VendorID}={acc.VendorID}"
                 + $"&{Params.VendorPass}={acc.VendorPass}";
        }
    }
}
/*komut=HESAPBILGI
  parameter1=***
  parameter2=121667
parameter3=*****
parameter16=
parameter17=0
parameter18=
parameter38=192.168.1.101:55703
parameter39=
parameter40=585a15267b4c8d7bb7e4c11ec8e86230
parameter41=cbf7c2d3-d92f-4268-b1c0-5a53add0ad3c
p0=FTRADER
p1=190707&
 */