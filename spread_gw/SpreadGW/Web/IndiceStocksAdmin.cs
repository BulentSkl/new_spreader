using System.Text.RegularExpressions;
using Npgsql;

namespace SpreadGW.Web;

/// <summary>Endeks bileşenleri (indice_stocks): endeks + hisse başına tek kayıt, pay adedi.</summary>
public sealed record IndiceStockRow(long Id, string IndiceName, string StockCode, long Shares);

public sealed record SaveIndiceStockRequest(long? Id, string? IndiceName, string? StockCode, long? Shares);

public sealed record DeleteIndiceStocksRequest(List<long>? Ids);

public sealed record ImportIndiceStockItem(string? IndiceName, string? StockCode, long? Shares);

/// <param name="ReplaceIndices">true: dosyada geçen endekslerde, dosyada olmayan hisseler silinir.</param>
public sealed record ImportIndiceStocksRequest(List<ImportIndiceStockItem>? Items, bool ReplaceIndices);

public sealed record ImportIndiceStocksResult(int Inserted, int Updated, int Unchanged, int Deleted, bool EngineNotified, string? Warning);

/// <summary>Endeks tanımı (indices). Divisor tanımsızsa engine endeksi hesaplamaz.</summary>
public sealed record IndiceRow(string IndiceName, decimal? Divisor, DateTime? UpdatedAt, string? UpdatedBy, int Stocks);

public sealed record SaveIndiceRequest(string? IndiceName, decimal? Divisor);

/// <summary>Değişiklik sonucu: engine'e reload_indices bildirildi mi.</summary>
public sealed record IndiceChangeResult(int Count, bool EngineNotified, string? Warning);

public sealed partial class IndiceStocksAdmin(NpgsqlDataSource ds, IServiceProvider sp, ILogger<IndiceStocksAdmin> log)
{
    public const int MaxImport = 20_000;

    [GeneratedRegex(@"^[A-Z0-9][A-Z0-9._\-]{0,31}$")]
    private static partial Regex CodeRx();

    /// <summary>Kodu normalize eder (trim + büyük harf); geçersizse null.</summary>
    public static string? NormCode(string? s)
    {
        var v = s?.Trim().ToUpperInvariant();
        return v is not null && CodeRx().IsMatch(v) ? v : null;
    }

    private Task? _schema;
    private readonly Lock _schemaLock = new();

    /// <summary>indices tablosu ve (indice_name, stock_code) tekilliği (tabloda yalnızca PK vardı) bir kere kurulur.</summary>
    private Task EnsureSchemaAsync()
    {
        lock (_schemaLock)
        {
            if (_schema is { IsFaulted: false }) return _schema;
            return _schema = CreateIndexAsync();
        }
    }

