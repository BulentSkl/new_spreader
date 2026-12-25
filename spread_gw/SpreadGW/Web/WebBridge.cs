using System.Collections.Concurrent;
using Microsoft.AspNetCore.SignalR;
using SpreadGW.DB;
using SpreadGW.Engine;
using SpreadGW.Geneks;
using SpreadGW.Positions;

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

/// <summary>SignalR olay adları (web/src/api/hub.ts ile aynı).</summary>
public static class HubEvents
{
    public const string Pairs = "pairs";
    public const string MarketTime = "marketTime";
    public const string Ticket = "ticket";
    public const string Order = "order";
    public const string PairPosition = "pairPosition";
    public const string SymbolPositions = "symbolPositions";
    /// <summary>Hesabın açık pozisyonlarındaki sembollerin fiyatları (saniyede bir, tam liste).</summary>
    public const string SymbolPrices = "symbolPrices";
    public const string PositionsReloaded = "positionsReloaded";
    public const string Margin = "margin";
    public const string Job = "job";
    public const string StopOrder = "stopOrder";
    public const string BackOfficePositions = "backOfficePositions";
    public const string LadderSnapshot = "ladderSnapshot";
    public const string LadderDelta = "ladderDelta";
    /// <summary>Spread grafiği canlı bar'ı (yalnızca o pair/zaman dilimine abone olanlara).</summary>
    public const string ChartBar = "chartBar";
    /// <summary>Pair tanımları değişti; istemci /api/market/pairs'i yeniden çeker.</summary>
    public const string PairsChanged = "pairsChanged";
    /// <summary>Değişen endeks değerleri (engine'de hesaplanan); ilk durum /api/market/indices.</summary>
    public const string IndexValues = "indexValues";
}

/// <summary>
/// Gateway olaylarını tarayıcılara ileten tek nokta. Hesaba ait olaylar yalnızca o hesabın
/// grubuna gider (kullanıcı sadece yetkili olduğu hesapların grubundadır).
/// Yüksek frekanslı akışlar (pair, ladder) biriktirilip <see cref="FlushAsync"/> ile toplu gönderilir.
/// </summary>
public sealed class WebBridge(IHubContext<TradingHub> hub, ILogger<WebBridge> log)
{
    private readonly ConcurrentDictionary<long, PairTick> _pendingPairs = new();
    private readonly ConcurrentDictionary<long, PendingLadder> _pendingLadders = new();
    private readonly ConcurrentDictionary<string, IndexValueDto> _indexValues = new();
    private readonly ConcurrentDictionary<string, IndexValueDto> _pendingIndices = new();

    // Spread grafiği: yalnızca en az bir abonesi olan pair/zaman dilimlerinin bar'ları biriktirilir.
    private readonly ConcurrentDictionary<string, OHLC> _pendingBars = new();
    private readonly ConcurrentDictionary<string, int> _chartSubCounts = new();
    private readonly Dictionary<string, HashSet<string>> _chartSubsByConn = new();
    private readonly Lock _chartSubLock = new();

    private sealed class PendingLadder
    {
        public readonly Lock Sync = new();
        public decimal Vwap;
        public readonly Dictionary<decimal, LadderLevelDto> Bids = new();
        public readonly Dictionary<decimal, LadderLevelDto> Asks = new();
    }

    // ---------------- Piyasa ----------------

    public void PublishPair(SpreadPair pair) => _pendingPairs[pair.PairID] = PairTick.From(pair);
    public void PublishTick(PairTick tick) => _pendingPairs[tick.PairId] = tick;

    public void PublishIndex(IndexValueDto v)
    {
        _indexValues[v.Name] = v;
        _pendingIndices[v.Name] = v;
    }

    /// <summary>Engine'den gelen son endeks değerleri.</summary>
    public List<IndexValueDto> IndexValues() => _indexValues.Values.OrderBy(v => v.Name).ToList();

