using Npgsql;

namespace SpreadGW.Web;

/// <summary>
/// Vade → takas tarihi eşlemesi (settle_dates). SpreadCalculator vadeye kalan günü
/// (getiri hesabında kullanılır) takas tarihi tanımlıysa ondan, değilse vade tarihinden hesaplar.
/// </summary>
public sealed record SettleDateRow(DateTime ExpireDate, DateTime? SettleDate, int Contracts, int Pairs, bool Past);

/// <summary>Orderbook'larda olup takas tarihi tanımlanmamış vade; önerilen tarih vade + 2 iş günü.</summary>
public sealed record MissingSettleDate(DateTime ExpireDate, DateTime Suggested, int Contracts, int Pairs);

public sealed record SaveSettleDateRequest(DateTime ExpireDate, DateTime? SettleDate);

public sealed class SettleDatesAdmin(NpgsqlDataSource ds)
{
    public async Task<(List<SettleDateRow> items, List<MissingSettleDate> missing)> ListAsync()
    {
        // Vade başına vadeli kontrat ve aktif pair sayıları (bilgi amaçlı)
        var contracts = new Dictionary<DateTime, int>();
        await using (var cmd = ds.CreateCommand(
            "SELECT expiredate::date, count(*) FROM orderbooks WHERE product = 3 AND expiredate IS NOT NULL GROUP BY 1"))
        await using (var r = await cmd.ExecuteReaderAsync())
            while (await r.ReadAsync()) contracts[r.GetDateTime(0).Date] = (int)r.GetInt64(1);

        // Spot-vadeli pair'lerde futureexpiredate vadeli kontratın vadesidir
        var pairs = new Dictionary<DateTime, int>();
        await using (var cmd = ds.CreateCommand(@"
            SELECT o.expiredate::date, count(*) FROM pairs p JOIN orderbooks o ON o.orderbookid = p.futureobookid
            WHERE p.deleted = 0 AND o.expiredate IS NOT NULL GROUP BY 1"))
        await using (var r = await cmd.ExecuteReaderAsync())
            while (await r.ReadAsync()) pairs[r.GetDateTime(0).Date] = (int)r.GetInt64(1);

        var today = DateTime.Today;
        var items = new List<SettleDateRow>();
        await using (var cmd = ds.CreateCommand("SELECT expire_date, settle_date FROM settle_dates ORDER BY expire_date"))
        await using (var r = await cmd.ExecuteReaderAsync())
            while (await r.ReadAsync())
            {
                var exp = r.GetDateTime(0).Date;
                items.Add(new SettleDateRow(exp, r.IsDBNull(1) ? null : r.GetDateTime(1).Date,
                    contracts.GetValueOrDefault(exp), pairs.GetValueOrDefault(exp), exp < today));
            }

        var defined = items.Where(i => i.SettleDate != null).Select(i => i.ExpireDate).ToHashSet();
        var missing = contracts.Keys.Where(d => d >= today && !defined.Contains(d)).Order()
            .Select(d => new MissingSettleDate(d, AddBusinessDays(d, 2), contracts[d], pairs.GetValueOrDefault(d)))
            .ToList();
        return (items, missing);
    }

    public async Task SaveAsync(DateTime expire, DateTime? settle)
    {
        await using var cmd = ds.CreateCommand(@"
            INSERT INTO settle_dates (expire_date, settle_date) VALUES (@e, @s)
            ON CONFLICT (expire_date) DO UPDATE SET settle_date = EXCLUDED.settle_date");
        cmd.Parameters.AddWithValue("e", DateOnly.FromDateTime(expire));
        cmd.Parameters.AddWithValue("s", settle is { } s ? DateOnly.FromDateTime(s) : DBNull.Value);
        await cmd.ExecuteNonQueryAsync();
    }

    public async Task<bool> DeleteAsync(DateTime expire)
    {
        await using var cmd = ds.CreateCommand("DELETE FROM settle_dates WHERE expire_date = @e");
        cmd.Parameters.AddWithValue("e", DateOnly.FromDateTime(expire));
        return await cmd.ExecuteNonQueryAsync() > 0;
    }

    /// <summary>Sadece hafta sonlarını atlar; resmi tatiller için öneri elle düzeltilmelidir.</summary>
    private static DateTime AddBusinessDays(DateTime d, int n)
    {
        while (n > 0)
        {
            d = d.AddDays(1);
            if (d.DayOfWeek is not (DayOfWeek.Saturday or DayOfWeek.Sunday)) n--;
        }
        return d;
    }
}
