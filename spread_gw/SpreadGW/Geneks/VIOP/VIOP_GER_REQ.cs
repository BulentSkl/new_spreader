using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks.VIOP
{
    public class VIOP_GER_REQ
    {
        private const string Komut = "VIOP_GER";


        public string GetCmd(AccountDetail acc) =>
            "komut=VIOP_GER&parameter1=" + acc.KullaniciKodu
            + "&parameter2=" + acc.HesapNo
            + "&parameter3=" + acc.EncPassword
            + "&p0=" + acc.VendorID
            + "&parameter45=" + acc.SessionID;

    }
}