    private async Task CreateIndexAsync()
    {
        await using var conn = await ds.OpenConnectionAsync();
        await using (var tbl = new NpgsqlCommand(@"
            CREATE TABLE IF NOT EXISTS indices (
                indice_name text PRIMARY KEY,
                divisor     numeric NULL CHECK (divisor > 0),
                updated_at  timestamptz NULL,
                updated_by  text NULL)", conn))
            await tbl.ExecuteNonQueryAsync();

        await using (var chk = new NpgsqlCommand(
            "SELECT 1 FROM pg_indexes WHERE schemaname = 'public' AND indexname = 'indice_stocks_name_code_uq'", conn))
            if (await chk.ExecuteScalarAsync() is not null) return;

        await using var tx = await conn.BeginTransactionAsync();
        // Eski veride tekrar varsa en son eklenen (en büyük id) kalır
        await using (var dedup = new NpgsqlCommand(@"
            DELETE FROM indice_stocks a USING indice_stocks b
            WHERE a.indice_name = b.indice_name AND a.stock_code = b.stock_code AND a.indicestockid < b.indicestockid", conn, tx))
        {
            var n = await dedup.ExecuteNonQueryAsync();
            if (n > 0) log.LogWarning("indice_stocks: {Count} tekrar eden kayıt silindi", n);
        }
        await using (var idx = new NpgsqlCommand(
            "CREATE UNIQUE INDEX IF NOT EXISTS indice_stocks_name_code_uq ON indice_stocks (indice_name, stock_code)", conn, tx))
            await idx.ExecuteNonQueryAsync();
        await tx.CommitAsync();
        log.LogInformation("indice_stocks: (indice_name, stock_code) unique index oluşturuldu");
    }

    public async Task<List<IndiceStockRow>> ListAsync()
    {
        await EnsureSchemaAsync();
        var list = new List<IndiceStockRow>();
        await using var cmd = ds.CreateCommand(@"
            SELECT indicestockid, indice_name, stock_code, coalesce(shares, 0) FROM indice_stocks
            WHERE indice_name IS NOT NULL AND stock_code IS NOT NULL ORDER BY indice_name, stock_code");
        await using var r = await cmd.ExecuteReaderAsync();
        while (await r.ReadAsync())
            list.Add(new IndiceStockRow(r.GetInt64(0), r.GetString(1), r.GetString(2), r.GetInt64(3)));
        return list;
    }

    /// <summary>Id verilirse o kayıt güncellenir, yoksa (endeks, hisse) üzerinden upsert. Çakışmada false.</summary>
    public async Task<(bool ok, IndiceStockRow? row)> SaveAsync(long? id, string indice, string stock, long shares)
    {
        await EnsureSchemaAsync();
        await using var cmd = id.HasValue
            ? ds.CreateCommand(@"
                UPDATE indice_stocks SET indice_name = @n, stock_code = @c, shares = @s WHERE indicestockid = @id
                RETURNING indicestockid")
            : ds.CreateCommand(@"
                INSERT INTO indice_stocks (indice_name, stock_code, shares) VALUES (@n, @c, @s)
                ON CONFLICT (indice_name, stock_code) DO UPDATE SET shares = EXCLUDED.shares
                RETURNING indicestockid");
        cmd.Parameters.AddWithValue("n", indice);
        cmd.Parameters.AddWithValue("c", stock);
        cmd.Parameters.AddWithValue("s", shares);
        if (id is { } x) cmd.Parameters.AddWithValue("id", x);
        try
        {
            var res = await cmd.ExecuteScalarAsync();
            return res is long newId ? (true, new IndiceStockRow(newId, indice, stock, shares)) : (true, null);
        }
        catch (PostgresException e) when (e.SqlState == PostgresErrorCodes.UniqueViolation)
        {
            return (false, null);
        }
    }

    public async Task<int> DeleteAsync(List<long> ids)
    {
        await using var cmd = ds.CreateCommand("DELETE FROM indice_stocks WHERE indicestockid = ANY(@ids)");
        cmd.Parameters.AddWithValue("ids", ids.ToArray());
        return await cmd.ExecuteNonQueryAsync();
    }

    /// <summary>Toplu upsert (tek transaction). Kalemler önceden doğrulanmış ve tekilleştirilmiş olmalı.</summary>
    public async Task<ImportIndiceStocksResult> ImportAsync(List<(string indice, string stock, long shares)> items, bool replaceIndices)
    {
        await EnsureSchemaAsync();
        await using var conn = await ds.OpenConnectionAsync();
        await using var tx = await conn.BeginTransactionAsync();

        int inserted = 0, updated = 0, deleted = 0;
        await using (var cmd = new NpgsqlCommand(@"
            INSERT INTO indice_stocks (indice_name, stock_code, shares)
            SELECT * FROM unnest(@n::text[], @c::text[], @s::bigint[])
            ON CONFLICT (indice_name, stock_code) DO UPDATE SET shares = EXCLUDED.shares
            WHERE indice_stocks.shares IS DISTINCT FROM EXCLUDED.shares
            RETURNING (xmax = 0)", conn, tx))
        {
            cmd.Parameters.AddWithValue("n", items.Select(i => i.indice).ToArray());
            cmd.Parameters.AddWithValue("c", items.Select(i => i.stock).ToArray());
            cmd.Parameters.AddWithValue("s", items.Select(i => i.shares).ToArray());
            await using var r = await cmd.ExecuteReaderAsync();
            while (await r.ReadAsync())
                if (r.GetBoolean(0)) inserted++; else updated++;
        }

        if (replaceIndices)
        {
            await using var del = new NpgsqlCommand(@"
                DELETE FROM indice_stocks t
                WHERE t.indice_name = ANY(@idx)
                  AND NOT EXISTS (SELECT 1 FROM unnest(@n::text[], @c::text[]) AS f(n, c)
                                  WHERE f.n = t.indice_name AND f.c = t.stock_code)", conn, tx);
            del.Parameters.AddWithValue("idx", items.Select(i => i.indice).Distinct().ToArray());
            del.Parameters.AddWithValue("n", items.Select(i => i.indice).ToArray());
            del.Parameters.AddWithValue("c", items.Select(i => i.stock).ToArray());
            deleted = await del.ExecuteNonQueryAsync();
        }

        await tx.CommitAsync();
        return new ImportIndiceStocksResult(inserted, updated, items.Count - inserted - updated, deleted, false, null);
    }

    // ---------------- Endeks tanımları (divisor) ----------------

    /// <summary>indices kayıtları + bileşeni olup tanımı olmayan endeksler (divisor null).</summary>
    public async Task<List<IndiceRow>> ListIndicesAsync()
    {
        await EnsureSchemaAsync();
        var list = new List<IndiceRow>();
        await using var cmd = ds.CreateCommand(@"
            SELECT n.indice_name, i.divisor, i.updated_at, i.updated_by,
                   (SELECT count(*) FROM indice_stocks s WHERE s.indice_name = n.indice_name)::int
            FROM (SELECT indice_name FROM indices UNION
                  SELECT DISTINCT indice_name FROM indice_stocks WHERE indice_name IS NOT NULL) n
            LEFT JOIN indices i ON i.indice_name = n.indice_name
            ORDER BY 1");
        await using var r = await cmd.ExecuteReaderAsync();
        while (await r.ReadAsync())
            list.Add(new IndiceRow(r.GetString(0), r.IsDBNull(1) ? null : r.GetDecimal(1),
                r.IsDBNull(2) ? null : r.GetDateTime(2), r.IsDBNull(3) ? null : r.GetString(3), r.GetInt32(4)));
        return list;
    }

    public async Task SaveDivisorAsync(string indice, decimal divisor, string user)
    {
        await EnsureSchemaAsync();
        await using var cmd = ds.CreateCommand(@"
            INSERT INTO indices (indice_name, divisor, updated_at, updated_by) VALUES (@n, @d, now(), @u)
            ON CONFLICT (indice_name) DO UPDATE SET divisor = EXCLUDED.divisor, updated_at = now(), updated_by = EXCLUDED.updated_by");
        cmd.Parameters.AddWithValue("n", indice);
        cmd.Parameters.AddWithValue("d", divisor);
        cmd.Parameters.AddWithValue("u", user);
        await cmd.ExecuteNonQueryAsync();
        log.LogInformation("Endeks divisor: {Indice} = {Divisor} ({User})", indice, divisor, user);
    }

    /// <summary>Endeks tanımını siler (bileşenler kalır; divisor tanımsız olur).</summary>
    public async Task<bool> DeleteIndiceAsync(string indice)
    {
        await EnsureSchemaAsync();
        await using var cmd = ds.CreateCommand("DELETE FROM indices WHERE indice_name = @n");
        cmd.Parameters.AddWithValue("n", indice);
        return await cmd.ExecuteNonQueryAsync() > 0;
    }

    /// <summary>Engine endeks tanımlarını (bileşenler + divisor) DB'den yeniden yüklesin.</summary>
    public async Task<(bool notified, string? warning)> NotifyEngineAsync(string user)
    {
        bool notified = false;
        string? warning = null;
        if (sp.GetService<Gateway>() is { } gw)
        {
            var r = await gw.ReloadIndicesAsync();
            notified = r.Ok;
            if (!r.Ok) warning = r.Error;
        }
        else warning = "Gateway kapalı: engine'e bildirilmedi.";
        log.LogInformation("Endeks tanımları değişti ({User}); engine bildirildi: {Notified}", user, notified);
        return (notified, warning);
    }
}
