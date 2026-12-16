# SPREAD — Prod kurulum ve güncelleme kılavuzu

Bu belge web arayüzlü yeni sistemin (spread_gw + web + spread_engine) prod makinesine kurulmasını ve
güncellenmesini anlatır. Sistem tek makinede çalışır: engine ile gateway aynı sunucuda, aralarında Unix
domain socket var. Kullanıcılar VPN üzerinden HTTPS ile bağlanır.

```
Tarayıcı ──HTTPS :7443 (VPN)──▶ SpreadGW (.NET 10: REST /api, SignalR /hub, web dosyaları)
                                    │  Unix socket (connections:EngineSocket)
                                    ▼
                               spreadeng (C++ / DPDK)        PostgreSQL (spreadeng DB)
```

> **Uyarı:** Tam modda SpreadGW aracı kuruma (Marbaş) gerçek kimlik bilgileriyle bağlanır ve emir
> iletir. Kuruluma başlamadan önce hangi hesapların açık olacağını kararlaştırın (bkz. Adım 4).

---

## 0. Ön koşullar

| Gereken | Not |
|---|---|
| Linux sunucu, engine'in çalıştığı makine | DPDK ağ kartı, engine için `root` yetkisi |
| .NET 10 ASP.NET Core Runtime | `dotnet --list-runtimes` → `Microsoft.AspNetCore.App 10.x`. Self-contained publish yapılırsa gerekmez (Adım 2) |
| Node.js + npm | Yalnızca derleme makinesinde (web arayüzü derlemesi) |
| PostgreSQL erişimi | `spreadeng` veritabanı; şema değişiklikleri için yetkili kullanıcı |
| `openssl` | TLS sertifikası üretimi |
| Meson + Ninja + engine bağımlılıkları | Yalnızca engine derlenecekse |

Kurulum dizinleri (öneri, kendi düzeninize göre değiştirin):

| Dizin | İçerik |
|---|---|
| `/opt/spread` | SpreadGW yayın çıktısı (`SpreadGW`, `appsettings.json`, `wwwroot/`, `certs/`) |
| `/etc/spread/spreadgw.env` | Gizli ayarlar (veritabanı parolası vb.), `chmod 600` |
| `paths:DataPath` (ör. `/home/bulent/data/spreadgw/`) | Hesap dosyaları (`acc_web_*.json`), loglar, geçici dosyalar |

---

## 1. Derleme

Repo kökünde, temiz ve güncel bir çalışma kopyasında:

```bash
git status                     # commit edilmemiş değişiklik olmamalı
git log --oneline -1           # yayınlanacak commit'i not alın

# Web arayüzü → spread_gw/SpreadGW/wwwroot
cd web
npm ci
npm run build                  # tsc + vite; çıktı ../spread_gw/SpreadGW/wwwroot (eskisini siler)
cd ..
```

`npm run build` hatasız bitmelidir. "Some chunks are larger than 2000 kB" uyarısı zararsızdır.

## 2. Sunucu yayını (publish)

```bash
cd spread_gw/SpreadGW
dotnet publish -c Release -o /tmp/spread-publish
```

