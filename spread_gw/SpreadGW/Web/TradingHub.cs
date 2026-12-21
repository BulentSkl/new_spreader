using System.Security.Claims;
using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.SignalR;

namespace SpreadGW.Web;

/// <summary>SignalR grup isimleri.</summary>
public static class HubGroups
{
    /// <summary>Piyasa geneli veriler (pair fiyatları, market time). Giriş yapmış herkes.</summary>
    public const string Market = "market";

    public static string Account(long accountId) => $"acc:{accountId}";
    public static string Ladder(long orderbookId) => $"ladder:{orderbookId}";
    /// <summary>Spread grafiği; anahtar <see cref="WebBridge.ChartKey"/> ("pairId:frame").</summary>
    public static string Chart(string key) => $"chart:{key}";
}

/// <summary>
/// Tarayıcıların bağlandığı tek hub.
///  Sunucu → istemci: <see cref="HubEvents"/> (tipli olaylar)
///  İstemci → sunucu: aşağıdaki komut metodları. Her hesap komutunda kullanıcının o hesaba
///  yetkisi sunucuda doğrulanır; kullanıcı adı/ShortCode oturumdan alınır.
/// </summary>
[Authorize]
public sealed class TradingHub(WebDb db, WebBridge bridge, IServiceProvider sp, ILogger<TradingHub> log) : Hub
{
    private const string AccountsKey = "accounts";

    /// <summary>Gateway kapalıysa (demo/web-only mod) null.</summary>
    private Gateway? Gw => sp.GetService<Gateway>();

    public override async Task OnConnectedAsync()
    {
        var user = Context.User!;
        await Groups.AddToGroupAsync(Context.ConnectionId, HubGroups.Market);

        // Kullanıcı yalnızca kendisine tanımlı hesapların olaylarını alır ve komut gönderebilir.
        var accounts = (await db.GetUserAccountsAsync(user.GetUserId())).Select(a => a.AccountId).ToHashSet();
        Context.Items[AccountsKey] = accounts;
        foreach (var id in accounts)
            await Groups.AddToGroupAsync(Context.ConnectionId, HubGroups.Account(id));

        log.LogInformation("Hub bağlantısı: {User} ({Conn}), hesaplar: {Accounts}",
            user.Identity?.Name, Context.ConnectionId, string.Join(",", accounts));
        await base.OnConnectedAsync();
    }

    public override Task OnDisconnectedAsync(Exception? exception)
    {
        bridge.ChartConnectionClosed(Context.ConnectionId);
        return base.OnDisconnectedAsync(exception);
    }

    // ---------------- yetki yardımcıları ----------------

    private CommandUser CurrentUser()
    {
        var u = Context.User!;
        return new CommandUser(u.GetUserId(), u.Identity!.Name!,
            u.FindFirstValue(ClaimsExtensions.ShortCodeClaim) ?? "", u.IsInRole(Roles.Admin));
    }

    private bool CanUse(long accountId) =>
        Context.Items.TryGetValue(AccountsKey, out var o) && o is HashSet<long> set && set.Contains(accountId);

    private async Task<CommandResult> RunAsync(long accountId, string name, Func<Gateway, Task<CommandResult>> action)
    {
        if (!CanUse(accountId))
        {
            log.LogWarning("Yetkisiz komut: {User} → {Cmd} (hesap {Acc})", Context.User?.Identity?.Name, name, accountId);
            return CommandResult.Fail("Bu hesap için yetkiniz yok.");
        }
        var gw = Gw;
        if (gw is null) return CommandResult.Fail("Gateway bu sunucuda çalışmıyor (demo mod).");
        try
        {
            var r = await action(gw);
            log.LogInformation("Komut {Cmd} hesap={Acc} kullanıcı={User} → {Result}",
                name, accountId, Context.User?.Identity?.Name, r.Ok ? "OK" : r.Error);
            return r;
        }
        catch (Exception ex)
        {
            log.LogError(ex, "Komut hatası: {Cmd}", name);
            return CommandResult.Fail("Sunucu hatası: " + ex.Message);
        }
    }

    // ---------------- Ticket ----------------

    public Task<CommandResult> NewTicket(NewTicketCmd c) =>
        RunAsync(c.AccountId, nameof(NewTicket), gw => gw.NewTicketAsync(c, CurrentUser()));

    public Task<CommandResult> ReplaceTicket(ReplaceTicketCmd c) =>
        RunAsync(c.AccountId, nameof(ReplaceTicket), gw => gw.ReplaceTicketAsync(c));

