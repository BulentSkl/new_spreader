using Npgsql;

namespace SpreadGW.Web;

/// <summary>MarketView'in ilk yüklemesi için pair listesi kaynağı.</summary>
public interface IPairSource
{
    IEnumerable<PairRow> GetPairs();
}

public sealed class EmptyPairSource : IPairSource
{
    public IEnumerable<PairRow> GetPairs() => [];
}

/// <summary>Gerçek kaynak: Gateway'in SpreadCalculator'ı.</summary>
public sealed class GatewayPairSource : IPairSource
{
    public IEnumerable<PairRow> GetPairs() =>
        SpreadCalculator.Instance.Pairs.Select(p =>
        {
            var def = PairStore.GetPairDef(p.PairID);
            return new PairRow(p.PairID, p.PairType, p.SpotTicker, p.FutureSymCode,
                def?.FutureExpireDate, p.DaysToExpire, def?.SpotOBookID ?? p.SpotSymbol?.OrderBookID ?? 0,
                def?.FutureOBookID ?? p.FutureSymbol?.OrderBookID ?? 0, PairTick.From(p));
        });
}

/// <summary>
/// SADECE GELİŞTİRME İÇİN: Gateway/engine çalışmadan arayüz geliştirmek amacıyla
/// DB'deki pair tanımları üzerinde rastgele fiyat hareketi üretir.
/// appsettings: "Gateway:Enabled": false, "Web:DemoFeed": true
/// </summary>
public sealed class DemoPairFeed(NpgsqlDataSource ds, WebBridge bridge, ILogger<DemoPairFeed> log)
    : BackgroundService, IPairSource
{
    private sealed class State
    {
        public required PairRow Def;
        public decimal Spot;
        public decimal Fut;
    }

    private readonly Dictionary<long, State> _pairs = new();
    private readonly Lock _lock = new();
    private readonly Random _rnd = new(42);

    public IEnumerable<PairRow> GetPairs()
    {
        lock (_lock)
            return _pairs.Values.Select(s => s.Def with { Last = MakeTick(s) }).ToList();
    }

    protected override async Task ExecuteAsync(CancellationToken ct)
    {
        await LoadAsync(ct);
        log.LogWarning("DEMO FEED aktif: {Count} pair için sahte fiyat üretiliyor.", _pairs.Count);

        using var timer = new PeriodicTimer(TimeSpan.FromMilliseconds(100));
        while (await timer.WaitForNextTickAsync(ct))
        {
            lock (_lock)
            {
                if (_pairs.Count == 0) continue;
                // Her adımda pair'lerin ~%15'i değişir
                foreach (var s in _pairs.Values)
                {
                    if (_rnd.NextDouble() > 0.15) continue;
                    var tick = Math.Max(0.01m, Math.Round(s.Spot * 0.001m, 2));
                    s.Spot = Math.Max(1m, s.Spot + tick * _rnd.Next(-2, 3));
                    s.Fut = Math.Max(1m, s.Fut + tick * _rnd.Next(-2, 3));
                    bridge.PublishTick(MakeTick(s));
                }
            }
        }
    }

    private PairTick MakeTick(State s)
    {
        decimal step = Math.Max(0.01m, Math.Round(s.Spot * 0.0005m, 2));
        decimal sb = s.Spot - step, sa = s.Spot + step, fb = s.Fut - step, fa = s.Fut + step;
        double days = Math.Max(1, s.Def.DaysToExpire);
        double Yld(decimal fut, decimal spot) => spot == 0 ? 0 : (double)((fut - spot) / spot) * 365.0 / days * 100.0;

        // SpreadCalculator ile aynı birim ve formül: kuruş cinsinden tam sayı
        double K(decimal d) => (double)Math.Round(d * 100, 0);
        double bidMM = K(fa - sb), askMM = K(fb - sa);
        double bidLM = K(fb - sb), askLM = K(fa - sa);
        return new PairTick(s.Def.PairId, sb, sa, fb, fa,
            bidMM, askMM, bidLM, askLM,
            Yld(fb, sa), Yld(fa, sb), Yld(fb, sb), Yld(fa, sa));
    }

    /// <summary>Admin pair değişikliğinden sonra tanımları yeniden okur.</summary>
    public async Task ReloadAsync()
    {
        var fresh = new DemoPairFeed(ds, bridge, log);
        await fresh.LoadAsync(CancellationToken.None);
        lock (_lock)
        {
            foreach (var id in _pairs.Keys.Where(k => !fresh._pairs.ContainsKey(k)).ToList()) _pairs.Remove(id);
            foreach (var (id, st) in fresh._pairs) _pairs.TryAdd(id, st);
        }
    }

    private async Task LoadAsync(CancellationToken ct)
    {
        await using var cmd = ds.CreateCommand(@"
            SELECT pairid, pairtype, spotsymbol, futuresymbol, futureexpiredate, spotobookid, futureobookid
            FROM pairs WHERE deleted = 0 ORDER BY spotsymbol, futureexpiredate DESC");
        await using var r = await cmd.ExecuteReaderAsync(ct);
        var today = DateTime.Today;
        while (await r.ReadAsync(ct))
        {
            var exp = r.IsDBNull(4) ? (DateTime?)null : r.GetDateTime(4);
            // Demo: vadesi geçmiş olsa da göster, vadeye kalan günü sentetik üret
            int days = exp is { } e && e > today ? (e - today).Days : _rnd.Next(5, 60);
            var def = new PairRow(r.GetInt64(0), r.IsDBNull(1) ? 0 : r.GetInt64(1),
                r.IsDBNull(2) ? "?" : r.GetString(2), r.IsDBNull(3) ? "?" : r.GetString(3),
                exp, days, r.IsDBNull(5) ? 0 : r.GetInt64(5), r.IsDBNull(6) ? 0 : r.GetInt64(6), null!);
            decimal spot = Math.Round((decimal)(_rnd.NextDouble() * 300 + 5), 2);
            decimal fut = Math.Round(spot * (1m + (decimal)(_rnd.NextDouble() * 0.04)), 2);
            lock (_lock) _pairs[def.PairId] = new State { Def = def, Spot = spot, Fut = fut };
        }
    }
}
