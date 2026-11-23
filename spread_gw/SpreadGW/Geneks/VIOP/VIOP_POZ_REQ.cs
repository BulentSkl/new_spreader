using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks.VIOP
{
    public class VIOP_POZ_REQ
    {
        private const string Komut = "VIOP_POZ";

        public string GetCmd(AccountDetail acc)
        {
            return $"komut={Komut}" +
                $"&{Params.KullaniciKodu}={acc.KullaniciKodu}" +
                $"&{Params.HesapNo}={acc.HesapNo}" +
                $"&{Params.Sifre}={acc.EncPassword}" +
                $"&{Params.ClientIP}={acc.ClientIP}" +
                $"&{Params.VendorID}={acc.VendorID}" +
                $"&{Params.SessionID}={acc.SessionID}";            
        }
    }
}
