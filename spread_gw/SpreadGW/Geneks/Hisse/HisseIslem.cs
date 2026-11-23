using System;

namespace SpreadGW.Geneks.Hisse
{
    public class HisseIslem
    {
        public string HesapNo { get; set; }

        public Decimal Miktar { get; set; }

        public Decimal Fiyat { get; set; }

        public string Referans { get; set; }

        public DateTime Tarih { get; set; }

        public int SatirNo { get; set; }

        public HisseIslem()
        {
        }

        public HisseIslem(string data)
        {
            string[] strArray = data.Split('|');
            if (strArray.Length == 0 || strArray.Length == 0)
                return;
            this.HesapNo = strArray[0];
            this.Referans = strArray[1];
            this.Miktar = Helper.ParseDecimal(strArray[2]);
            this.Fiyat = Helper.ParseDecimal(strArray[3]);
            this.Tarih = Helper.ParseDateTime(strArray[4], "");
        }
    }
}
