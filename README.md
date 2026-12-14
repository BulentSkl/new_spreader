# new_spreader

Spread sisteminin monorepo'su. WinForms client'ın yerini web arayüzü alıyor.

```
Tarayıcı (React + TS, dockview, AG Grid, Zustand)
    │  HTTPS (VPN)   REST /api/*   +   SignalR /hub
spread_gw  — tek .NET 10 süreci: Gateway + (eski SpreadWS) REST + web dosyaları (wwwroot)
    │  Unix domain socket + FlatBuffers
spread_engine  — C++20 / DPDK, ITCH/OUCH, botlar
```

| Klasör | İçerik |
|---|---|
| `spread_engine/` | C++ engine (meson) |
| `spread_gw/SpreadGW/` | Sunucu. Web katmanı `Web/` altında |
| `spread_gw/SpreadGW/DB/sql/` | Veritabanı migration script'leri |
| `spread_gw/scripts/gen-cert.sh` | Self-signed TLS sertifikası üretir |
| `schema/spreadgw.fbs` | Engine ↔ Gateway mesaj şeması (tek kaynak) |
| `scripts/gen-flatbuffers.sh` | Şemadan C++ (engine) ve C# (gateway) kodunu üretir |
| `web/` | React arayüzü |

## Kurulum (bir kez)

```bash
# 1) Gizli ayarlar (repoya girmez)
cat > spread_gw/SpreadGW/appsettings.Local.json <<'EOF'
{
  "ConnectionStrings": { "SpreadDB": "Host=127.0.0.1;Database=spreadeng;Username=postgres;Password=..." },
  "connections": { "MBridgeDeviceKey": "..." }
}
EOF
#    Prod'da alternatif: ConnectionStrings__SpreadDB ortam değişkeni

# 2) Migration (user_layouts tablosu, rol)
psql -h 127.0.0.1 -U postgres -d spreadeng -f spread_gw/SpreadGW/DB/sql/2026-11-23_web_user_layouts.sql

# 3) TLS sertifikası (makinenin tüm IP'leri SAN'a eklenir; ek IP/DNS argümanla verilebilir)
spread_gw/scripts/gen-cert.sh
#    İstemci PC'lerde spread_gw/SpreadGW/certs/spread.crt "Güvenilen Kök Sertifika" olarak içe aktarılırsa tarayıcı uyarısı kalkar.

# 4) Web bağımlılıkları
cd web && npm install
```

## Geliştirme

```bash
# Sunucu — tam mod (engine + aracı kurum web servisleri dahil)
cd spread_gw/SpreadGW && dotnet run

# Sunucu — sadece arayüz geliştirme: engine/aracı kuruma bağlanmaz, sahte fiyat üretir
cd spread_gw/SpreadGW && dotnet run -- --Gateway:Enabled=false --Web:DemoFeed=true

# Arayüz (hot reload): http://localhost:5173 — /api ve /hub sunucuya proxy'lenir
cd web && npm run dev
```

## Prod build / deploy

Ayrıntılı adımlar, systemd servisi, kontrol listesi ve geri alma: [docs/DEPLOY.md](docs/DEPLOY.md)

```bash
cd web && npm run build                     # çıktı → spread_gw/SpreadGW/wwwroot
cd spread_gw/SpreadGW && dotnet publish -c Release -o /opt/spread
# /opt/spread altında: SpreadGW, appsettings.json, wwwroot/, certs/  → systemd servisi olarak çalıştırılır
```

Uygulama adresi: `https://<sunucu-ip>:7443` (port: `appsettings.json → Kestrel`).

## Gateway ↔ tarayıcı sözleşmesi

- **Olaylar** (sunucu → tarayıcı): `Web/WebBridge.cs → HubEvents`. Hesaba ait olaylar yalnızca o hesabın
  SignalR grubuna gider. Pair ve ladder güncellemeleri `Web:PairPushIntervalMs` aralığıyla toplu gönderilir.
- **Komutlar** (tarayıcı → sunucu): `Web/TradingHub.cs` metodları. Hesap yetkisi her komutta sunucuda
  doğrulanır; `Owner`/kullanıcı adı ve emir referansı (ShortCode) oturumdan alınır.
- DTO'lar: `Web/Dtos.cs`, `Web/Commands.cs` ↔ `web/src/api/types.ts`.
- Engine'e giden mesajlar: `Engine/EngineLink.cs` (thread-safe).

## Loglar

- Gateway iş logları: `paths:LogPath` (varsayılan `<DataPath>/logs`)
- Web host logları: konsol (systemd altında journal)

## Roller

`users.authority = 'admin'` olanlar Admin, diğer herkes Trader. Kullanıcılar yalnızca `useraccounts`
ile kendilerine bağlı hesapların olaylarını alır.

## Ekran düzeni (layout) profilleri

- Profiller kullanıcı bazında sunucuda (`user_layouts`) tutulur: "Ofis", "Ev laptop" gibi.
- Tarayıcı (localStorage) yalnızca *bu cihazda son açılan profili* ve *kaydedilmemiş taslağı* tutar.
- Farklı çözünürlükte açılan profil oransal ölçeklenir. Yüzen pencereler ekrana sığdırılır,
  ayrı pencereler (popout) yüzen panele çevrilir ve kullanıcıya bildirilir.
- Panel ayarları (kolon sırası/genişliği, filtre, LM/MM modu) layout ile birlikte saklanır.
