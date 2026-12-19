using System.Threading.RateLimiting;
using Microsoft.AspNetCore.Authentication.Cookies;
using Microsoft.AspNetCore.HttpOverrides;
using Npgsql;
using SpreadGW.Web;

namespace SpreadGW
{
    public class Program
    {
        public static void Main(string[] args)
        {
            var builder = WebApplication.CreateBuilder(new WebApplicationOptions
            {
                Args = args,
                // systemd altında çalışırken de appsettings/certs/wwwroot uygulama klasöründen okunur
                ContentRootPath = AppContext.BaseDirectory,
            });

            // Gizli/yerel ayarlar (repoya girmez). Prod'da env değişkenleri de kullanılabilir:
            //   ConnectionStrings__SpreadDB="Host=...;Password=..."
            builder.Configuration.AddJsonFile("appsettings.Local.json", optional: true, reloadOnChange: false);
            builder.Configuration.AddEnvironmentVariables();

            // Gateway iş logları (AppLogger). Varsayılan: <DataPath>/logs
            AppLogger.LogDirectory = builder.Configuration["paths:LogPath"]
                ?? Path.Combine(builder.Configuration["paths:DataPath"] ?? AppContext.BaseDirectory, "logs");

            // Grafik geçmişi (SQLite) web katmanından da okunur; Gateway kapalıyken (demo) de çalışsın.
            SpreadGW.DB.ChartDB.DBPath = builder.Configuration["paths:ChartDBPath"];

            var connStr = builder.Configuration.GetConnectionString("SpreadDB")
                ?? throw new InvalidOperationException("ConnectionStrings:SpreadDB tanımlı değil.");

            // ---------- Servisler ----------
            builder.Services.AddSingleton(NpgsqlDataSource.Create(connStr));
            builder.Services.AddSingleton<WebDb>();
            builder.Services.AddSingleton<WebBridge>();
            builder.Services.AddSingleton<PairAdmin>();
            builder.Services.AddSingleton<SettleDatesAdmin>();
            builder.Services.AddSingleton<IndiceStocksAdmin>();
            builder.Services.AddSingleton<BotsQuery>();
            builder.Services.AddSingleton<MarketQuery>();
            builder.Services.AddHostedService<PushService>();

            // Gateway:Enabled=false → yalnızca web katmanı (engine/aracı kurum bağlantısı yok).
            // Web:DemoFeed=true → (yalnızca Gateway kapalıyken) sahte pair fiyatları.
            bool gatewayEnabled = builder.Configuration.GetValue("Gateway:Enabled", true);
            if (gatewayEnabled)
            {
                builder.Services.AddSingleton<Gateway>();
                builder.Services.AddSingleton<IPairSource, GatewayPairSource>();
                builder.Services.AddHostedService<GatewayHostedService>();
            }
            else if (builder.Configuration.GetValue("Web:DemoFeed", false))
            {
                builder.Services.AddSingleton<DemoPairFeed>();
                builder.Services.AddSingleton<IPairSource>(sp => sp.GetRequiredService<DemoPairFeed>());
                builder.Services.AddHostedService(sp => sp.GetRequiredService<DemoPairFeed>());
            }
            else
            {
                builder.Services.AddSingleton<IPairSource, EmptyPairSource>();
            }

            var sessionHours = builder.Configuration.GetValue("Web:SessionHours", 12);
            builder.Services
                .AddAuthentication(CookieAuthenticationDefaults.AuthenticationScheme)
                .AddCookie(o =>
                {
                    o.Cookie.Name = "spread.auth";
                    o.Cookie.HttpOnly = true;
                    o.Cookie.SecurePolicy = CookieSecurePolicy.Always;
                    o.Cookie.SameSite = SameSiteMode.Strict;
                    o.ExpireTimeSpan = TimeSpan.FromHours(sessionHours);
                    o.SlidingExpiration = true;
                    // SPA: yönlendirme yerine durum kodu
                    o.Events.OnRedirectToLogin = ctx => { ctx.Response.StatusCode = 401; return Task.CompletedTask; };
                    o.Events.OnRedirectToAccessDenied = ctx => { ctx.Response.StatusCode = 403; return Task.CompletedTask; };
                });
            builder.Services.AddAuthorizationBuilder()
                .AddPolicy("Admin", p => p.RequireRole(Roles.Admin));

            builder.Services.AddRateLimiter(o =>
            {
                o.RejectionStatusCode = StatusCodes.Status429TooManyRequests;
                o.AddPolicy("login", ctx => RateLimitPartition.GetFixedWindowLimiter(
                    ctx.Connection.RemoteIpAddress?.ToString() ?? "unknown",
                    _ => new FixedWindowRateLimiterOptions { PermitLimit = 10, Window = TimeSpan.FromMinutes(1) }));
            });

            builder.Services.AddSignalR(o =>
            {
                o.KeepAliveInterval = TimeSpan.FromSeconds(10);
                o.ClientTimeoutInterval = TimeSpan.FromSeconds(30);
            });

            // ---------- Pipeline ----------
            var app = builder.Build();
            SpreadGW.Web.OrderReasons.Load(app.Services.GetRequiredService<NpgsqlDataSource>(), app.Logger);

            app.UseForwardedHeaders(new ForwardedHeadersOptions
            {
                ForwardedHeaders = ForwardedHeaders.XForwardedFor | ForwardedHeaders.XForwardedProto
            });
            app.UseDefaultFiles();
            app.UseStaticFiles();
            app.UseRateLimiter();
            app.UseAuthentication();
            app.UseAuthorization();

            app.MapWebApi();
            app.MapHub<TradingHub>("/hub");
            // Bilinmeyen API yolları SPA'ya düşmesin
            app.Map("/api/{**rest}", () => Results.NotFound());
            // SPA: diğer bilinmeyen yollar index.html'e
            app.MapFallbackToFile("index.html");

            app.Run();
        }
    }

    /// <summary>Mevcut Gateway'i web host'unun yaşam döngüsü içinde başlatır.</summary>
    public sealed class GatewayHostedService(Gateway gateway, IConfiguration config, ILogger<GatewayHostedService> log)
        : IHostedService
    {
        public Task StartAsync(CancellationToken cancellationToken)
        {
            // Gateway.Start senkron ve DB/ağ işleri yapıyor; web host'unu bekletmemek için arka planda.
            _ = Task.Run(() =>
            {
                try { gateway.Start(config); }
                catch (Exception ex) { log.LogCritical(ex, "Gateway başlatılamadı"); }
            }, cancellationToken);
            return Task.CompletedTask;
        }

        public Task StopAsync(CancellationToken cancellationToken) => Task.CompletedTask;
    }
}