    public void MarketTime(long seconds) => Send(HubGroups.Market, HubEvents.MarketTime, seconds);
    public void PairsChanged() => Send(HubGroups.Market, HubEvents.PairsChanged, DateTime.Now);

    public Task LadderSnapshotTo(string connectionId, LadderSnapshotDto snap) =>
        hub.Clients.Client(connectionId).SendAsync(HubEvents.LadderSnapshot, snap);

    public void LadderSnapshot(LadderSnapshotDto snap)
    {
        _pendingLadders.TryRemove(snap.OrderbookId, out _); // snapshot bekleyen delta'ları geçersiz kılar
        Send(HubGroups.Ladder(snap.OrderbookId), HubEvents.LadderSnapshot, snap);
    }

    /// <param name="side">0 = bid, 1 = ask</param>
    public void LadderLevel(long orderbookId, decimal vwap, sbyte side, LadderLevelDto level)
    {
        var p = _pendingLadders.GetOrAdd(orderbookId, _ => new PendingLadder());
        lock (p.Sync)
        {
            p.Vwap = vwap;
            (side == 0 ? p.Bids : p.Asks)[level.Price] = level;
        }
    }

    // ---------------- Hesaba ait olaylar ----------------

    public void TicketUpdated(BaseTicket t) => SendAcc(t.AccountID, HubEvents.Ticket, TicketDto.From(t));
    public void OrderUpdated(BIST_Order o) => SendAcc(o.AccountID, HubEvents.Order, OrderDto.From(o));
    public void PairPositionUpdated(PairPosition p) => SendAcc(p.AccountID, HubEvents.PairPosition, PairPositionDto.From(p));

    /// <summary>Değişen sembol pozisyon özetleri (diff).</summary>
    public void SymbolPositionsChanged(long accountId, IEnumerable<SymbolPosSum> items)
    {
        var list = items.Select(SymbolPositionDto.From).ToList();
        if (list.Count > 0) SendAcc(accountId, HubEvents.SymbolPositions, list);
    }

    public void SymbolPrices(long accountId, List<SymbolPriceDto> items)
    {
        if (items.Count > 0) SendAcc(accountId, HubEvents.SymbolPrices, items);
    }

    /// <summary>Pozisyonlar sunucuda yeniden kuruldu; istemci tam listeyi yeniden çekmeli.</summary>
    public void PositionsReloaded(long accountId) => SendAcc(accountId, HubEvents.PositionsReloaded, accountId);

    public void MarginUpdated(MarginInfo m) => SendAcc(m.AccountID, HubEvents.Margin, m);
    public void JobUpdated(BotJob j) => SendAcc(j.AccountID, HubEvents.Job, j);
    public void StopOrderUpdated(StopOrderInfo s) => SendAcc(s.AccountId, HubEvents.StopOrder, s);

    public void BackOfficePositions(long accountId, string market, List<BackOfficePositionDto> items) =>
        SendAcc(accountId, HubEvents.BackOfficePositions, new { accountId, market, items });

    // ---------------- Spread grafiği ----------------

    public static string ChartKey(long pairId, string frame) => $"{pairId}:{frame}";

    /// <summary>OHLCManager'dan her bar güncellemesinde çağrılır (sıcak yol: abone yoksa hiçbir şey yapmaz).</summary>
    public void PublishBar(OHLC bar)
    {
        var key = ChartKey(bar.PairID, bar.Frame);
        if (_chartSubCounts.ContainsKey(key)) _pendingBars[key] = bar;
    }

    public void ChartSubscribed(string connectionId, string key)
    {
        lock (_chartSubLock)
        {
            if (!_chartSubsByConn.TryGetValue(connectionId, out var set))
                _chartSubsByConn[connectionId] = set = new HashSet<string>();
            if (set.Add(key)) _chartSubCounts.AddOrUpdate(key, 1, (_, n) => n + 1);
        }
    }

