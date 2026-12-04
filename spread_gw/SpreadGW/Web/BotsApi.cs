using Npgsql;

namespace SpreadGW.Web;

/// <summary>bots tablosundaki bir bot. Alan adları canlı 'job' olayıyla (BotJob) aynı.</summary>
public sealed record BotRow(
    long JobID, string JobType, long AccountID, string? JobName, string? Owner, string? Status,
    string? Parameters, string? Report, DateTime? CreateTime);

/// <summary>Bir botun gerçekleşmesi (bist_executions, ticketid = bot id).</summary>
public sealed record BotExecutionRow(
    long Id, string? OrderToken, long OrderbookId, string? Symbol, string? Side, string? Market,
    long Qty, decimal Price, string? MatchId, DateTime? Time);

public sealed record IndexComponentRow(string Code, long Shares);
public sealed record IndexComponentsDto(string Name, decimal? Divisor, List<IndexComponentRow> Stocks);

/// <summary>Bot ekranları için okuma sorguları (Trader + Admin).</summary>
public sealed class BotsQuery(NpgsqlDataSource ds)
{
    public const int MaxExecutions = 5000;

    /// <summary>Hesabın iptal edilmemiş botları (type verilirse yalnızca o tip).</summary>
    public async Task<List<BotRow>> ListAsync(long accountId, string? type)
    {
        var list = new List<BotRow>();
        await using var cmd = ds.CreateCommand(@"
            SELECT bot_id, coalesce(bot_type, ''), account_id, bot_name, owner, status,
                   parameters::text, report::text, create_time
            FROM bots
            WHERE account_id = @a AND (@t::text IS NULL OR bot_type = @t)
              AND coalesce(status, '') <> 'canceled'
            ORDER BY bot_id");
        cmd.Parameters.AddWithValue("a", accountId);
        cmd.Parameters.AddWithValue("t", NpgsqlTypes.NpgsqlDbType.Text, (object?)type ?? DBNull.Value);
        await using var r = await cmd.ExecuteReaderAsync();
        while (await r.ReadAsync())
            list.Add(new BotRow(r.GetInt64(0), r.GetString(1), r.GetInt64(2),
                Str(r, 3), Str(r, 4), Str(r, 5), Str(r, 6), Str(r, 7),
                r.IsDBNull(8) ? null : r.GetDateTime(8)));
        return list;
    }

    /// <summary>Botun hesabı (yoksa null) — yetki kontrolü için.</summary>
    public async Task<long?> BotAccountAsync(long botId)
    {
        await using var cmd = ds.CreateCommand("SELECT account_id FROM bots WHERE bot_id = @b");
        cmd.Parameters.AddWithValue("b", botId);
        return await cmd.ExecuteScalarAsync() is long a ? a : null;
    }

    /// <summary>Botun gerçekleşmeleri, en yeniden eskiye.</summary>
    public async Task<List<BotExecutionRow>> ExecutionsAsync(long accountId, long botId)
    {
        var list = new List<BotExecutionRow>();
        await using var cmd = ds.CreateCommand($@"
            SELECT id, ordertoken, coalesce(orderbookid, 0), symbol, side, market,
                   coalesce(qty, 0), coalesce(price, 0), matchid, timestamp
            FROM bist_executions
            WHERE ticketid = @b AND accountid = @a
            ORDER BY id DESC LIMIT {MaxExecutions}");
        cmd.Parameters.AddWithValue("a", accountId);
        cmd.Parameters.AddWithValue("b", botId);
        await using var r = await cmd.ExecuteReaderAsync();
        while (await r.ReadAsync())
            list.Add(new BotExecutionRow(r.GetInt64(0), Str(r, 1), r.GetInt64(2), Str(r, 3), Str(r, 4), Str(r, 5),
                r.GetInt64(6), r.GetDecimal(7), Str(r, 8), r.IsDBNull(9) ? null : r.GetDateTime(9)));
        return list;
    }

    /// <summary>Endeks bileşenleri ve divisor (hesaplayıcı için). Endeks tanımsızsa null.</summary>
    public async Task<IndexComponentsDto?> IndexComponentsAsync(string name)
    {
        decimal? divisor = null;
        bool found = false;
        await using (var cmd = ds.CreateCommand("SELECT divisor FROM indices WHERE indice_name = @n"))
        {
            cmd.Parameters.AddWithValue("n", name);
            var v = await cmd.ExecuteScalarAsync();
            if (v is not null) { found = true; divisor = v is DBNull ? null : Convert.ToDecimal(v); }
        }
        var stocks = new List<IndexComponentRow>();
        await using (var cmd = ds.CreateCommand(@"
            SELECT stock_code, coalesce(shares, 0) FROM indice_stocks
            WHERE indice_name = @n AND stock_code IS NOT NULL AND coalesce(shares, 0) > 0
            ORDER BY stock_code"))
        {
            cmd.Parameters.AddWithValue("n", name);
            await using var r = await cmd.ExecuteReaderAsync();
            while (await r.ReadAsync())
                stocks.Add(new IndexComponentRow(r.GetString(0), r.GetInt64(1)));
        }
        return found || stocks.Count > 0 ? new IndexComponentsDto(name, divisor, stocks) : null;
    }

    private static string? Str(NpgsqlDataReader r, int i) => r.IsDBNull(i) ? null : r.GetString(i);
}
