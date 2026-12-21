namespace SpreadGW.Web;

// Tarayıcıdan gelen komutlar (SignalR hub metodları). Kullanıcı kimliği, Owner/Username ve
// emir referansı (ShortCode) her zaman sunucuda oturumdan alınır; istemciden kabul edilmez.

public sealed record CommandResult(bool Ok, string? Error = null, long? Id = null)
{
    public static CommandResult Success(long? id = null) => new(true, null, id);
    public static CommandResult Fail(string error) => new(false, error);
}

/// <summary>Komutu gönderen kullanıcı (hub tarafından doldurulur).</summary>
public sealed record CommandUser(long UserId, string UserName, string ShortCode, bool IsAdmin);

public sealed record NewTicketCmd(long AccountId, long PairId, string Side, long Quantity, double Spread, int ExecType, string? ExecParams);
public sealed record ReplaceTicketCmd(long AccountId, long TicketId, double Spread);
public sealed record CancelTicketCmd(long AccountId, long TicketId);

/// <summary>Market: "S" (spot) / "V" (VİOP). Price gerçek fiyat; tick'e sunucuda çevrilir.</summary>
public sealed record ManualOrderCmd(long AccountId, string Market, long OrderbookId, long PairId, string Side, decimal Price, int Qty, bool OffHours);
public sealed record ReplaceOrderCmd(long AccountId, string OrderToken, long OrderbookId, string Channel, string Side, decimal Price, long Qty);
public sealed record CancelOrderCmd(long AccountId, string OrderToken, string Channel);

public sealed record StopOrderCmd(long AccountId, long? StopOrderId, long OrderbookId, string Side, int Qty, int RuleType, decimal RuleValue, int Status);
public sealed record CancelStopOrderCmd(long AccountId, long StopOrderId);

/// <summary>Pair'e bağlanmamış gerçekleşmeleri (ladder / elle emir) spread pozisyonuna bağlar.</summary>
public sealed record AssignExecutionsCmd(long AccountId, long PairId, long[] ExecutionIds);

public sealed record JobCmd(long AccountId, long? JobId, string JobType, string JobName, string Status, string Parameters);
