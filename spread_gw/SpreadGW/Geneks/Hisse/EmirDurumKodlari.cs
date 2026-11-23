using SpreadGW.Geneks;
using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks.Hisse
{
    public static class EmirDurumKodlari
    {
        public static EmirDurumKod varsayilan = new EmirDurumKod(-18, "Tanimsiz", OrderStatus.UNKNOWN);

        private static Dictionary<int, EmirDurumKod> kodlar = new Dictionary<int, EmirDurumKod>() {
            { -18, new EmirDurumKod(-18, "İptal isteği borsaya iletildi", OrderStatus.PENDING_CANCEL)},
            { -17, new EmirDurumKod(-17, "İptal isteği borsaya iletilecek", OrderStatus.PENDING_CANCEL)},
            { -15, new EmirDurumKod(-15, "Eski", OrderStatus.REPLACED)},
            { -10, new EmirDurumKod(-10, "Emir iptal edildi", OrderStatus.CANCELED)},
            { -7, new EmirDurumKod(-7, "Emir Hatalı", OrderStatus.REJECTED)},
            { -5, new EmirDurumKod(-5, "Bakiye Yetersiz", OrderStatus.REJECTED)},
            { -3, new EmirDurumKod(-3, "Kısmı İptal", OrderStatus.CANCELED)},
            { -2, new EmirDurumKod(-2, "Düzeltilmiş", OrderStatus.REPLACED)},
            { -1, new EmirDurumKod(-1, "Düzeltilmiş", OrderStatus.REPLACED)},
            { 0, new EmirDurumKod(0, "Borsaya iletilecek", OrderStatus.PENDING_NEW)},
            { 1, new EmirDurumKod(1, "Borsaya iletildi", OrderStatus.NEW)},
            { 9, new EmirDurumKod(9, "Gerceklesti", OrderStatus.FILLED)},
        };

        public static EmirDurumKod GetDurumKod(int kod)
        {
            if (kodlar.TryGetValue(kod, out var value))
                return value;
            else return varsayilan;
        }
    }
}
