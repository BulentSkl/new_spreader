using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks.VIOP
{
    public class VIOP_IZL_REQ
    {
        private const string Komut = "VIOP_IZL";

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

/*
komut=VIOP_IZL
parameter1=111
parameter2=111
parameter3=*****
parameter18=
parameter38=192.168.1.69:52021
parameter39=
parameter40=7f595677136c9c4bf75dd81d7fa4c20a
parameter41=c9dd9a97-5f09-4d65-a73e-2b47f3dcaa5c
p0=FRX
p1=190707

     */
