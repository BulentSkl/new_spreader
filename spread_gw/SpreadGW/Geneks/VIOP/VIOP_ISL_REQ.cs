
using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks.VIOP
{
    public class VIOP_ISL_REQ
    {
        private const string Komut = "VIOP_ISL";

        public string EmirNumarasi { get; set; }
        public string EmirOrdinoNo { get; set; }
        public string Pazar { get; set; }
        public string Sozlesme { get; set; }
        public string AlisSatis { get; set; }
        public decimal Fiyat { get; set; }
        public int IslemMiktari { get; set; }
        public string EmirTipi { get; set; }
        public string EIF { get; set; }
        public string FiyatTipi { get; set; }
        public string AktivasyonFiyati { get; set; }
        public string SureTipi { get; set; }
        public string VadeTarihi { get; set; }
        public string Aciklama { get; set; }
        public string TerminalIP { get; set; }
        public string TemsilciReferans { get; set; }
        public string UniqueID { get; set; }
        public string Kanal { get; set; }
        public string BorsaEmirNumarasi { get; set; }


        public VIOP_ISL_REQ()
        {
        }
        

        public string GetCmd(AccountDetail acc)
        {
            string fiyatStr = Fiyat.ToString().Replace(',', '.');

            string retVal = $"komut={Komut}" +
                 $"&{Params.KullaniciKodu}={acc.KullaniciKodu}" +
                $"&{Params.HesapNo}={acc.HesapNo}" +
                $"&{Params.Sifre}={acc.EncPassword}" +
                $"&{Params.Sozlesme}={Sozlesme}" +
                $"&{Params.EmirNo}={EmirNumarasi}" +
                $"&{Params.AlisSatis}={AlisSatis}" +
                $"&{Params.Fiyat}={fiyatStr}" +
                $"&{Params.Miktar}={IslemMiktari}" +
                $"&{Params.EmirTipi}={EmirTipi}" +
                $"&{Params.EmirYontem}={FiyatTipi}" +
                $"&{Params.SureTipi}={SureTipi}" +
                $"&{Params.ClientIP}={TerminalIP}" +
                $"&{Params.UniqID}={UniqueID}" +
                $"&{Params.Kanal}={Kanal}" +
                $"&{Params.VendorID}={acc.VendorID}" +
                $"&{Params.SessionID}={acc.SessionID}";

            if (!string.IsNullOrEmpty(TemsilciReferans))
                retVal += $"&{Params.Referans}={TemsilciReferans}";

            return retVal;
        }
    }
}
/* 
 * 
 * ALIM SATIM ORNEK 
komut=VIOP_ISL
parameter1 = 111
parameter2=111
parameter3=*****
parameter5 = NULL
parameter6=F_HA
parameter7 = F_HALKB0322
parameter8=A // S
parameter9 = 4.500000
parameter10=1
parameter11=KPY
parameter12 = 0
parameter13=LMT
parameter15 = GUN
parameter19=INT
parameter20=1646395894212
parameter21=FRX
parameter22 = NULL
parameter18=
parameter38=192.168.1.69:52021
parameter39=
parameter40=3dc3172932cac764bcb29752d1882f2a
parameter41=429e6b44-645a-4c2f-b4a9-0fa69ab4cdb9
p0=FRX
p1=190707

**** DUZELTME ORNEK

komut=VIOP_ISL
parameter1=111
parameter2=111
parameter3=*****
parameter4=1640291
parameter5=NULL
parameter6=F_HA
parameter7=F_HALKB0322
parameter8=A
parameter9=4.070000
parameter10=1
parameter11=KPY
parameter12=0
parameter13=LMT
parameter15=GUN
parameter19=INT
parameter20=1646395917556
parameter21=FRX
parameter22=NULL
parameter18=
parameter38=192.168.1.69:52021
parameter39=
parameter40=a52cb36b72024005bf3d1d1467b0142b
parameter41=09699512-a480-4122-8054-6a1db39dfd43
p0=FRX
p1=190707


*** IPTAL ORNEK 
 
komut=VIOP_ISL
parameter1=111
parameter2=111
parameter3=*****
parameter4=1640288
parameter5=NULL
parameter6=F_XU
parameter7=F_XU0300422
parameter8=D
parameter9=2251.500000
parameter10=1
parameter11=KPY
parameter12=0
parameter13=LMT
parameter15=GUN
parameter19=INT
parameter20=1646393901384
parameter21=FRX
parameter22=NULL
parameter18=
parameter38=192.168.1.69:52021
parameter39=
parameter40=07d8404ebfa780609adebc5f0a4f342a
parameter41=e9468492-1808-491a-bbb8-07a4703ab4cb
p0=FRX
p1=190707                         
     */

