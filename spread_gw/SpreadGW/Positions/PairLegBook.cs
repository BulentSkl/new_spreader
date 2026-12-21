namespace SpreadGW.Positions
{
    /// <summary>
    /// Bir pair bacağının (spot ya da vadeli) açık miktarı ve ortalama maliyeti.
    /// Büyüten gerçekleşme ortalamayı miktar ağırlığıyla günceller, küçülten değiştirmez,
    /// yön değiştiren gerçekleşmede ortalama gerçekleşme fiyatı olur, sıfırda sıfırlanır.
    /// </summary>
    public sealed class LegAverage
    {
        public long Qty { get; private set; }
        public decimal Avg { get; private set; }

        public void Apply(string side, long qty, decimal price)
        {
            if (qty <= 0)
                return;
            long d = side == "B" ? qty : -qty;

            if (Qty == 0 || (Qty > 0) == (d > 0))
            {
                Avg = (Avg * Math.Abs(Qty) + price * qty) / (Math.Abs(Qty) + qty);
                Qty += d;
                return;
            }

            long next = Qty + d;
            if (next == 0)
                Avg = 0;
            else if ((next > 0) != (Qty > 0))
                Avg = price;
            Qty = next;
        }

        public void Reset()
        {
            Qty = 0;
            Avg = 0;
        }
    }

    /// <summary>
    /// Pair'in iki bacağı. Ortalama spread = (vadeli ort. − spot ort.) × 100; ticket'ların
    /// AvgSpread'i ile aynı birim (kuruş).
    /// </summary>
    public sealed class PairLegs
    {
        public LegAverage Future { get; } = new();
        public LegAverage Spot { get; } = new();

        /// <summary>
        /// Bacak miktarları pair pozisyonuyla tutuyorsa true. Gerçekleşme geçmişi eksikse
        /// (pozisyon kayıt başlangıcından önce açılmış, elle düzeltilmiş vb.) false olur ve
        /// ortalama spread hesaplanmaz; DB'deki değer korunur. Pozisyon kapanınca yeniden true.
        /// </summary>
        public bool Trusted { get; set; } = true;

        /// <summary>Vadeli/VİOP (V) ve FRA vadeli (F) bacağı; diğerleri spot (S, N).</summary>
        public static bool IsFutureMarket(string market) => market == "V" || market == "F";

        public void Apply(string market, string side, long qty, decimal price) =>
            (IsFutureMarket(market) ? Future : Spot).Apply(side, qty, price);

        public bool Matches(PairPosition pos) =>
            Future.Qty == pos.Future_Quantity && Spot.Qty == pos.Spot_Quantity;

        /// <summary>İki bacak da açıksa ortalama spread; değilse null.</summary>
        public double? AvgSpread() =>
            Future.Qty != 0 && Spot.Qty != 0 ? (double)((Future.Avg - Spot.Avg) * 100m) : null;

        public void Reset()
        {
            Future.Reset();
            Spot.Reset();
            Trusted = true;
        }
    }
}

namespace SpreadGW.Positions
{
    /// <summary>bist_executions satırı (pair bacak hesabı ve gerçekleşme bağlama için).</summary>
    public sealed record PairExecutionRow(long Id, long PairId, string Symbol, string Market, string Side,
        long Qty, decimal Price, DateTime TimeStamp, string OrderToken);
}
