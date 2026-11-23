using System.Collections.Concurrent;
using Microsoft.AspNetCore.SignalR;
using Newtonsoft.Json.Linq;
using SpreadGW.ClientService;

namespace SpreadGW.Web;

/// <summary>Tarayıcıya giden sıkıştırılmış pair güncellemesi.</summary>
public sealed record PairTick(
    long PairId,
    decimal SpotBid, decimal SpotAsk,
    decimal FutureBid, decimal FutureAsk,
    double BidSpreadMM, double AskSpreadMM,
    double BidSpreadLM, double AskSpreadLM,
    double BidYieldMM, double AskYieldMM,
    double BidYieldLM, double AskYieldLM)
{
    public static PairTick From(SpreadPair p) => new(
        p.PairID, p.SpotBid, p.SpotAsk, p.FutureBid, p.FutureAsk,
        p.BidSpread_MM, p.AskSpread_MM, p.BidSpread_LM, p.AskSpread_LM,
        p.BidYield_MM, p.AskYield_MM, p.BidYield_LM, p.AskYield_LM);
}

/// <summary>
/// Gateway iç olaylarını SignalR'a aktaran köprü.
/// Gateway kodu singleton tabanlı olduğu için <see cref="Instance"/> üzerinden erişilir;
/// web host'u başlamadan (ör. testlerde) null olabilir.
/// </summary>
public sealed class WebBridge
{
    public static WebBridge? Instance { get; private set; }

    private readonly IHubContext<TradingHub> _hub;
    private readonly ILogger<WebBridge> _log;

    // Her pair için yalnızca son değer tutulur; periyodik olarak toplu gönderilir.
    private readonly ConcurrentDictionary<long, PairTick> _pendingPairs = new();

    // Market geneli (hesaptan bağımsız) paket tipleri
    private static readonly HashSet<OutPacketType> MarketWide =
    [
        OutPacketType.PairData, OutPacketType.MarketTime,
        OutPacketType.LadderSnapshot, OutPacketType.LadderDelta,
    ];

    public WebBridge(IHubContext<TradingHub> hub, ILogger<WebBridge> log)
    {
        _hub = hub;
        _log = log;
        Instance = this;
    }

    /// <summary>Gateway'in hesapladığı son pair değerlerinin önbelleği.</summary>
    public void PublishPair(SpreadPair pair) => _pendingPairs[pair.PairID] = PairTick.From(pair);

    public void PublishTick(PairTick tick) => _pendingPairs[tick.PairId] = tick;

    /// <summary>Bekleyen pair güncellemelerini tek mesajda gönderir.</summary>
    public async Task FlushPairsAsync(CancellationToken ct)
    {
        if (_pendingPairs.IsEmpty) return;

        var batch = new List<PairTick>(_pendingPairs.Count);
        foreach (var id in _pendingPairs.Keys)
            if (_pendingPairs.TryRemove(id, out var tick))
                batch.Add(tick);

        if (batch.Count > 0)
            await _hub.Clients.Group(HubGroups.Market).SendAsync("pairs", batch, ct);
    }

    /// <summary>
    /// GW'nin TCP client'larına gönderdiği JSON paketin bir kopyasını web'e iletir.
    /// Paket hesap bilgisi (AccountID) taşıyorsa yalnızca o hesabın grubuna gider.
    /// </summary>
    public void Forward(OutPacketType type, string json)
    {
        try
        {
            var name = type.ToString();

            if (MarketWide.Contains(type))
            {
                _ = _hub.Clients.Group(HubGroups.Market).SendAsync("evt", name, json);
                return;
            }

            var accountIds = ExtractAccountIds(json);
            if (accountIds.Count == 0)
            {
                // Hesabı belirsiz paketler: güvenli tarafta kal, yalnızca admin'lere.
                _ = _hub.Clients.Group(HubGroups.Admins).SendAsync("evt", name, json);
                return;
            }

            foreach (var accId in accountIds)
                _ = _hub.Clients.Group(HubGroups.Account(accId)).SendAsync("evt", name, json);
        }
        catch (Exception ex)
        {
            _log.LogWarning(ex, "Web forward hatası ({Type})", type);
        }
    }

    private static HashSet<long> ExtractAccountIds(string json)
    {
        var result = new HashSet<long>();
        JToken token;
        try { token = JToken.Parse(json); }
        catch { return result; }

        void Collect(JToken t)
        {
            if (t is JObject o &&
                o.GetValue("AccountID", StringComparison.OrdinalIgnoreCase) is JToken v &&
                v.Type is JTokenType.Integer or JTokenType.String &&
                long.TryParse(v.ToString(), out var id) && id > 0)
                result.Add(id);
        }

        if (token is JArray arr)
            foreach (var item in arr) Collect(item);
        else
            Collect(token);

        return result;
    }
}

/// <summary>Pair güncellemelerini sabit aralıkla toplu gönderen servis.</summary>
public sealed class PairPushService(WebBridge bridge, IConfiguration config, ILogger<PairPushService> log)
    : BackgroundService
{
    protected override async Task ExecuteAsync(CancellationToken stoppingToken)
    {
        var interval = TimeSpan.FromMilliseconds(config.GetValue("Web:PairPushIntervalMs", 200));
        using var timer = new PeriodicTimer(interval);
        while (await timer.WaitForNextTickAsync(stoppingToken))
        {
            try { await bridge.FlushPairsAsync(stoppingToken); }
            catch (OperationCanceledException) { break; }
            catch (Exception ex) { log.LogWarning(ex, "Pair push hatası"); }
        }
    }
}
