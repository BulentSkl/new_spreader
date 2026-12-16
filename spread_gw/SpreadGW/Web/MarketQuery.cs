using Npgsql;

namespace SpreadGW.Web;

/// <summary>Fiyat aralığına göre kademe (gerçek fiyat): From ≤ fiyat ≤ To için adım Tick.</summary>
public sealed record TickBandDto(decimal From, decimal To, decimal Tick);

/// <summary>Pair adı için asgari tanım (silinmiş / vadesi geçmiş pair'ler dahil).</summary>
public sealed record PairNameDto(long PairId, long PairType, string SpotSymbol, string FutureSymbol, DateTime? FutureExpireDate);

/// <summary>Piyasa tanımı sorguları (ladder kademe tablosu, pair adları).</summary>
public sealed class MarketQuery(NpgsqlDataSource ds)
{
    /// <summary>
    /// Pair numaralarından sembol bilgisi. Aktif listede (market/pairs) olmayan, silinmiş veya vadesi geçmiş
    /// pair'lerin pozisyonları da ticker ile gösterilebilsin diye deleted filtresi yoktur.
    /// </summary>
    public async Task<List<PairNameDto>> PairNamesAsync(long[] ids)
    {
        var list = new List<PairNameDto>();
        if (ids.Length == 0) return list;
        await using var cmd = ds.CreateCommand(@"
            SELECT pairid, coalesce(pairtype, 0), coalesce(spotsymbol, ''), coalesce(futuresymbol, ''), futureexpiredate
            FROM pairs WHERE pairid = ANY(@ids)");
        cmd.Parameters.AddWithValue("ids", ids);
        await using var r = await cmd.ExecuteReaderAsync();
        while (await r.ReadAsync())
            list.Add(new PairNameDto(r.GetInt64(0), r.GetInt64(1), r.GetString(2).Trim(), r.GetString(3).Trim(),
                r.IsDBNull(4) ? null : r.GetDateTime(4)));
        return list;
    }

    /// <summary>Orderbook'un kademe tablosu (orderbook_tick_sizes, decimalinprice ile ölçeklenmiş).</summary>
    public async Task<List<TickBandDto>> TickSizesAsync(long orderbookId)
    {
        var list = new List<TickBandDto>();
        await using var cmd = ds.CreateCommand(@"
            SELECT t.price_from, t.price_to, t.tick_size, coalesce(o.decimalinprice, 0)
            FROM orderbook_tick_sizes t
            LEFT JOIN orderbooks o ON o.orderbookid = t.book_id
            WHERE t.book_id = @b ORDER BY t.price_from");
        cmd.Parameters.AddWithValue("b", (int)orderbookId);
        await using var r = await cmd.ExecuteReaderAsync();
        while (await r.ReadAsync())
        {
            var scale = Pow10((int)r.GetInt64(3));
            list.Add(new TickBandDto(r.GetInt32(0) / scale, r.GetInt32(1) / scale, r.GetInt32(2) / scale));
        }
        return list;
    }

    private static decimal Pow10(int n)
    {
        decimal v = 1;
        for (int i = 0; i < Math.Clamp(n, 0, 9); i++) v *= 10;
        return v;
    }
}
