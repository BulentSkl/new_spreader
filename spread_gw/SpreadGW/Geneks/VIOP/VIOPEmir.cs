
using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks.VIOP 
{
    public class VIOPEmir
    {
        public string MusteriNo { get; set; }
        public string record_no { get; set; }
        public string EmirNo { get; set; }
        public string AlisSatis { get; set; }
        public string pazar { get; set; }
        public string SozlesmeKodu { get; set; }
        public string EmirTipi { get; set; }
        public decimal Fiyat { get; set; }
        public string OrjEmirFiyatTipi { get; set; }
        public string FiyatTipi { get; set; }
        public string Sure { get; set; }
        public string Vade { get; set; }
        public int Miktar { get; set; }
        public int KalanMiktar { get; set; }
        public string Aciklama { get; set; }
        public string Durum { get; set; }
        public string IptalNedeni { get; set; }
        public string PozisyonKapatma { get; set; }
        public string SpanDurum { get; set; }
        public string emir_giren { get; set; }
        public string strateji_tipi { get; set; }
        public decimal SartliFiyat { get; set; }
        public decimal BISTFiyat { get; set; }
        public string EmirTarihi { get; set; }
        public string BorsaDurum { get; set; }
        public string kanal { get; set; }
        public string strateji_emirno { get; set; }
        public string ip_adresi { get; set; }
        public string emir_no2 { get; set; }

        public VIOPEmir()
        {
        }

        public VIOPEmir(string data)
        {
            var arr = data.Split('|');

            if (arr.Length > 0)
            {
                MusteriNo = arr[0];
                record_no = arr[1];
                EmirNo = arr[2];
                AlisSatis = arr[3];
               // pazar = arr[4];
                SozlesmeKodu = arr[5];
                EmirTipi = arr[6];
                Fiyat =Helper.ParseDecimal(arr[7]);
                OrjEmirFiyatTipi = arr[8];
                FiyatTipi = arr[9];
                Sure = arr[10];
                Vade = arr[11];
                Miktar = int.Parse(arr[12]);
                KalanMiktar = int.Parse(arr[13]);
                Aciklama = arr[14];
                Durum = arr[15];
                IptalNedeni = arr[16];
                PozisyonKapatma = arr[17];
                SpanDurum = arr[18];
                emir_giren = arr[19];
                strateji_tipi = arr[20];
                SartliFiyat = Helper.ParseDecimal(arr[21]);
                BISTFiyat = Helper.ParseDecimal(arr[22]);
                EmirTarihi = arr[23];
                BorsaDurum = arr[24];
                kanal = arr[25];
                strateji_emirno = arr[26];
                ip_adresi = arr[27];
                emir_no2 = arr[28];
            }
        }

    }
}







/*
OK
MSG:Success
musteri_no|record_no|emir_no|alis_satis|pazar|menkul_kodu|emir_tipi|fiyat|orj_emir_yontem|emir_yontem|sure|vade|miktar|kalan_miktar|aciklama|durum
    |iptal_nedeni|pozisyon_kapatma|
    span_durum|
    emir_giren|
    strateji_tipi|
    sartli_fiyat|
    imkb_fiyat|
    emir_tarihi|
    borsa_durum|
    kanal|
    strateji_emirno|
    ip_adresi|
    emir_no2|
    sart_fiyat_tipi|
    sart_fiyat_yon|
    sart_menkul|
    orjinal_emir_turu|
    divide_record_no|
    aksam_seansi

    musteri_no=111
    record_no=1640314
    emir_no=1640314|
    alis_satis=ALIS
    pazar=
    menkul_kodu=F_XU0300422
    emir_tipi=KPY
    fiyat=2239
    orj_emir_yontem=LMT
    emir_yontem=LMT
    sure=GUN
    vade=
    miktar=1
    kalan_miktar=1
    aciklama=NULL
    durum=0
    iptal_nedeni= 
    pozisyon_kapatma=H
    span_durum=Tamam
    emir_giren=111
    strateji_tipi=
    sartli_fiyat=0
    imkb_fiyat=0
    emir_tarihi=06/03/2022 22:52:30
    borsa_durum=
    kanal=FRX
    strateji_emirno=
    ip_adresi=78.181.48.194:62088--192.168.1.35:61932
    emir_no2=1640314
    sart_fiyat_tipi=
    sart_fiyat_yon=
    sart_menkul=
    orjinal_emir_turu=LMT
    divide_record_no=
    aksam_seansi=0

*/
