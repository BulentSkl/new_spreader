using System.Collections.Frozen;
using Npgsql;

namespace SpreadGW.Web;

/// <summary>
/// BIST emir ret ve iptal nedenleri. bist_orders.cancelreason duruma göre iki anlam taşır:
/// 'R' → OUCH ret kodu (orderrejectreasons), 'C' → iptal nedeni (ordercancelreasons).
/// Gateway açılışında bir kez okunur (DB/sql/2026-12-19_order_reasons.sql).
/// </summary>
public static class OrderReasons
{
    private static FrozenDictionary<long, string> _reject = FrozenDictionary<long, string>.Empty;
    private static FrozenDictionary<long, string> _cancel = FrozenDictionary<long, string>.Empty;

    public static void Load(NpgsqlDataSource ds, ILogger log)
    {
        _reject = Read(ds, log, "orderrejectreasons");
        _cancel = Read(ds, log, "ordercancelreasons");
        log.LogInformation("Emir ret/iptal açıklamaları yüklendi: ret {Reject}, iptal {Cancel}", _reject.Count, _cancel.Count);
    }

    private static FrozenDictionary<long, string> Read(NpgsqlDataSource ds, ILogger log, string table)
    {
        try
        {
            var d = new Dictionary<long, string>();
            using var cmd = ds.CreateCommand($"SELECT reasoncode, description FROM {table} WHERE reasoncode IS NOT NULL");
            using var r = cmd.ExecuteReader();
            while (r.Read())
                if (!r.IsDBNull(1)) d[r.GetInt64(0)] = r.GetString(1);
            return d.ToFrozenDictionary();
        }
        catch (Exception ex)
        {
            log.LogWarning(ex, "{Table} okunamadı; nedenler yalnızca kod olarak gösterilecek", table);
            return FrozenDictionary<long, string>.Empty;
        }
    }

    /// <summary>Ret ('R') veya iptal ('C') edilmiş emrin nedeni; bilinmiyorsa "Kod N". Diğer durumlarda boş.</summary>
    public static string For(string? orderStatus, long code)
    {
        if (code == 0) return "";
        var map = orderStatus switch { "R" => _reject, "C" => _cancel, _ => null };
        if (map is null) return "";
        return map.TryGetValue(code, out var t) ? t : $"Kod {code}";
    }
}
