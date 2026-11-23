using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.SignalR;

namespace SpreadGW.Web;

/// <summary>SignalR grup isimleri.</summary>
public static class HubGroups
{
    /// <summary>Piyasa geneli veriler (pair fiyatları, market time). Giriş yapmış herkes.</summary>
    public const string Market = "market";

    /// <summary>Hesabı belirlenemeyen olaylar güvenli tarafta kalmak için yalnızca admin'lere gider.</summary>
    public const string Admins = "admins";

    public static string Account(long accountId) => $"acc:{accountId}";
}

/// <summary>
/// Tarayıcıların bağlandığı tek hub. Sunucu → istemci mesajları:
///   "pairs"  (PairTick[])            — toplu spread/fiyat güncellemesi
///   "evt"    (string type, string json) — GW olayları (ticket, emir, pozisyon...)
/// </summary>
[Authorize]
public sealed class TradingHub(WebDb db, ILogger<TradingHub> log) : Hub
{
    public override async Task OnConnectedAsync()
    {
        var user = Context.User!;
        var userId = user.GetUserId();

        await Groups.AddToGroupAsync(Context.ConnectionId, HubGroups.Market);
        if (user.IsInRole(Roles.Admin))
            await Groups.AddToGroupAsync(Context.ConnectionId, HubGroups.Admins);

        // Kullanıcı yalnızca kendisine tanımlı hesapların olaylarını alır.
        foreach (var acc in await db.GetUserAccountsAsync(userId))
            await Groups.AddToGroupAsync(Context.ConnectionId, HubGroups.Account(acc.AccountId));

        log.LogInformation("Hub bağlantısı: {User} ({Conn})", user.Identity?.Name, Context.ConnectionId);
        await base.OnConnectedAsync();
    }
}