    public Task<CommandResult> CancelTicket(CancelTicketCmd c) =>
        RunAsync(c.AccountId, nameof(CancelTicket), gw => gw.CancelTicketAsync(c));

    // ---------------- Emir ----------------

    public Task<CommandResult> ManualOrder(ManualOrderCmd c) =>
        RunAsync(c.AccountId, nameof(ManualOrder), gw => gw.ManualOrderAsync(c, CurrentUser()));

    public Task<CommandResult> ReplaceOrder(ReplaceOrderCmd c) =>
        RunAsync(c.AccountId, nameof(ReplaceOrder), gw => gw.ReplaceOrderAsync(c));

    public Task<CommandResult> CancelOrder(CancelOrderCmd c) =>
        RunAsync(c.AccountId, nameof(CancelOrder), gw => gw.CancelOrderAsync(c));

    public Task<CommandResult> StopOrder(StopOrderCmd c) =>
        RunAsync(c.AccountId, nameof(StopOrder), gw => gw.StopOrderAsync(c));

    public Task<CommandResult> CancelStopOrder(CancelStopOrderCmd c) =>
        RunAsync(c.AccountId, nameof(CancelStopOrder), gw => gw.CancelStopOrderAsync(c));

    // ---------------- Bot / Job ----------------

    public Task<CommandResult> UpdateJob(JobCmd c) =>
        RunAsync(c.AccountId, nameof(UpdateJob), gw => gw.JobAsync(c, CurrentUser()));

    // ---------------- Hesap işlemleri ----------------

    public Task<CommandResult> BrokerLogin(long accountId) =>
        RunAsync(accountId, nameof(BrokerLogin), gw => Task.FromResult(gw.BrokerLogin(accountId)));

    public Task<CommandResult> ReloadPositions(long accountId) =>
        RunAsync(accountId, nameof(ReloadPositions), gw => Task.FromResult(gw.ReloadPositions(accountId)));

    public Task<CommandResult> RebuildSymbolPositions(long accountId) =>
        RunAsync(accountId, nameof(RebuildSymbolPositions), gw => Task.FromResult(gw.RebuildSymbolPositions(accountId)));

    public Task<CommandResult> AssignExecutionsToPair(AssignExecutionsCmd c) =>
        RunAsync(c.AccountId, nameof(AssignExecutionsToPair), gw => Task.Run(() => gw.AssignExecutionsToPair(c, CurrentUser())));

    public Task<CommandResult> RequestBackOfficePositions(long accountId) =>
        RunAsync(accountId, nameof(RequestBackOfficePositions), gw => Task.Run(() => gw.RequestBackOfficePositions(accountId)));

    // ---------------- Admin ----------------

    [Authorize(Roles = Roles.Admin)]
    public async Task<CommandResult> ReloadPairs()
    {
        var gw = Gw;
        if (gw is null) return CommandResult.Fail("Gateway bu sunucuda çalışmıyor (demo mod).");
        log.LogInformation("ReloadPairs: {User}", Context.User?.Identity?.Name);
        return await gw.ReloadPairsAsync();
    }

    // ---------------- Ladder ----------------

    public async Task SubscribeLadder(long orderbookId)
    {
        await Groups.AddToGroupAsync(Context.ConnectionId, HubGroups.Ladder(orderbookId));
        if (Gw is { } gw && await gw.SubscribeLadderAsync(orderbookId) is { } snap)
            await Clients.Caller.SendAsync(HubEvents.LadderSnapshot, snap);
    }

    public Task UnsubscribeLadder(long orderbookId) =>
        Groups.RemoveFromGroupAsync(Context.ConnectionId, HubGroups.Ladder(orderbookId));

    // ---------------- Spread grafiği ----------------

    /// <summary>Pair/zaman diliminin canlı bar'larına abone olur (geçmiş: GET /api/market/chart/{pairId}).</summary>
    public async Task SubscribeChart(long pairId, string frame)
    {
        if (!DB.ChartDB.IsValidFrame(frame)) return;
        var key = WebBridge.ChartKey(pairId, frame);
        await Groups.AddToGroupAsync(Context.ConnectionId, HubGroups.Chart(key));
        bridge.ChartSubscribed(Context.ConnectionId, key);
    }

    public async Task UnsubscribeChart(long pairId, string frame)
    {
        if (!DB.ChartDB.IsValidFrame(frame)) return;
        var key = WebBridge.ChartKey(pairId, frame);
        bridge.ChartUnsubscribed(Context.ConnectionId, key);
        await Groups.RemoveFromGroupAsync(Context.ConnectionId, HubGroups.Chart(key));
    }
}
