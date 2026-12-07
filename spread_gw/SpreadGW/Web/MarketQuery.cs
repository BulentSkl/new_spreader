using Npgsql;

namespace SpreadGW.Web;

/// <summary>Fiyat aralığına göre kademe (gerçek fiyat): From ≤ fiyat ≤ To için adım Tick.</summary>
public sealed record TickBandDto(decimal From, decimal To, decimal Tick);

/// <summary>Piyasa tanımı sorguları (ladder fiyat ızgarası için kademe tablosu).</summary>
public sealed class MarketQuery(NpgsqlDataSource ds)
{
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
