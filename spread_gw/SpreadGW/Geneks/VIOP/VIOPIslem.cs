using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks.VIOP
{
    public class VIOPIslem
    {
        public string MusteriNo { get; set; }
        public string Sozlesme { get; set; }
        public string AlisSatis { get; set; }
        public string EmirNo { get; set; }
        public decimal Miktar { get; set; }
        public decimal Fiyat { get; set; }
        public string Aciklama { get; set; }
        public string Referans { get; set; }
        public DateTime Tarih { get; set; }
        public string Hash { get; set; }

        public VIOPIslem()
        {

        }

        /*
         musteri_no
         menkul_kodu
         alis_satis
         emir_numarasi
         miktar
         fiyat
         aciklama
         uye
         temsilci
         karsi_uye
         karsi_temsilci
         karsi_hesap_numarasi
         referans_no
         tip
         seans_no
         tarih
         saat
         emir_numarasi2
         */
        public VIOPIslem(string data)
        {
            var arr = data.Split('|');

            if (arr.Length > 0)
            {
                MusteriNo = arr[0];
                Sozlesme = arr[1];
                AlisSatis = arr[2];
                EmirNo = arr[3];
                Miktar = Helper.ParseDecimal(arr[4]);
                Fiyat = Helper.ParseDecimal(arr[5]);
                Aciklama = arr[6];
                Referans = arr[12];
                this.Hash = GenEncrypt.MD5Sifrele(data);
                Tarih =Helper.ParseDateTime(arr[15],arr[16]);               
            }
        }
    }
}