    public void ChartUnsubscribed(string connectionId, string key)
    {
        lock (_chartSubLock)
        {
            if (_chartSubsByConn.TryGetValue(connectionId, out var set) && set.Remove(key))
                DecChartSub(key);
        }
    }

    public void ChartConnectionClosed(string connectionId)
    {
        lock (_chartSubLock)
        {
            if (!_chartSubsByConn.Remove(connectionId, out var set)) return;
            foreach (var key in set) DecChartSub(key);
        }
    }

    private void DecChartSub(string key)
    {
        var n = _chartSubCounts.AddOrUpdate(key, 0, (_, c) => c - 1);
        if (n <= 0)
        {
            _chartSubCounts.TryRemove(key, out _);
            _pendingBars.TryRemove(key, out _);
        }
    }

    // ---------------- Toplu gönderim ----------------

    public async Task FlushAsync(CancellationToken ct)
    {
        if (!_pendingPairs.IsEmpty)
        {
            var batch = new List<PairTick>(_pendingPairs.Count);
            foreach (var id in _pendingPairs.Keys)
                if (_pendingPairs.TryRemove(id, out var tick))
                    batch.Add(tick);
            if (batch.Count > 0)
                await hub.Clients.Group(HubGroups.Market).SendAsync(HubEvents.Pairs, batch, ct);
        }

        if (!_pendingIndices.IsEmpty)
        {
            var batch = new List<IndexValueDto>(_pendingIndices.Count);
            foreach (var name in _pendingIndices.Keys)
                if (_pendingIndices.TryRemove(name, out var v))
                    batch.Add(v);
            if (batch.Count > 0)
                await hub.Clients.Group(HubGroups.Market).SendAsync(HubEvents.IndexValues, batch, ct);
        }

        foreach (var key in _pendingBars.Keys)
        {
            if (!_pendingBars.TryRemove(key, out var bar)) continue;
            var dto = new ChartBarUpdateDto(bar.PairID, bar.Frame, ChartBarDto.From(bar.Clone()));
            await hub.Clients.Group(HubGroups.Chart(key)).SendAsync(HubEvents.ChartBar, dto, ct);
        }

        foreach (var obId in _pendingLadders.Keys)
        {
            if (!_pendingLadders.TryRemove(obId, out var p)) continue;
            LadderDeltaDto dto;
            lock (p.Sync)
                dto = new LadderDeltaDto(obId, p.Vwap, p.Bids.Values.ToList(), p.Asks.Values.ToList());
            await hub.Clients.Group(HubGroups.Ladder(obId)).SendAsync(HubEvents.LadderDelta, dto, ct);
        }
    }

    private void SendAcc(long accountId, string evt, object payload) => Send(HubGroups.Account(accountId), evt, payload);

    private void Send(string group, string evt, object payload)
    {
        // Gateway thread'lerini bloklamamak için beklenmez; hatalar loglanır.
        hub.Clients.Group(group).SendAsync(evt, payload).ContinueWith(
            t => log.LogWarning(t.Exception, "Hub gönderim hatası ({Event})", evt),
            TaskContinuationOptions.OnlyOnFaulted);
    }
}

/// <summary>Pair ve ladder güncellemelerini sabit aralıkla toplu gönderen servis.</summary>
public sealed class PushService(WebBridge bridge, IConfiguration config, ILogger<PushService> log) : BackgroundService
{
    protected override async Task ExecuteAsync(CancellationToken stoppingToken)
    {
        var interval = TimeSpan.FromMilliseconds(config.GetValue("Web:PairPushIntervalMs", 200));
        using var timer = new PeriodicTimer(interval);
        while (await timer.WaitForNextTickAsync(stoppingToken))
        {
            try { await bridge.FlushAsync(stoppingToken); }
            catch (OperationCanceledException) { break; }
            catch (Exception ex) { log.LogWarning(ex, "Push hatası"); }
        }
    }
}