Çıktıya `wwwroot/` (Adım 1'de derlenen arayüz) ve `appsettings.json` dahildir.

Sunucuda .NET runtime yoksa self-contained yayın:

```bash
dotnet publish -c Release -r linux-x64 --self-contained true -o /tmp/spread-publish
```

## 3. Yapılandırma

Ayarlar şu sırayla okunur; sonraki öncekini ezer:

1. `appsettings.json` (repodan gelir, gizli bilgi içermez)
2. `appsettings.Local.json` (aynı klasörde, isteğe bağlı, repoya girmez)
3. Ortam değişkenleri (`Bölüm__Anahtar` biçiminde, ör. `ConnectionStrings__SpreadDB`)

Prod'da gizli değerleri ortam değişkeni dosyasında tutun:

```bash
sudo mkdir -p /etc/spread
sudo tee /etc/spread/spreadgw.env >/dev/null <<'EOF'
ConnectionStrings__SpreadDB=Host=127.0.0.1;Database=spreadeng;Username=...;Password=...
connections__MBridgeDeviceKey=...
EOF
sudo chmod 600 /etc/spread/spreadgw.env
```

`appsettings.json` içinde kontrol edilecek anahtarlar:

| Anahtar | Açıklama |
|---|---|
| `paths:DataPath`, `TempPath`, `LogPath`, `ChartDBPath` | Var olan, servis kullanıcısının yazabildiği dizinler |
| `connections:EngineSocket` | Engine'in açtığı Unix socket yolu (varsayılan `/tmp/my_gateway_socket`) |
| `connections:MBridgeIP`, `MBridgePort` | Mobil köprü |
| `Kestrel:Endpoints:Https:Url` | Dinleme adresi (varsayılan `https://0.0.0.0:7443`) |
| `Kestrel:...:Certificate:Path`, `KeyPath` | TLS sertifikası (çalışma dizinine göre `certs/...`) |
| `Web:SessionHours` | Oturum süresi (saat) |
| `Web:PairPushIntervalMs` | Fiyat güncellemelerinin tarayıcıya gönderilme aralığı |

**Prod'da şunlar olmamalı:** `Gateway:Enabled=false` ve `Web:DemoFeed=true`. Bunlar yalnızca arayüz
geliştirme içindir. Gateway'i kapatır ve sahte fiyat üretirler.

## 4. Aracı kurum hesapları

Her hesap için `paths:DataPath` altında `acc_web_spot_<hesapId>.json` ve `acc_web_viop_<hesapId>.json`
dosyaları bulunur. Dosyadaki `enabled` alanı `1` ise gateway o hesapla aracı kuruma bağlanır, `0` ise bağlanmaz.

```bash
grep -H '"enabled"' /home/bulent/data/spreadgw/acc_web_*.json
```

Geliştirme sırasında bu dosyaların hepsi `enabled: 0` yapılmıştı. Prod'a geçerken yalnızca işlem
yapılacak hesapları bilinçli olarak `1` yapın.

## 5. Veritabanı

Web katmanının ihtiyaç duyduğu şema değişiklikleri `spread_gw/SpreadGW/DB/sql/` altındadır. Hepsi
tekrar çalıştırılabilir (`IF NOT EXISTS`). Uygulanmamış olanları tarih sırasıyla çalıştırın:

```bash
cd spread_gw/SpreadGW/DB/sql
psql -h 127.0.0.1 -U <kullanıcı> -d spreadeng -f 2026-09-17_symbolopenpositions_drop_pairid.sql
psql -h 127.0.0.1 -U <kullanıcı> -d spreadeng -f 2026-11-23_web_user_layouts.sql
psql -h 127.0.0.1 -U <kullanıcı> -d spreadeng -f 2026-11-23_web_user_settings.sql
```

- `user_layouts`: kullanıcı ekran düzeni profilleri.
- `user_settings`: tema, emir limitleri, ladder hazır miktarları vb.
- `indices` tablosu (endeks divisor tanımları) ilk kullanımda SpreadGW tarafından otomatik oluşturulur.

**Roller:** `users.authority` kolonu `admin` olan kullanıcı Admin, diğerleri Trader'dır. Admin'e özel
paneller: Pairs, Settle Dates, Index Stocks.

```sql
SELECT username, authority FROM users ORDER BY username;
```

## 6. TLS sertifikası

VPN içi kullanım için self-signed sertifika:

```bash
spread_gw/scripts/gen-cert.sh /opt/spread/certs [ek_ip_veya_dns ...]
```

Script makinenin bütün IPv4 adreslerini ve `localhost`'u sertifikaya ekler. Kullanıcıların bağlanacağı
VPN adresi bu listede yoksa argüman olarak verin. İstemci PC'lerde `spread.crt` "Güvenilen Kök
Sertifika Yetkilileri" deposuna aktarılırsa tarayıcı uyarısı kalkar.

`spread.key` dosyasını yalnızca servis kullanıcısı okuyabilmelidir (`chmod 600`).

## 7. Dosyaları yerine koyma

İlk kurulumda:

```bash
sudo mkdir -p /opt/spread
sudo rsync -a /tmp/spread-publish/ /opt/spread/
# certs/ Adım 6'da /opt/spread/certs altına üretildi
```

`appsettings.Local.json` kullanıyorsanız `/opt/spread/` altına koyun. Ortam değişkeni dosyası
kullanıyorsanız buna gerek yoktur.

## 8. systemd servisi (SpreadGW)

`/etc/systemd/system/spreadgw.service`:

```ini
[Unit]
Description=SPREAD Gateway + Web
After=network-online.target postgresql.service
Wants=network-online.target

[Service]
WorkingDirectory=/opt/spread
ExecStart=/opt/spread/SpreadGW
# Framework-dependent yayında: ExecStart=/usr/bin/dotnet /opt/spread/SpreadGW.dll
EnvironmentFile=/etc/spread/spreadgw.env
Environment=ASPNETCORE_ENVIRONMENT=Production
User=<servis_kullanıcısı>
Restart=on-failure
RestartSec=5
KillSignal=SIGINT
TimeoutStopSec=30

[Install]
WantedBy=multi-user.target
```

```bash
sudo systemctl daemon-reload
sudo systemctl enable spreadgw
```

- `WorkingDirectory` önemlidir: sertifika yolu (`certs/...`) ve `appsettings.json` buna göre bulunur.
- Servis kullanıcısı engine socket'ine (`connections:EngineSocket`) bağlanabilmeli ve `paths:*`
  dizinlerine yazabilmelidir. Engine `root` olarak çalıştığı için socket izinlerini ilk kurulumda
  kontrol edin.

## 9. Başlatma sırası

1. **PostgreSQL** çalışıyor olmalı.
2. **Engine:** `spread_engine/runspread.sh` ile başlatılır. Script `build/spreadeng`'i çalıştırır.
   - Script içindeki `-date` parametresinin güncel işlem gününü gösterdiğini kontrol edin.
   - Engine'in doğru derleme klasörü `spread_engine/build/`'dir. `builddir-*` klasörleri eski repoyu derler.
3. **SpreadGW:** `sudo systemctl start spreadgw`

## 10. Kontrol listesi (her kurulum / güncellemeden sonra)

```bash
sudo systemctl status spreadgw --no-pager
journalctl -u spreadgw -n 100 --no-pager      # "Now listening on: https://0.0.0.0:7443" görülmeli
ls -l /tmp/my_gateway_socket                  # engine socket'i (connections:EngineSocket) var mı
curl -sk -o /dev/null -w '%{http_code}\n' https://localhost:7443/   # 200 beklenir
```

Tarayıcıdan (`https://<sunucu-ip>:7443`):

- [ ] Giriş yapılabiliyor, üst barda "Bağlı" yeşil.
- [ ] Market View'da fiyatlar canlı akıyor, kontrat adları "EREGL 12" biçiminde.
- [ ] Hesap seçici doğru hesabı gösteriyor; OMS ve Positions yükleniyor.
- [ ] Kullanıcı menüsü › Tema değişiyor; çıkış-giriş sonrası seçim korunuyor (`user_settings` çalışıyor).
- [ ] Ladder'da derinlik geliyor (bir sembol seçerek).
- [ ] Admin kullanıcıyla Pairs / Settle Dates açılıyor.
- [ ] İlk emir küçük miktarla ve onaylı (Ladder "Onaysız" kapalı) denenir.

## 11. Güncelleme

```bash
# Derleme makinesinde: Adım 1 ve 2 (yeni /tmp/spread-publish)

# Sunucuda: yedek al, durdur, kopyala, başlat
sudo systemctl stop spreadgw
sudo cp -a /opt/spread /opt/spread.bak-$(date +%Y%m%d-%H%M)
sudo rsync -a --delete --exclude certs/ --exclude appsettings.Local.json /tmp/spread-publish/ /opt/spread/
# Yeni SQL dosyası geldiyse: Adım 5
sudo systemctl start spreadgw
# Adım 10 kontrol listesi
```

- `--delete` eski arayüz dosyalarını temizler; `certs/` ve `appsettings.Local.json` korunur.
- `appsettings.json` repodan gelir. Sunucuya özel bir değişikliği varsa bu dosyada değil,
  `appsettings.Local.json`'da ya da ortam değişkeninde tutun; yoksa güncellemede ezilir.
- SpreadGW yeniden başlayınca kullanıcıların oturumu düşer ve tekrar giriş yapmaları gerekir
  (oturum anahtarları kalıcı saklanmıyor). Güncellemeyi seans dışında yapın.
- Tarayıcılar yeni arayüzü sayfa yenilenince alır. Açık kalan eski sekmeler bağlantı koptuğunda
  yeniden yüklenmelidir.

## 12. Geri alma

```bash
sudo systemctl stop spreadgw
sudo rm -rf /opt/spread
sudo mv /opt/spread.bak-<tarih> /opt/spread
sudo systemctl start spreadgw
```

SQL dosyaları yalnızca tablo ekler; geri alırken veritabanında işlem gerekmez.
`2026-09-17_symbolopenpositions_drop_pairid.sql` bir kolonu siler. Bu kolonu kullanan eski bir
sürüme dönülecekse ayrıca değerlendirin.

## 13. Loglar

| Ne | Nerede |
|---|---|
| SpreadGW (ASP.NET) | `journalctl -u spreadgw` |
| Gateway iş logları | `paths:LogPath` (varsayılan `<DataPath>/logs`) |
| Hesap web servisi logları | `paths:TempPath` altında `acc_web_*` |
| Engine | runspread.sh çıktısı ve engine log dizini |
