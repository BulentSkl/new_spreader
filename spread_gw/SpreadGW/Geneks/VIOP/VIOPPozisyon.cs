using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks.VIOP
{
    public class VIOPPozisyon
    {
        //musteri_no|sozlesme_kodu|net_pozisyonu|gunbasi_uzun_takas|gunbasi_kisa_takas|gunbasi_fifo_maliyet|fifo_maliyet

        public string MusteriNo { get; set; }
        public string SozlesmeKodu { get; set; }
        public int NetPozisyon { get; set; }
        public int GunBasiUzun { get; set; }
        public int GunBasiKisa { get; set; }
        public decimal GunBasiFifoMaliyet { get; set; }
        public decimal FifoMaliyet { get; set; }

        public VIOPPozisyon()
        {

        }

        public VIOPPozisyon(string data)
        {
            var items = data.Split('|');
            if (items.Count() >= 5 )
            {
                MusteriNo = items[0];
                SozlesmeKodu = items[1];
                NetPozisyon = Helper.ParseInt(items[2]);
                GunBasiUzun = Helper.ParseInt(items[3]);
                GunBasiKisa = Helper.ParseInt(items[4]);
                GunBasiFifoMaliyet = Helper.ParseDecimal(items[5]);
                FifoMaliyet = Helper.ParseDecimal(items[6]);
            }
        }
    }
}
