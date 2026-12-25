using SpreadGW.Engine;
using SpreadGW.DB;
using SpreadGW.Positions;

namespace SpreadGW.Web;

// Tarayıcıya giden sözleşme. web/src/api/types.ts ile senkron tutulmalı.
// Domain sınıfları doğrudan serileştirilmez: alan adları (Future_Quantity vb.) ve iç durum
// web sözleşmesine sızmasın, değişiklikler tek yerden yönetilsin.

public sealed record TicketDto(
    long TicketId, long AccountId, long PairId, string Ticker, string Side,
    long Quantity, long CumQty, long LeavesQty, double Spread, double AvgSpread,
    DateTime TimeStamp, string Status, string Owner, string Reason, int ExecType, string ExecParams)
{
    public static TicketDto From(BaseTicket t) => new(
        t.TicketID, t.AccountID, t.PairID, t.Ticker ?? "", t.Side ?? "",
        t.Quantity, t.CumQty, t.LeavesQty, t.Spread, t.AvgSpread,
        t.TimeStamp, t.Status ?? "", t.Owner ?? "", t.Reason ?? "", (int)t.ExecType, t.ExecParams ?? "");
}

public sealed record OrderDto(
    long OrderBookId, string Symbol, string OrderToken, string OrigOrderToken, string Channel,
    long TicketId, long PairId, long AccountId, string Side, long OrderId,
    long Quantity, long CumQty, long LeavesQty, decimal Price, decimal AvgPrice,
    long TimeInForce, long OrderState, string OrderStatus, string Description, long CancelReason, string StatusReason, DateTime TimeStamp)
{
    public static OrderDto From(BIST_Order o) => new(
        o.OrderBookID, o.Symbol ?? "", o.OrderToken ?? "", o.OrigOrderToken ?? "", o.Channel ?? "",
        o.TicketID, o.PairID, o.AccountID, o.Side ?? "", o.OrderID,
        o.Quantity, o.CumQty, o.LeavesQty, o.Price, o.AvgPrice,
        o.TimeInForce, o.OrderState, o.OrderStatus ?? "", o.Description ?? "", o.CancelReason,
        OrderReasons.For(o.OrderStatus, o.CancelReason), o.TimeStamp);
}

public sealed record PairPositionDto(
    long PairId, long AccountId, long FutureQty, long SpotQty, double AvgSpread, double AdjAvgSpread,
    DateTime LastUpdate, bool HasError, string ErrorMessage)
{
    public static PairPositionDto From(PairPosition p) => new(
        p.PairID, p.AccountID, p.Future_Quantity, p.Spot_Quantity, p.AvgSpread, p.AdjAvgSpread,
        p.LastUpdate, p.HasError != 0, p.ErrorMessage ?? "");
}

/// <summary>Pair'e bağlanmamış gerçekleşme ("Eksik bacağı tamamla" penceresi). Market: S/V/N/F.</summary>
public sealed record UnassignedExecutionDto(long Id, string Symbol, string Market, string Side, long Qty, decimal Price,
    DateTime TimeStamp, string OrderToken, bool IsFuture)
{
    public static UnassignedExecutionDto From(PairExecutionRow r) =>
        new(r.Id, r.Symbol, r.Market, r.Side, r.Qty, r.Price, r.TimeStamp, r.OrderToken, PairLegs.IsFutureMarket(r.Market));
}

public sealed record SymbolPositionDto(long AccountId, string Symbol, string Market, string Side, long OpenQty, decimal AvgPrice)
{
    public static SymbolPositionDto From(SymbolPosSum s) =>
        new(s.AccountID, s.Symbol ?? "", s.Market ?? "", s.Side ?? "", s.OpenQty, s.AvgPrice);
}

public sealed record BackOfficePositionDto(long AccountId, string Market, string Symbol, decimal StartOfNet, decimal NetPosition);

/// <summary>Ladder seviyesi: [fiyat, miktar, emir adedi]. Fiyat gerçek fiyattır (tick değil).</summary>
public sealed record LadderLevelDto(decimal Price, long Qty, int Count);

