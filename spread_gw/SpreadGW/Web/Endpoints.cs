using System.Security.Claims;
using SpreadGW.DB;
using System.Text.Json;
using Microsoft.AspNetCore.Authentication;
using Microsoft.AspNetCore.Authentication.Cookies;

namespace SpreadGW.Web;

public sealed record LoginRequest(string UserName, string Password);
public sealed record MeResponse(long UserId, string UserName, string Role, string? ShortCode, List<AccountInfo> Accounts);
public sealed record SaveLayoutRequest(string Name, JsonElement Layout, int? ScreenWidth, int? ScreenHeight);

/// <summary>MarketView ilk yükleme satırı: pair tanımı + son hesaplanan değerler.</summary>
public sealed record PairRow(
    long PairId, long PairType, string SpotSymbol, string FutureSymbol, DateTime? FutureExpireDate,
    int DaysToExpire, long SpotOrderbookId, long FutureOrderbookId, PairTick Last);

public static class Endpoints
{
    public static void MapWebApi(this WebApplication app)
    {
        var api = app.MapGroup("/api");

        // ---------------- Auth ----------------
        var auth = api.MapGroup("/auth");

        auth.MapPost("/login", async (LoginRequest req, WebDb db, HttpContext http, IConfiguration cfg, ILoggerFactory lf) =>
        {
            var log = lf.CreateLogger("Auth");
            if (string.IsNullOrWhiteSpace(req.UserName) || string.IsNullOrEmpty(req.Password))
                return Results.BadRequest(new { error = "Kullanıcı adı ve şifre gerekli." });

            var user = await db.FindUserAsync(req.UserName.Trim());
            if (user is null || !PasswordHelper.VerifyPassword(user.PasswordHash, req.Password))
            {
                log.LogWarning("Başarısız giriş: {User} ({Ip})", req.UserName, http.Connection.RemoteIpAddress);
                return Results.Json(new { error = "Giriş bilgileri hatalı!" }, statusCode: StatusCodes.Status401Unauthorized);
            }

            // Not: WinForms oturumunu düşürmemek için users.sessionid'ye dokunulmaz;
            // web oturumu tamamen cookie üzerinden yürür.
            var claims = new List<Claim>
            {
                new(ClaimTypes.NameIdentifier, user.UserId.ToString()),
                new(ClaimTypes.Name, user.UserName),
                new(ClaimTypes.Role, user.Role),
            };
            if (user.ShortCode is not null) claims.Add(new(ClaimsExtensions.ShortCodeClaim, user.ShortCode));

            var principal = new ClaimsPrincipal(new ClaimsIdentity(claims, CookieAuthenticationDefaults.AuthenticationScheme));
            await http.SignInAsync(CookieAuthenticationDefaults.AuthenticationScheme, principal);
            log.LogInformation("Web giriş: {User} ({Role})", user.UserName, user.Role);

            var accounts = await db.GetUserAccountsAsync(user.UserId);
            return Results.Ok(new MeResponse(user.UserId, user.UserName, user.Role, user.ShortCode, accounts));
        }).RequireRateLimiting("login");

        auth.MapPost("/logout", async (HttpContext http) =>
        {
            await http.SignOutAsync(CookieAuthenticationDefaults.AuthenticationScheme);
            return Results.NoContent();
        });

        auth.MapGet("/me", async (ClaimsPrincipal user, WebDb db) =>
        {
            var id = user.GetUserId();
            var accounts = await db.GetUserAccountsAsync(id);
            return Results.Ok(new MeResponse(id, user.Identity!.Name!,
                user.FindFirstValue(ClaimTypes.Role) ?? Roles.Trader,
                user.FindFirstValue(ClaimsExtensions.ShortCodeClaim), accounts));
        }).RequireAuthorization();

        // ---------------- Market ----------------
        var market = api.MapGroup("/market").RequireAuthorization();

        market.MapGet("/pairs", (IPairSource source) =>
            Results.Ok(source.GetPairs().OrderBy(r => r.SpotSymbol).ThenBy(r => r.FutureExpireDate)));

        market.MapGet("/indices", (WebBridge bridge) => Results.Ok(bridge.IndexValues()));

        // Pair numarasından sembol (aktif listede olmayan pair'lerin pozisyonları için): ?ids=1241,1242
        market.MapGet("/pairs/lookup", async (string? ids, MarketQuery q) =>
        {
            var list = (ids ?? "").Split(',', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries)
                .Select(x => long.TryParse(x, out var v) ? v : 0).Where(v => v > 0).Distinct().ToArray();
            if (list.Length is 0 or > 500) return Results.BadRequest();
            return Results.Ok(await q.PairNamesAsync(list));
        });

        // Kademe tablosu (ladder fiyat ızgarası)
        market.MapGet("/symbols/{id:long}/ticks", async (long id, MarketQuery q) =>
            id is > 0 and <= int.MaxValue ? Results.Ok(await q.TickSizesAsync(id)) : Results.BadRequest());

        // Endeks bileşenleri + divisor (endeks arbitraj hesaplayıcısı)
        market.MapGet("/indices/{name}/components", async (string name, BotsQuery q) =>
        {
            var n = IndiceStocksAdmin.NormCode(name);
            if (n is null) return Results.BadRequest(new { error = "Geçersiz endeks adı." });
            var dto = await q.IndexComponentsAsync(n);
            return dto is null ? Results.NotFound() : Results.Ok(dto);
        });

        // Spread grafiği geçmişi: ?frame=m5&limit=1500. Son bar bellekteki açık bar ile tamamlanır.
        market.MapGet("/chart/{pairId:long}", (long pairId, string? frame, int? limit, IServiceProvider sp) =>
        {
            frame ??= "m5";
            if (!ChartDB.IsValidFrame(frame)) return Results.BadRequest(new { error = "Geçersiz zaman dilimi." });
            if (string.IsNullOrEmpty(ChartDB.DBPath)) return Results.Ok(Array.Empty<ChartBarDto>());
            var bars = ChartDB.Instance.GetBars(pairId, frame, Math.Clamp(limit ?? 1500, 10, 5000));
            if (sp.GetService<Gateway>()?.GetCurrentBar(pairId, frame) is { } cur)
            {
                if (bars.Count > 0 && bars[^1].Timestamp == cur.Timestamp) bars[^1] = cur;
                else if (bars.Count == 0 || bars[^1].Timestamp < cur.Timestamp) bars.Add(cur);
            }
            return Results.Ok(bars.Select(ChartBarDto.From));
        });

        // Hatalı bar silme. time: ChartBarDto.Time. Açık (güncellenmekte olan) bar silinemez.
        market.MapDelete("/chart/{pairId:long}/{frame}/{time:long}", (long pairId, string frame, long time,
            ClaimsPrincipal u, IServiceProvider sp, ILogger<ChartDB> log) =>
        {
            if (!ChartDB.IsValidFrame(frame)) return Results.BadRequest(new { error = "Geçersiz zaman dilimi." });
            if (string.IsNullOrEmpty(ChartDB.DBPath)) return Results.NotFound();
            var ticks = ChartBarDto.ToTicks(time);
            if (sp.GetService<Gateway>()?.GetCurrentBar(pairId, frame) is { } cur && cur.Timestamp == ticks)
                return Results.BadRequest(new { error = "Açık bar silinemez; dönem kapandıktan sonra silin." });
            if (!ChartDB.Instance.DeleteBar(pairId, frame, ticks)) return Results.NotFound();
            log.LogInformation("Bar silindi: pair {Pair} {Frame} {Time} — {User}", pairId, frame,
                new DateTime(ticks).ToString("yyyy-MM-dd HH:mm"), u.Identity?.Name);
            return Results.NoContent();
        });

        market.MapGet("/symbols", (IServiceProvider sp) =>
            Results.Ok(sp.GetService<Gateway>()?.GetSymbols().OrderBy(s => s.Code) ?? Enumerable.Empty<SymbolDto>()));

        // ---------------- Hesap durumu ----------------
        var accounts = api.MapGroup("/accounts").RequireAuthorization();

        accounts.MapGet("/{id:long}/snapshot", async (long id, ClaimsPrincipal u, WebDb db, IServiceProvider sp) =>
        {
            if (!await db.UserHasAccountAsync(u.GetUserId(), id)) return Results.Forbid();
            var gw = sp.GetService<Gateway>();
            var snap = gw?.GetAccountSnapshot(id);
            var stops = await db.GetActiveStopOrdersAsync(id);
            return Results.Ok(new
            {
                accountId = id,
                tickets = snap?.Tickets ?? [],
                orders = snap?.Orders ?? [],
                pairPositions = snap?.PairPositions ?? [],
                symbolPositions = snap?.SymbolPositions ?? [],
                margins = snap?.Margins ?? [],
                stopOrders = stops,
            });
        });

        // Spread pozisyonuna bağlanabilecek (pairid = 0) gerçekleşmeler: pair'in spot ve vadeli sembolleri, son N gün
        accounts.MapGet("/{id:long}/pairs/{pairId:long}/unassigned-executions", async (long id, long pairId, int? days, ClaimsPrincipal u, WebDb db, IServiceProvider sp) =>
        {
            if (!await db.UserHasAccountAsync(u.GetUserId(), id)) return Results.Forbid();
            var gw = sp.GetService<Gateway>();
            if (gw is null) return Results.Ok(Array.Empty<UnassignedExecutionDto>());
            var list = await Task.Run(() => gw.GetUnassignedExecutions(id, pairId, Math.Clamp(days ?? 10, 1, 90)));
            return list is null ? Results.NotFound(new { error = "Pair bulunamadı." }) : Results.Ok(list);
        });

        // ---------------- Botlar ----------------
        accounts.MapGet("/{id:long}/bots", async (long id, string? type, ClaimsPrincipal u, WebDb db, BotsQuery q) =>
        {
            if (!await db.UserHasAccountAsync(u.GetUserId(), id)) return Results.Forbid();
            return Results.Ok(await q.ListAsync(id, string.IsNullOrWhiteSpace(type) ? null : type.Trim().ToUpperInvariant()));
        });

        accounts.MapGet("/{id:long}/bots/{botId:long}/executions", async (long id, long botId, ClaimsPrincipal u, WebDb db, BotsQuery q) =>
        {
            if (!await db.UserHasAccountAsync(u.GetUserId(), id)) return Results.Forbid();
            if (await q.BotAccountAsync(botId) != id) return Results.NotFound();
            return Results.Ok(await q.ExecutionsAsync(id, botId));
        });

        // ---------------- Kullanıcı ayarları ----------------
        var settings = api.MapGroup("/settings").RequireAuthorization();

        settings.MapGet("/{key}", async (string key, ClaimsPrincipal u, WebDb db) =>
            await db.GetSettingAsync(u.GetUserId(), key) is { } v ? Results.Ok(v) : Results.NoContent());

        settings.MapPut("/{key}", async (string key, JsonElement value, ClaimsPrincipal u, WebDb db) =>
        {
            if (key.Length > 64 || value.GetRawText().Length > 500_000) return Results.BadRequest();
            await db.SetSettingAsync(u.GetUserId(), key, value);
            return Results.NoContent();
        });

        // ---------------- Layout profilleri ----------------
        var layouts = api.MapGroup("/layouts").RequireAuthorization();

        layouts.MapGet("/", async (ClaimsPrincipal u, WebDb db) =>
            Results.Ok(await db.ListLayoutsAsync(u.GetUserId())));

        layouts.MapGet("/{id:long}", async (long id, ClaimsPrincipal u, WebDb db) =>
            await db.GetLayoutAsync(u.GetUserId(), id) is { } doc ? Results.Ok(doc) : Results.NotFound());

        layouts.MapPost("/", async (SaveLayoutRequest req, ClaimsPrincipal u, WebDb db) =>
        {
            var name = req.Name?.Trim();
            if (string.IsNullOrEmpty(name) || name.Length > 64)
                return Results.BadRequest(new { error = "Profil adı 1-64 karakter olmalı." });
            if (req.Layout.ValueKind != JsonValueKind.Object)
                return Results.BadRequest(new { error = "Geçersiz layout." });
            if (req.Layout.GetRawText().Length > 1_000_000)
                return Results.BadRequest(new { error = "Layout çok büyük." });

            var id = await db.UpsertLayoutAsync(u.GetUserId(), name, req.Layout, req.ScreenWidth, req.ScreenHeight);
            return Results.Ok(new { id });
        });

        layouts.MapDelete("/{id:long}", async (long id, ClaimsPrincipal u, WebDb db) =>
            await db.DeleteLayoutAsync(u.GetUserId(), id) ? Results.NoContent() : Results.NotFound());

        layouts.MapPost("/{id:long}/default", async (long id, ClaimsPrincipal u, WebDb db) =>
            await db.SetDefaultLayoutAsync(u.GetUserId(), id) ? Results.NoContent() : Results.NotFound());

        // ---------------- Admin: pair tanımları ----------------
        var admin = api.MapGroup("/admin").RequireAuthorization("Admin");

        admin.MapGet("/pairs", async (PairAdmin pa) =>
            Results.Ok(new { defined = await pa.ListDefinedAsync(), candidates = await pa.ListCandidatesAsync() }));

        admin.MapPost("/pairs", async (AddPairsRequest req, PairAdmin pa, ClaimsPrincipal u) =>
        {
            if (req.Items is not { Count: > 0 } || req.Items.Count > 2000) return Results.BadRequest(new { error = "Geçersiz istek." });
            var (added, rejected) = await pa.AddAsync(req.Items);
            var (notified, warning) = added > 0 ? await pa.ApplyAsync(u.Identity!.Name!) : (false, null);
            if (rejected.Count > 0)
                warning = $"{rejected.Count} kayıt eklenemedi (zaten tanımlı veya orderbook'ta yok)." + (warning is null ? "" : " " + warning);
            return Results.Ok(new PairChangeResult(added, notified, warning));
        });

        admin.MapPost("/pairs/delete", async (DeletePairsRequest req, PairAdmin pa, ClaimsPrincipal u) =>
        {
            if (req.Ids is not { Count: > 0 } || req.Ids.Count > 2000) return Results.BadRequest(new { error = "Geçersiz istek." });
            var n = await pa.DeleteAsync(req.Ids);
            var (notified, warning) = n > 0 ? await pa.ApplyAsync(u.Identity!.Name!) : (false, null);
            return Results.Ok(new PairChangeResult(n, notified, warning));
        });

        // ---------------- Admin: takas tarihleri ----------------
        admin.MapGet("/settle-dates", async (SettleDatesAdmin sd) =>
        {
            var (items, missing) = await sd.ListAsync();
            return Results.Ok(new { items, missing });
        });

        admin.MapPut("/settle-dates", async (SaveSettleDateRequest req, SettleDatesAdmin sd, PairAdmin pa, ClaimsPrincipal u) =>
        {
            var exp = req.ExpireDate.Date;
            if (exp.Year < 2000 || exp.Year > 2100) return Results.BadRequest(new { error = "Geçersiz vade tarihi." });
            if (req.SettleDate is { } s && (s.Date < exp || s.Date > exp.AddDays(31)))
                return Results.BadRequest(new { error = "Takas tarihi vade ile vade + 31 gün arasında olmalı." });
            await sd.SaveAsync(exp, req.SettleDate?.Date);
            var (notified, warning) = await pa.ApplyAsync(u.Identity!.Name!);
            return Results.Ok(new PairChangeResult(1, notified, warning));
        });

        admin.MapDelete("/settle-dates/{date}", async (DateTime date, SettleDatesAdmin sd, PairAdmin pa, ClaimsPrincipal u) =>
        {
            if (!await sd.DeleteAsync(date.Date)) return Results.NotFound();
            var (notified, warning) = await pa.ApplyAsync(u.Identity!.Name!);
            return Results.Ok(new PairChangeResult(1, notified, warning));
        });

        // ---------------- Admin: endeks tanımları ve bileşenleri ----------------
        admin.MapGet("/indice-stocks", async (IndiceStocksAdmin ix) =>
            Results.Ok(new { stocks = await ix.ListAsync(), indices = await ix.ListIndicesAsync() }));

        admin.MapPut("/indice-stocks", async (SaveIndiceStockRequest req, IndiceStocksAdmin ix, ClaimsPrincipal u) =>
        {
            var indice = IndiceStocksAdmin.NormCode(req.IndiceName);
            var stock = IndiceStocksAdmin.NormCode(req.StockCode);
            if (indice is null) return Results.BadRequest(new { error = "Geçersiz endeks adı." });
            if (stock is null) return Results.BadRequest(new { error = "Geçersiz hisse kodu." });
            if (req.Shares is not { } shares || shares < 0) return Results.BadRequest(new { error = "Pay adedi 0 veya pozitif olmalı." });
            var (ok, row) = await ix.SaveAsync(req.Id, indice, stock, shares);
            if (!ok) return Results.Conflict(new { error = $"{indice} / {stock} zaten tanımlı." });
            if (row is null) return Results.NotFound();
            var (notified, warning) = await ix.NotifyEngineAsync(u.Identity!.Name!);
            return Results.Ok(new IndiceChangeResult(1, notified, warning));
        });

        admin.MapPost("/indice-stocks/delete", async (DeleteIndiceStocksRequest req, IndiceStocksAdmin ix, ClaimsPrincipal u) =>
        {
            if (req.Ids is not { Count: > 0 } || req.Ids.Count > IndiceStocksAdmin.MaxImport)
                return Results.BadRequest(new { error = "Geçersiz istek." });
            var n = await ix.DeleteAsync(req.Ids);
            var (notified, warning) = n > 0 ? await ix.NotifyEngineAsync(u.Identity!.Name!) : (false, null);
            return Results.Ok(new IndiceChangeResult(n, notified, warning));
        });

        admin.MapPost("/indice-stocks/import", async (ImportIndiceStocksRequest req, IndiceStocksAdmin ix, ClaimsPrincipal u) =>
        {
            if (req.Items is not { Count: > 0 } || req.Items.Count > IndiceStocksAdmin.MaxImport)
                return Results.BadRequest(new { error = $"Dosyada 1–{IndiceStocksAdmin.MaxImport} kayıt olmalı." });
            var map = new Dictionary<(string, string), long>();
            for (int i = 0; i < req.Items.Count; i++)
            {
                var it = req.Items[i];
                var indice = IndiceStocksAdmin.NormCode(it.IndiceName);
                var stock = IndiceStocksAdmin.NormCode(it.StockCode);
                if (indice is null || stock is null || it.Shares is not { } sh || sh < 0)
                    return Results.BadRequest(new { error = $"{i + 1}. kayıt geçersiz." });
                map[(indice, stock)] = sh;  // tekrar edende son değer geçerli
            }
            var items = map.Select(kv => (kv.Key.Item1, kv.Key.Item2, kv.Value)).ToList();
            var r = await ix.ImportAsync(items, req.ReplaceIndices);
            if (r.Inserted + r.Updated + r.Deleted == 0) return Results.Ok(r);
            var (notified, warning) = await ix.NotifyEngineAsync(u.Identity!.Name!);
            return Results.Ok(r with { EngineNotified = notified, Warning = warning });
        });

        admin.MapPut("/indices", async (SaveIndiceRequest req, IndiceStocksAdmin ix, ClaimsPrincipal u) =>
        {
            var indice = IndiceStocksAdmin.NormCode(req.IndiceName);
            if (indice is null) return Results.BadRequest(new { error = "Geçersiz endeks adı." });
            if (req.Divisor is not { } d || d <= 0) return Results.BadRequest(new { error = "Divisor pozitif olmalı." });
            await ix.SaveDivisorAsync(indice, d, u.Identity!.Name!);
            var (notified, warning) = await ix.NotifyEngineAsync(u.Identity!.Name!);
            return Results.Ok(new IndiceChangeResult(1, notified, warning));
        });

        admin.MapDelete("/indices/{name}", async (string name, IndiceStocksAdmin ix, ClaimsPrincipal u) =>
        {
            var indice = IndiceStocksAdmin.NormCode(name);
            if (indice is null || !await ix.DeleteIndiceAsync(indice)) return Results.NotFound();
            var (notified, warning) = await ix.NotifyEngineAsync(u.Identity!.Name!);
            return Results.Ok(new IndiceChangeResult(1, notified, warning));
        });

        // ---------------- Sağlık ----------------
        api.MapGet("/health", () => Results.Ok(new { status = "ok", time = DateTime.Now }));
    }
}
