using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks.Hisse
{
    public class HisseEmir
    {
        public string HesapNo { get; set; }
        public string ReferansNo { get; set; }
        public string KisaKod { get; set; }
        public string AlSat { get; set; }
        public int Miktar { get; set; }
        public int Kalan { get; set; }
        public decimal Fiyat { get; set; }
        public decimal Tutar { get; set; }
        public string Durum { get; set; }
        public string DurumAciklama { get; set; }
        public string Sure { get; set; }
        public string IBST { get; set; }
        public string EmirGirisTarihi { get; set; }
        public string TopluRefNo { get; set; }
        public string AVGN { get; set; }
        public string FiyatTipi { get; set; }
        public string GecerliTarih { get; set; }
        public decimal OrtalamaGercFiyat { get; set; }
        public string IptalNedeniAciklama { get; set; }
        public string BagliEmir { get; set; }

        public HisseEmir()
        {
        }

        public HisseEmir(string data)
        {
            var arr = data.Split('|');

            if (arr.Length > 0)
            {
                HesapNo = arr[0];
                ReferansNo = arr[1];
                KisaKod = arr[2];
                AlSat = arr[3];
                Miktar = int.Parse(arr[4]);
                Kalan = int.Parse(arr[5]);
                Fiyat = decimal.Parse(arr[6].Replace(',', '.'));
                Tutar = decimal.Parse(arr[7]);
                Durum = arr[8];
                DurumAciklama = arr[9];
                Sure = arr[10];
                IBST = arr[11];
                EmirGirisTarihi = arr[12];
                TopluRefNo = arr[13];
                AVGN = arr[14];
                FiyatTipi = arr[15];
                GecerliTarih = arr[16];
                OrtalamaGercFiyat = decimal.Parse(arr[17].Replace(',', '.'));
                IptalNedeniAciklama = arr[18];
                BagliEmir = arr[19];
            }
        }
    }
}
