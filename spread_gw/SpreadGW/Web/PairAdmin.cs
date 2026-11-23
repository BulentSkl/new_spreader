using System.Text.RegularExpressions;
using Npgsql;

namespace SpreadGW.Web;

/// <summary>Tanımlı pair (pairs tablosu, deleted = 0).</summary>
public sealed record PairDefRow(
    long PairId, long PairType, long SpotOrderbookId, string SpotSymbol,
    long FutureOrderbookId, string FutureSymbol, DateTime? FutureExpireDate,
    bool Expired, bool BookMissing);

/// <summary>
/// Eklenebilir pair adayı. PairType 0: Spot ↔ Vadeli, 1: Vadeli ↔ Vadeli (yakın ↔ uzak).
/// FF için "Spot" bacağı yakın vadeli kontrattır (eski sistemle aynı gösterim).
/// </summary>
public sealed record PairCandidate(
    long PairType, string Underlying, long SpotOrderbookId, string SpotSymbol, DateTime? SpotExpireDate,
    long FutureOrderbookId, string FutureSymbol, DateTime FutureExpireDate);

public sealed record PairKey(long PairType, long SpotOrderbookId, long FutureOrderbookId);
public sealed record AddPairsRequest(List<PairKey> Items);
public sealed record DeletePairsRequest(List<long> Ids);
public sealed record PairChangeResult(int Count, bool EngineNotified, string? Warning);

/// <summary>
/// Pair tanımlarının yönetimi (admin). Adaylar her istekte orderbooks tablosundan okunur:
/// engine directory mesajlarıyla tabloyu çalışırken doldurabildiği için önbellek tutulmaz.
/// </summary>
public sealed class PairAdmin(NpgsqlDataSource ds, IServiceProvider sp, WebBridge bridge, ILogger<PairAdmin> log)
{
    private const long ProductSpot = 5, ProductFuture = 3;
    private static readonly string[] ExcludedFfPrefixes = ["F_P_", "F_ELCBA", "F_TLREF"];
    private static readonly Regex MonthCode = new(@"^\d{4}$", RegexOptions.Compiled);

    private sealed record Book(long Id, string Symbol, string Underlying, DateTime Expire, long Product);

    private async Task<List<Book>> LoadBooksAsync()
    {
        await using var cmd = ds.CreateCommand(
            "SELECT orderbookid, symbol, coalesce(underlyingsec, ''), expiredate, product FROM orderbooks WHERE product IN (3, 5)");
        var list = new List<Book>();
        await using var r = await cmd.ExecuteReaderAsync();
        while (await r.ReadAsync())
        {
            if (r.IsDBNull(1)) continue;
            list.Add(new Book(r.GetInt64(0), r.GetString(1).Trim(), r.GetString(2).Trim(),
                r.IsDBNull(3) ? DateTime.MinValue : r.GetDateTime(3).ToLocalTime().Date, r.IsDBNull(4) ? 0 : r.GetInt64(4)));
        }
        return list;
    }

