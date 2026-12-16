using System.Text.Json;
using Npgsql;
using NpgsqlTypes;

namespace SpreadGW.Web;

public sealed record WebUser(long UserId, string UserName, string PasswordHash, string? ShortCode, string Role);
public sealed record AccountInfo(long AccountId, string AccountName);
public sealed record LayoutSummary(long Id, string Name, bool IsDefault, int? ScreenWidth, int? ScreenHeight, DateTime UpdatedAt);
public sealed record LayoutDoc(long Id, string Name, bool IsDefault, int? ScreenWidth, int? ScreenHeight, DateTime UpdatedAt, JsonElement Layout);

/// <summary>
/// Web katmanının Postgres erişimi (kullanıcı, hesap, layout profilleri).
/// Gateway'in yazma kuyruklu SpreadDB'sinden bağımsızdır; async ve havuzlu bağlantı kullanır.
/// </summary>
public sealed class WebDb(NpgsqlDataSource ds)
{
    public async Task<WebUser?> FindUserAsync(string userName)
    {
        await using var cmd = ds.CreateCommand(
            "SELECT userid, username, passwordhash, shortcode, authority FROM users WHERE lower(username) = lower(@u) LIMIT 1");
        cmd.Parameters.AddWithValue("u", userName);
        await using var r = await cmd.ExecuteReaderAsync();
        if (!await r.ReadAsync()) return null;

        var authority = r.IsDBNull(4) ? "" : r.GetString(4);
        return new WebUser(
            r.GetInt64(0),
            r.GetString(1),
            r.IsDBNull(2) ? "" : r.GetString(2),
            r.IsDBNull(3) ? null : r.GetString(3),
            Roles.FromAuthority(authority));
    }