public sealed record LadderSnapshotDto(
    long OrderbookId, string Symbol, decimal UpperLimit, decimal LowerLimit, decimal Vwap,
    List<LadderLevelDto> Bids, List<LadderLevelDto> Asks)
{
    public static LadderSnapshotDto From(LadderBook b, decimal mult)
    {
        decimal P(long raw) => mult == 0 ? raw : raw / mult;
        return new(b.OrderbookId, b.Symbol, P(b.UpperLimit), P(b.LowerLimit), P(b.Vwap),
            b.Bids.Select(kv => new LadderLevelDto(P(kv.Key), kv.Value.Qty, kv.Value.Count)).ToList(),
            b.Asks.Select(kv => new LadderLevelDto(P(kv.Key), kv.Value.Qty, kv.Value.Count)).ToList());
    }
}

/// <summary>Değişen seviyeler; Qty = 0 seviyenin silindiğini belirtir.</summary>
public sealed record LadderDeltaDto(long OrderbookId, decimal Vwap, List<LadderLevelDto> Bids, List<LadderLevelDto> Asks);

/// <summary>Hesabın anlık durumu (ilk yükleme). Stop emirler ayrıca DB'den eklenir.</summary>
public sealed record AccountSnapshot(
    List<TicketDto> Tickets, List<OrderDto> Orders, List<PairPositionDto> PairPositions,
    List<SymbolPositionDto> SymbolPositions, List<SpreadGW.Geneks.MarginInfo> Margins);

/// <summary>Açık pozisyondaki sembolün en iyi alış/satışı (pair tanımından bağımsız).</summary>
public sealed record SymbolPriceDto(string Symbol, decimal Bid, decimal Ask, long ContractSize);

public sealed record SymbolDto(
    long OrderbookId, string Code, long ProductType, long ContractSize, decimal PriceMultiplier,
    DateTime ExpireDate, decimal Bid, decimal Ask);

/// <summary>
/// Engine'de hesaplanan endeks (Σ fiyat × pay adedi / divisor). MissingBid/Ask &gt; 0: o taraftaki bazı
/// hisselerde fiyat yok, yedek (son işlem/referans) kullanıldı; değer gerçekleşebilir değil.
/// Valid = false: divisor tanımsız/kaldırılmış ya da orderbook'u bulunamayan bileşen var.
/// </summary>
public sealed record IndexValueDto(
    string Name, double Last, double Bid, double Ask, double Mid, double Divisor,
    int Components, int Unresolved, int MissingBid, int MissingAsk, int MissingLast, bool Valid, DateTime Time)
{
    public static IndexValueDto From(spreadgw.IndexValue v, long timestampMs) => new(
        v.Name ?? "", v.Last, v.Bid, v.Ask, v.Mid, v.Divisor,
        v.Components, v.Unresolved, v.MissingBid, v.MissingAsk, v.MissingLast,
        v.Divisor > 0 && v.Components > 0 && v.Unresolved == 0,
        timestampMs > 0 ? DateTimeOffset.FromUnixTimeMilliseconds(timestampMs).LocalDateTime : DateTime.Now);
}

/// <summary>
/// Spread grafiği bar'ı. <see cref="Time"/>: bar başlangıcı, yerel (İstanbul) duvar saati UTC'ymiş gibi
/// Unix saniyesi — grafik kütüphanesi saatleri UTC gösterdiği için ekranda yerel saat görünür.
/// a* = ask spread, b* = bid spread, ay/by = yıllık getiri.
/// </summary>
public sealed record ChartBarDto(
    long Time,
    double Ao, double Ah, double Al, double Ac,
    double Bo, double Bh, double Bl, double Bc,
    double Ay, double By)
{
    public static long ToTime(long ticks) => (ticks - DateTime.UnixEpoch.Ticks) / TimeSpan.TicksPerSecond;
    public static long ToTicks(long time) => DateTime.UnixEpoch.Ticks + time * TimeSpan.TicksPerSecond;

    public static ChartBarDto From(OHLC b) => new(ToTime(b.Timestamp),
        b.AOpen, b.AHigh, b.ALow, b.AClose, b.BOpen, b.BHigh, b.BLow, b.BClose, b.AYield, b.BYield);
}

/// <summary>Canlı bar güncellemesi (SignalR "chartBar").</summary>
public sealed record ChartBarUpdateDto(long PairId, string Frame, ChartBarDto Bar);