    public async Task<List<PairDefRow>> ListDefinedAsync()
    {
        var books = (await LoadBooksAsync()).Select(b => b.Id).ToHashSet();
        await using var cmd = ds.CreateCommand(@"
            SELECT pairid, coalesce(pairtype, 0), coalesce(spotobookid, 0), coalesce(spotsymbol, ''),
                   coalesce(futureobookid, 0), coalesce(futuresymbol, ''), futureexpiredate
            FROM pairs WHERE deleted = 0 ORDER BY spotsymbol, futureexpiredate");
        var today = DateTime.Today;
        var list = new List<PairDefRow>();
        await using var r = await cmd.ExecuteReaderAsync();
        while (await r.ReadAsync())
        {
            DateTime? exp = r.IsDBNull(6) ? null : r.GetDateTime(6);
            long sId = r.GetInt64(2), fId = r.GetInt64(4);
            list.Add(new PairDefRow(r.GetInt64(0), r.GetInt64(1), sId, r.GetString(3), fId, r.GetString(5), exp,
                exp is { } e && e.Date < today, !books.Contains(sId) || !books.Contains(fId)));
        }
        return list;
    }

    /// <summary>Orderbook'lardan üretilebilen ve henüz tanımlı olmayan pair'ler.</summary>
    public async Task<List<PairCandidate>> ListCandidatesAsync()
    {
        var books = await LoadBooksAsync();
        var today = DateTime.Today;
        var futures = books.Where(b => b.Product == ProductFuture && b.Expire >= today && b.Symbol.StartsWith("F_")).ToList();

        // Tanımlı (silinmemiş) pair'ler: hem orderbook ID hem sembol üzerinden eşlenir
        var existing = new HashSet<string>();
        await using (var cmd = ds.CreateCommand("SELECT pairtype, spotobookid, futureobookid, spotsymbol, futuresymbol FROM pairs WHERE deleted = 0"))
        await using (var r = await cmd.ExecuteReaderAsync())
            while (await r.ReadAsync())
            {
                long t = r.IsDBNull(0) ? 0 : r.GetInt64(0);
                if (!r.IsDBNull(1) && !r.IsDBNull(2)) existing.Add($"{t}|{r.GetInt64(1)}|{r.GetInt64(2)}");
                if (!r.IsDBNull(3) && !r.IsDBNull(4)) existing.Add($"{t}|{r.GetString(3)}|{r.GetString(4)}");
            }
        bool Exists(long t, Book a, Book b) => existing.Contains($"{t}|{a.Id}|{b.Id}") || existing.Contains($"{t}|{a.Symbol}|{b.Symbol}");

        var result = new List<PairCandidate>();

        // Spot ↔ Vadeli: vadeli sembol F_{spot}{AAYY} veya underlyingsec = spot
        var spots = books.Where(b => b.Product == ProductSpot).ToDictionary(b => b.Symbol, StringComparer.Ordinal);
        foreach (var f in futures)
        {
            var spot = SpotOf(f, spots);
            if (spot is null || Exists(0, spot, f)) continue;
            result.Add(new PairCandidate(0, spot.Symbol, spot.Id, spot.Symbol, null, f.Id, f.Symbol, f.Expire));
        }

        // Vadeli ↔ Vadeli: aynı dayanaklı kontratların tüm yakın/uzak kombinasyonları
        foreach (var g in futures.Where(f => !ExcludedFfPrefixes.Any(f.Symbol.StartsWith))
                                 .GroupBy(f => UnderlyingOf(f)))
        {
            if (string.IsNullOrEmpty(g.Key)) continue;
            var cs = g.OrderBy(f => f.Expire).ThenBy(f => f.Symbol).ToList();
            for (int i = 0; i < cs.Count; i++)
                for (int j = i + 1; j < cs.Count; j++)
                {
                    var near = cs[i]; var far = cs[j];
                    if (near.Expire == far.Expire || Exists(1, near, far)) continue;
                    result.Add(new PairCandidate(1, g.Key, near.Id, near.Symbol, near.Expire, far.Id, far.Symbol, far.Expire));
                }
        }

        return result.OrderBy(c => c.PairType).ThenBy(c => c.Underlying).ThenBy(c => c.FutureExpireDate).ThenBy(c => c.SpotExpireDate).ToList();
    }

    /// <summary>F_AKBNK1226 → AKBNK (underlyingsec boşsa sembolden türetilir).</summary>
    private static string UnderlyingOf(Book f)
    {
        if (!string.IsNullOrEmpty(f.Underlying)) return f.Underlying;
        var s = f.Symbol;
        return s.Length > 6 && MonthCode.IsMatch(s[^4..]) ? s[2..^4] : "";
    }

    private static Book? SpotOf(Book f, Dictionary<string, Book> spots)
    {
        var s = f.Symbol;
        if (s.Length > 6 && MonthCode.IsMatch(s[^4..]) && spots.TryGetValue(s[2..^4], out var bySym)) return bySym;
        if (!string.IsNullOrEmpty(f.Underlying) && spots.TryGetValue(f.Underlying, out var byUnd)
            && s.StartsWith("F_" + f.Underlying, StringComparison.Ordinal)) return byUnd;
        return null;
    }

    /// <summary>
    /// İstemciden yalnızca (tip, orderbook ID'leri) alınır; semboller ve vade sunucuda
    /// orderbook tablosundan ve aday kurallarından yeniden doğrulanır.
    /// </summary>
    public async Task<(int added, List<string> rejected)> AddAsync(IReadOnlyCollection<PairKey> items)
    {
        var candidates = (await ListCandidatesAsync()).ToDictionary(c => new PairKey(c.PairType, c.SpotOrderbookId, c.FutureOrderbookId));
        var rejected = new List<string>();
        var toAdd = new List<PairCandidate>();
        foreach (var k in items.Distinct())
        {
            if (candidates.TryGetValue(k, out var c)) toAdd.Add(c);
            else rejected.Add($"{k.SpotOrderbookId}/{k.FutureOrderbookId}");
        }
        if (toAdd.Count == 0) return (0, rejected);

        await using var conn = await ds.OpenConnectionAsync();
        await using var tx = await conn.BeginTransactionAsync();
        foreach (var c in toAdd)
        {
            // FF'de pair'in vadesi yakın kontratın vadesidir (yakın vade dolunca pair biter)
            var expire = c.PairType == 1 ? c.SpotExpireDate!.Value : c.FutureExpireDate;
            await using var cmd = new NpgsqlCommand(@"
                INSERT INTO pairs (spotobookid, spotsymbol, futureobookid, futuresymbol, futureexpiredate, pairtype, deleted)
                VALUES (@sid, @s, @fid, @f, @exp, @t, 0)
                ON CONFLICT (spotsymbol, futuresymbol, pairtype)
                DO UPDATE SET deleted = 0, spotobookid = EXCLUDED.spotobookid, futureobookid = EXCLUDED.futureobookid,
                              futureexpiredate = EXCLUDED.futureexpiredate", conn, tx);
            cmd.Parameters.AddWithValue("sid", c.SpotOrderbookId);
            cmd.Parameters.AddWithValue("s", c.SpotSymbol);
            cmd.Parameters.AddWithValue("fid", c.FutureOrderbookId);
            cmd.Parameters.AddWithValue("f", c.FutureSymbol);
            cmd.Parameters.AddWithValue("exp", expire.Date);
            cmd.Parameters.AddWithValue("t", c.PairType);
            await cmd.ExecuteNonQueryAsync();
        }
        await tx.CommitAsync();
        return (toAdd.Count, rejected);
    }

    /// <summary>Yumuşak silme (deleted = 1): geçmiş ticket/pozisyon kayıtları pair ID'ye bağlı kalır.</summary>
    public async Task<int> DeleteAsync(IReadOnlyCollection<long> ids)
    {
        if (ids.Count == 0) return 0;
        await using var cmd = ds.CreateCommand("UPDATE pairs SET deleted = 1 WHERE deleted = 0 AND pairid = ANY(@ids)");
        cmd.Parameters.AddWithValue("ids", ids.Distinct().ToArray());
        return await cmd.ExecuteNonQueryAsync();
    }

    /// <summary>Değişiklik sonrası Gateway + engine'e yeniden yükletir ve tarayıcılara bildirir.</summary>
    public async Task<(bool engineNotified, string? warning)> ApplyAsync(string user)
    {
        bool notified = false;
        string? warning = null;
        if (sp.GetService<Gateway>() is { } gw)
        {
            var r = await gw.ReloadPairsAsync();
            notified = r.Ok;
            if (!r.Ok) warning = r.Error;
        }
        else if (sp.GetService<DemoPairFeed>() is { } demo)
        {
            await demo.ReloadAsync();
            bridge.PairsChanged();
            warning = "Demo mod: engine'e bildirilmedi.";
        }
        log.LogInformation("Pair tanımları değişti ({User}); engine bildirildi: {Notified}", user, notified);
        return (notified, warning);
    }
}