    public async Task<List<AccountInfo>> GetUserAccountsAsync(long userId)
    {
        await using var cmd = ds.CreateCommand(@"
            SELECT ac.accountid, ac.accountname
            FROM accounts ac
            JOIN useraccounts ua ON ac.accountid = ua.accountid
            WHERE ua.userid = @uid AND ac.isactive = 1
            ORDER BY ac.accountname");
        cmd.Parameters.AddWithValue("uid", userId);
        var list = new List<AccountInfo>();
        await using var r = await cmd.ExecuteReaderAsync();
        while (await r.ReadAsync())
            list.Add(new AccountInfo(r.GetInt64(0), r.IsDBNull(1) ? "" : r.GetString(1)));
        return list;
    }

    public async Task<bool> UserHasAccountAsync(long userId, long accountId)
    {
        await using var cmd = ds.CreateCommand(@"
            SELECT 1 FROM useraccounts ua
            JOIN accounts ac ON ac.accountid = ua.accountid
            WHERE ua.userid = @u AND ua.accountid = @a AND ac.isactive = 1
            LIMIT 1");
        cmd.Parameters.AddWithValue("u", userId);
        cmd.Parameters.AddWithValue("a", accountId);
        return await cmd.ExecuteScalarAsync() is not null;
    }

    /// <summary>Aktif (status = 1) stop emirler.</summary>
    public async Task<List<Engine.StopOrderInfo>> GetActiveStopOrdersAsync(long accountId)
    {
        await using var cmd = ds.CreateCommand(@"
            SELECT stop_order_id, orderbook_id, side, qty, rule_type, rule_value, status, account_id
            FROM stop_orders WHERE status = 1 AND account_id = @a ORDER BY stop_order_id");
        cmd.Parameters.AddWithValue("a", (int)accountId);
        var list = new List<Engine.StopOrderInfo>();
        await using var r = await cmd.ExecuteReaderAsync();
        while (await r.ReadAsync())
            list.Add(new Engine.StopOrderInfo
            {
                StopOrderId = r.GetInt64(0), OrderbookId = r.GetInt64(1), Side = r.GetString(2), Qty = r.GetInt32(3),
                RuleType = r.GetInt32(4), RuleValue = r.GetDecimal(5), Status = r.GetInt32(6), AccountId = r.GetInt32(7),
            });
        return list;
    }

    // ---------------- Kullanıcı ayarları (key → JSON) ----------------

    public async Task<JsonElement?> GetSettingAsync(long userId, string key)
    {
        await using var cmd = ds.CreateCommand("SELECT value::text FROM user_settings WHERE userid = @u AND key = @k");
        cmd.Parameters.AddWithValue("u", userId);
        cmd.Parameters.AddWithValue("k", key);
        if (await cmd.ExecuteScalarAsync() is not string s) return null;
        using var doc = JsonDocument.Parse(s);
        return doc.RootElement.Clone();
    }

    public async Task SetSettingAsync(long userId, string key, JsonElement value)
    {
        await using var cmd = ds.CreateCommand(@"
            INSERT INTO user_settings (userid, key, value, updated_at) VALUES (@u, @k, @v, now())
            ON CONFLICT (userid, key) DO UPDATE SET value = EXCLUDED.value, updated_at = now()");
        cmd.Parameters.AddWithValue("u", userId);
        cmd.Parameters.AddWithValue("k", key);
        cmd.Parameters.Add(new NpgsqlParameter("v", NpgsqlDbType.Jsonb) { Value = value.GetRawText() });
        await cmd.ExecuteNonQueryAsync();
    }

    // ---------------- Layout profilleri ----------------

    public async Task<List<LayoutSummary>> ListLayoutsAsync(long userId)
    {
        await using var cmd = ds.CreateCommand(@"
            SELECT id, name, is_default, screen_width, screen_height, updated_at
            FROM user_layouts WHERE userid = @uid ORDER BY name");
        cmd.Parameters.AddWithValue("uid", userId);
        var list = new List<LayoutSummary>();
        await using var r = await cmd.ExecuteReaderAsync();
        while (await r.ReadAsync())
            list.Add(new LayoutSummary(r.GetInt64(0), r.GetString(1), r.GetBoolean(2),
                r.IsDBNull(3) ? null : r.GetInt32(3), r.IsDBNull(4) ? null : r.GetInt32(4), r.GetDateTime(5)));
        return list;
    }

    public async Task<LayoutDoc?> GetLayoutAsync(long userId, long id)
    {
        await using var cmd = ds.CreateCommand(@"
            SELECT id, name, is_default, screen_width, screen_height, updated_at, layout::text
            FROM user_layouts WHERE userid = @uid AND id = @id");
        cmd.Parameters.AddWithValue("uid", userId);
        cmd.Parameters.AddWithValue("id", id);
        await using var r = await cmd.ExecuteReaderAsync();
        if (!await r.ReadAsync()) return null;
        using var json = JsonDocument.Parse(r.GetString(6));
        return new LayoutDoc(r.GetInt64(0), r.GetString(1), r.GetBoolean(2),
            r.IsDBNull(3) ? null : r.GetInt32(3), r.IsDBNull(4) ? null : r.GetInt32(4), r.GetDateTime(5),
            json.RootElement.Clone());
    }

    /// <summary>Aynı isimde profil varsa günceller, yoksa oluşturur.</summary>
    public async Task<long> UpsertLayoutAsync(long userId, string name, JsonElement layout, int? screenW, int? screenH)
    {
        await using var cmd = ds.CreateCommand(@"
            INSERT INTO user_layouts (userid, name, layout, screen_width, screen_height, updated_at)
            VALUES (@uid, @name, @layout, @sw, @sh, now())
            ON CONFLICT (userid, name) DO UPDATE
              SET layout = EXCLUDED.layout, screen_width = EXCLUDED.screen_width,
                  screen_height = EXCLUDED.screen_height, updated_at = now()
            RETURNING id");
        cmd.Parameters.AddWithValue("uid", userId);
        cmd.Parameters.AddWithValue("name", name);
        cmd.Parameters.Add(new NpgsqlParameter("layout", NpgsqlDbType.Jsonb) { Value = layout.GetRawText() });
        cmd.Parameters.AddWithValue("sw", (object?)screenW ?? DBNull.Value);
        cmd.Parameters.AddWithValue("sh", (object?)screenH ?? DBNull.Value);
        return (long)(await cmd.ExecuteScalarAsync())!;
    }

    public async Task<bool> DeleteLayoutAsync(long userId, long id)
    {
        await using var cmd = ds.CreateCommand("DELETE FROM user_layouts WHERE userid = @uid AND id = @id");
        cmd.Parameters.AddWithValue("uid", userId);
        cmd.Parameters.AddWithValue("id", id);
        return await cmd.ExecuteNonQueryAsync() > 0;
    }

    public async Task<bool> SetDefaultLayoutAsync(long userId, long id)
    {
        await using var conn = await ds.OpenConnectionAsync();
        await using var tx = await conn.BeginTransactionAsync();
        await using (var clear = new NpgsqlCommand("UPDATE user_layouts SET is_default = false WHERE userid = @uid", conn, tx))
        {
            clear.Parameters.AddWithValue("uid", userId);
            await clear.ExecuteNonQueryAsync();
        }
        int n;
        await using (var set = new NpgsqlCommand("UPDATE user_layouts SET is_default = true WHERE userid = @uid AND id = @id", conn, tx))
        {
            set.Parameters.AddWithValue("uid", userId);
            set.Parameters.AddWithValue("id", id);
            n = await set.ExecuteNonQueryAsync();
        }
        await tx.CommitAsync();
        return n > 0;
    }
}
