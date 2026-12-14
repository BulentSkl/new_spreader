# SPREAD: TT görünümü, yazılımcı iş listesi

Bu paket SPREAD web uygulamasının yeni görünümünü anlatır. Önce 00_BENI_OKU.pdf okunur. Fonksiyonlar değişmiyor; aşağıda **A** her ekranda uygulanacak görünüm kuralları, **B** ekran bazında yapılacak değişiklikler (eski/yeni resimli), **C** Eray'ın ikinci aşama fonksiyon istekleri, **D** yazılımcının kodda kontrol edeceği konular.

Dosyalar: `themes.css` (6 temanın renkleri ve font/ölçü değişkenleri), `tokens.json` (aynı renkler, her birinin ne için kullanıldığıyla), `img/bugun` ve `img/yeni` (aynı numaralı dosyalar eski/yeni), `img/temalar` (her ekran 6 temada).

## A. Her ekranda (sadece görünüm)

### A1. Renkler: 6 tema, hepsi CSS değişkeni
- Uygulamadaki her renk bir değişkenden gelir (themes.css, tokens.json). Kodda sabit hex kalmaz.
- Kök elemana .th-ttklasik, .th-ttdark, .th-siyah, .th-beyaz, .th-koyu (Gece) veya .th-kontrast verilir; tema değişince sadece bu sınıf değişir.
- Varsayılan tema: TT Dark. Kullanıcı değiştirebilir; seçim kullanıcı ayarı olarak saklanır (öneri: kullanıcı menüsüne "Tema" satırı).

### A2. Font
- Her yerde Roboto (Eray'ın seçimi): 400 normal, 500 rakamlar ve başlıklar, 600 sadece en iyi fiyat ve seçili değer. Google Fonts'ta ücretsiz.
- Bütün rakam hücrelerinde (fiyat, miktar, getiri, saat) font-variant-numeric: tabular-nums. Rakamlar eşit genişlikte olur, kolonlar alt alta hizalı durur.
- Boyut: yazı 13px, tablo başlığı 12px, Trader değer kutuları 13px. Bugünkünden bir boy büyük; okunabilirlik için küçültülmesin.

### A3. Şekil ve ölçü
- Köşeler 2px (bugün 4–10px). Rozet ve haplar köşeli.
- Satır yüksekliği: tablo 26px, Trader 30px, Ladder 19px. Çizgiler 1px.
- Dialog gölgesi: 0 4px 14px rgba(0,0,0,.45).

### A4. Renk kuralları (Autospreader)
- Alış mavi (--bc), satış kırmızı (--ac). Değer 0 ise hücre dolgusuz ve soluk (--t4).
- Bugünkü mor vurgu (seçili düğme, odak çerçevesi, LM/MM) mavi vurguya (--fc) döner.
- Bugün yeşil yanan "değer değişti" hücresi hafif gri (--hv) olur; mavi/kırmızıyla karışmaz.
- Turuncu sadece bekleyen hedge için. Faz 4/5 rozetleri nötr gri.
- Sayı biçimi bugünkü gibi kalır: 1,234.50 (binlik virgül, ondalık nokta).

## B. Ekran bazında değişiklikler

### B1. Market View: kontrat adı "EREGL 12" biçiminde
Eski: `img/bugun/02_market_view.jpg` · Yeni: `img/yeni/02_market_view.png`

- İlk kolon "Kontrat": hisse kodu + vadenin ay kodu. F_EREGL1226 → EREGL 12, F_AKSEN0227 → AKSEN 02. Sondaki ek kodlar yazılmaz: F_BIMAS1226N1 → BIMAS 12.
- Spot "Ticker" kolonu ve F_ kodlu "Future" kolonu kalkar; yerine bu tek kolon gelir. Sıralama bu kolona göre.
- Diğer kolonlar ve sırası aynı: B.Yld, Bid, Ask, A.Yld, Sp Bid, Sp Ask, Ft Bid, Ft Ask, Exp.Date, Gün.
- Bid ve Ask dolu mavi / kırmızı; getiriler --inf, yüksek A.Yld --ok.

### B2. Trader: eski Spread Client v2 düzeni
Eski: `img/bugun/03_trader.jpg` · Yeni: `img/yeni/03_trader.png`

- Her satır: kontrat etiketi (AKSEN 12) + QB, QA, HB, HA düğmeleri ve değer kutuları. QB = LM Bid, QA = LM Ask, HB = MM Bid, HA = MM Ask.
- Düğmeye basınca satır açılır: ⚙, SS, @MO, POR, 1:n; seçilen kutu ok tuşlu fiyat olur; altında miktar ve Send. Send satış tarafında kırmızı, alış tarafında mavi.
- Üst bar: arama, temizle, 12 / – / – / CAL vade düğmeleri, "48 pair".
- Davranışlar (SS, @MO, POR, 1:n, CAL) eski client'taki gibi çalışır. Bugünkü satır sonu ⚙ kalkar, açılan satırın içine taşınır.

### B3. Trader: ⚙ Emir limitleri
Eski: `img/bugun/04_trader__emir_girisi_ve___emir_limitleri.jpg` · Yeni: `img/yeni/04_trader__emir_girisi_ve___emir_limitleri.png`

- Alanlar aynen kalır: Maks. vadeli alış, Maks. vadeli satış, MM TIF, Vazgeç / Kaydet.
- Pencere bugünkü gibi ekranın ortasında açılır; içerik ve davranış aynen kalır. Değişen tek şey dişlinin yeri: satır sonundan açılan emir satırının içine taşındı.

### B4. Ladder: yeni görünüm
Eski: `img/bugun/05_ladder.jpg` · Yeni: `img/yeni/05_ladder.png`

- Kolonlar aynı: Alışım, Alış, Fiyat, Satış, Satışım. Panel dar (~400px).
- Fiyat kolonu ortada açık gri (--px). En iyi alış/satış kademesi dolu --bc / --ac, diğer kademeler --be / --ae ve içinde büyüklük şeridi (miktar ÷ görünen en büyük miktar). Emir sayısı küçük ve soluk.
- Boş hücre --lne. İç piyasa: en iyi satışın altında 2px --inl çizgi. Market çizgisinin sağ üstü kırmızı, sol altı mavi.
- Çalışan emirler Alışım / Satışım kolonunda rozet (mavi alış, kırmızı satış). Fareyle gelinen satır mavi çerçeve alır, Alışım'da "+miktar" önizlemesi.
- Sağ tık: alış tarafında alış, satış tarafında satış emri seçili miktarla direkt gider (bugünkü davranış).
- Alt bar düğmeleri: Alışları iptal (mavi yazı), Tümünü iptal, Satışları iptal (kırmızı yazı), VWAP, Ortala.

### B5. Ana ekran ve diğer bütün ekranlar
Eski: `img/bugun/01_ana_ekran.jpg` · Yeni: `img/yeni/01_ana_ekran.png`

- Yerleşim, kolonlar, düğmeler ve dialoglar bugünküyle aynı; sadece A1–A4 uygulanır.
- Ekranların tek tek eski / yeni hali en sondaki ekte.

## Adım adım uygulama ve kabul kriterleri

| Adım | Ne | Yapılacak | Bitti sayılır |
|---|---|---|---|
| 1 | Renk değişkenleri | themes.css'i ekle; koddaki bütün sabit renkleri tokenlara çevir (renk tablosundaki "Ne için" kolonuna bak). Kök elemana tema sınıfı ver. | Tema sınıfı değişince bütün ekran değişiyor; bileşen kodunda sabit hex renk kalmadı. |
| 2 | Font | Roboto 400/500/600 yükle; rakam hücrelerine tabular-nums; boyutları A2'deki gibi ayarla. | Kolonlardaki rakamlar alt alta hizalı; 1, 7, 0, 8 net ayrılıyor. |
| 3 | Şekil ve ölçü | Köşe 2px, satır yükseklikleri, dialog gölgesi (A3). | Ekteki yeni resimlerle yan yana konunca ölçüler tutuyor. |
| 4 | Market View | B1: ilk kolon "EREGL 12" biçiminde kontrat adı. | F_EREGL1226 → EREGL 12; sıralama ve arama bu kolonla çalışıyor; diğer kolonlar ve hesaplar aynı. |
| 5 | Trader | B2 ve B3: eski Spread Client v2 düzeni, satırdan emir girişi, ⚙ Emir limitleri. | QB/QA/HB/HA doğru değerleri gösteriyor; Send seçilen tarafa ve fiyata emir gönderiyor; SS, @MO, POR, 1:n, CAL eski client'taki gibi çalışıyor. |
| 6 | Ladder | B4: yeni görünüm. | Renk kuralları tutuyor; çalışan emirler rozet olarak görünüyor; sağ tıkla emir gönderme bugünkü gibi çalışıyor. |
| 7 | Tema seçimi | Kullanıcı menüsüne "Tema" satırı; seçim kullanıcıya özel saklanır. | İlk açılışta TT Dark geliyor; çıkış-giriş sonrası seçilen tema korunuyor. |
| 8 | Son kontrol | Ekteki 18 ekranı uygulamayla yan yana karşılaştır. | Her ekran yeni resimle aynı; hiçbir fonksiyon kaybolmadı. |

## C. İkinci aşama: fonksiyon istekleri (görünüm bittikten sonra)

| No | Ekran | İstek |
|---|---|---|
| C1 | Market View | Spread formülünü değiştirme tuşu. |
| C2 | Market View | Vade tarihini ve gün sayısını elle değiştirme tuşu. |
| C3 | Market View, OMS, Positions | Kolon ekle / gizle. Positions'ta kolon genişletme / daraltma. |
| C4 | Ladder | "Formatla" (dar ve uzun, TradingView gibi), "Oto ortala" ve Onaysız'ın yanına "Boş kademeleri göster" düğmeleri. |
| C5 | Ladder | Trader tarafı sadeleşsin (detayı Eray verecek). |
| C6 | Positions › Sembol | Görünüm seçimi: vadeli + spot / sadece spot / sadece vadeli. |
| C7 | Index Arb | Bot ekranı daha anlaşılır; Botu düzenle'de binlik ayırıcı (1,234.50 biçiminde) ve font; Yeni bot formunda her kutunun üstüne gelince ne işe yaradığı yazsın. |
| C8 | Yüzen pencere | Pozisyonlarda numaranın yanında ticker da görünsün. |
| C9 | Pairs | Eski client gibi pair ekleme. |
| C10 | Trader | SS, @MO, POR, 1:n ayarları eski client'taki gibi kullanılabilsin. |

## D. Yazılımcının kodda kontrol edeceği konular

| No | Kim cevaplayacak | Soru |
|---|---|---|
| D1 | Yazılımcı | Ladder'da sol tık ne yapıyor? Emir sürükleyerek fiyat değiştirme var mı? |
| D2 | Yazılımcı | Positions'ta hücreye tıklayınca bir işlem oluyor mu, yoksa sadece seçim mi? |
| D3 | Yazılımcı | SS, @MO, POR, 1:n ve CAL'ın tam davranışı eski client kodundan alınacak. |

## Renk tablosu (hex)

| Token | Ne için | TT Klasik | TT Dark | Siyah | Beyaz | Gece | Yüksek kontrast |
|---|---|---|---|---|---|---|---|
| `--ws` | Çalışma alanı zemini (paneller arası) | #979797 | #2B2B2B | #0C0C0C | #E4E4E4 | #14181E | #000000 |
| `--pn` | Panel zemini | #D7D7D7 | #3A3A3A | #181818 | #FFFFFF | #1C2129 | #000000 |
| `--in` | Giriş kutusu zemini | #FFFFFF | #2B2B2B | #0C0C0C | #FFFFFF | #14181E | #000000 |
| `--tb` | Üst bar zemini | #B2B2B2 | #333333 | #141414 | #F2F2F2 | #191D24 | #000000 |
| `--tl` | Panel sekme şeridi zemini | #4B4B4B | #474747 | #242424 | #EDEDED | #262C36 | #111111 |
| `--tlt` | Pasif sekme yazısı | #D0D0D0 | #A8A8A8 | #9A9A9A | #5E5E5E | #8F9BAA | #E0E0E0 |
| `--tlta` | Aktif sekme yazısı | #FFFFFF | #F2F2F2 | #F2F2F2 | #1A1A1A | #E6EBF0 | #FFFFFF |
| `--hd` | Tablo başlığı ve alt bar zemini | #B2B2B2 | #303030 | #121212 | #E2E2E2 | #1A1F27 | #0C0C0C |
| `--hv` | Satır üzerine gelince / açık satır | #C9C9C9 | #474747 | #262626 | #EEF5FB | #26303C | #1E1E1E |
| `--sel` | Seçili satır | #9EC9EC | #2F4E66 | #12344A | #D6EAF8 | #1D3A52 | #002A44 |
| `--mn` | Menü zemini | #CECECE | #3C3C3C | #1E1E1E | #FFFFFF | #222833 | #000000 |
| `--dl` | Dialog zemini | #FFFFFF | #3C3C3C | #1E1E1E | #FFFFFF | #222833 | #000000 |
| `--b1` | İnce çizgi (satır arası) | #C3C3C3 | #323232 | #222222 | #E3E3E3 | #242B35 | #5A5A5A |
| `--b2` | Kutu ve düğme kenarı | #9A9A9A | #565656 | #3A3A3A | #C4C4C4 | #363F4C | #FFFFFF |
| `--b3` | Güçlü kenar (onay kutusu) | #6E6E6E | #707070 | #555555 | #9A9A9A | #4C5868 | #FFFFFF |
| `--t1` | Ana yazı | #111111 | #F2F2F2 | #F2F2F2 | #1A1A1A | #E6EBF0 | #FFFFFF |
| `--t2` | İkincil yazı | #2A2A2A | #D2D2D2 | #CFCFCF | #3A3A3A | #BEC7D2 | #FFFFFF |
| `--t3` | Soluk yazı (başlık, etiket) | #3F3F3F | #A8A8A8 | #9A9A9A | #5E5E5E | #8F9BAA | #E0E0E0 |
| `--t4` | Sıfır / pasif değer | #707070 | #7A7A7A | #666666 | #9A9A9A | #5F6B7A | #B0B0B0 |
| `--fc` | Vurgu: seçili düğme, odak çerçevesi (bugünkü mor yerine) | #2E89D4 | #2A93D6 | #2A93D6 | #0A85C8 | #2A93D6 | #FFD400 |
| `--onfc` | Vurgu üstündeki yazı | #FFFFFF | #FFFFFF | #FFFFFF | #FFFFFF | #FFFFFF | #000000 |
| `--bc` | Alış hücresi dolu (Bid, en iyi alış, QB/HB seçili, alış Send) | #308AD0 | #2A93D6 | #2A93D6 | #2A93D6 | #2A93D6 | #1E90FF |
| `--be` | Alış derinlik hücresi (ladder diğer kademeler) | #256DA1 | #2375AD | #1F69A0 | #2375AD | #205F91 | #0B5EA8 |
| `--bt` | Alış yazı rengi (dolgusuz) | #1F6FB8 | #6EC1F5 | #6EC1F5 | #1565A6 | #6EC1F5 | #5CB2FF |
| `--btc` | Alış dolgusu üstündeki yazı | #FFFFFF | #FFFFFF | #FFFFFF | #FFFFFF | #FFFFFF | #FFFFFF |
| `--ac` | Satış hücresi dolu (Ask, en iyi satış, QA/HA seçili, satış Send) | #C92F2F | #DA3738 | #DA3738 | #DA3738 | #DA3738 | #E0202A |
| `--ae` | Satış derinlik hücresi | #AA2325 | #B9262A | #A82226 | #C0292D | #A52428 | #A3141B |
| `--at` | Satış yazı rengi (dolgusuz) | #C02A2A | #FF8A8A | #FF8A8A | #B3282B | #FF8A8A | #FF6B7F |
| `--atc` | Satış dolgusu üstündeki yazı | #FFFFFF | #FFFFFF | #FFFFFF | #FFFFFF | #FFFFFF | #FFFFFF |
| `--px` | Ladder fiyat kolonu zemini | #C5C5C5 | #E7E7E7 | #D9D9D9 | #D6D6D6 | #DCE1E6 | #FFFFFF |
| `--pxt` | Ladder fiyat yazısı | #111111 | #3E3E3E | #2E2E2E | #333333 | #2A2F36 | #000000 |
| `--lnz` | Ladder boş hücre (açık temalar) | #E9E9E9 | #C9C9C9 | #C9C9C9 | #EFEFEF | #C9CED4 | #D9D9D9 |
| `--inl` | İç piyasa çizgisi (en iyi satışın altı) | #000000 | #000000 | #000000 | #000000 | #000000 | #FFD400 |
| `--ok` | Pozitif / bağlı / A.Yld yüksek | #2E8B1E | #8CCB5E | #8CCB5E | #2E8B1E | #7CC86A | #5CFF9D |
| `--inf` | Getiri (B.Yld, A.Yld) yazısı | #0B6E7C | #7FD3F0 | #7FD3F0 | #0B7A8A | #6CC6EA | #00E5FF |
| `--er` | Hata / Tümünü iptal kenarı | #C32C2B | #FF7B7B | #FF7B7B | #C62828 | #FF7B7B | #FF6B7F |
| `--wn` | Uyarı yazısı (DRY, değişiklik noktası) | #6E4C00 | #EFE765 | #EFE765 | #7A6000 | #EFE765 | #FFD400 |
| `--wnbg` | Uyarı rozeti zemini | #FFF0C2 | #4A4720 | #36340F | #FFF6C2 | #38361A | #2E2600 |
| `--wnbd` | Uyarı rozeti kenarı | #D6B04A | #8F8A2E | #7A7626 | #E0C24A | #7A7626 | #FFD400 |
| `--wk` | ADMIN rozeti yazısı | #FFFFFF | #D0D0D0 | #CFCFCF | #444444 | #C9D1DA | #FFFFFF |
| `--wkbg` | ADMIN rozeti zemini | #4B4B4B | #4A4A4A | #2A2A2A | #EDEDED | #2A323D | #222222 |
| `--wkbd` | ADMIN rozeti kenarı | #4B4B4B | #666666 | #444444 | #C4C4C4 | #3E4957 | #FFFFFF |
| `--fb` | Nötr rozet zemini (Faz 4/5) | #BDBDBD | #4A4A4A | #2A2A2A | #EDEDED | #2A323D | #222222 |
| `--fbt` | Nötr rozet yazısı | #2A2A2A | #D0D0D0 | #CFCFCF | #5E5E5E | #BEC7D2 | #FFFFFF |
| `--mk` | Market View işaretli hücre zemini | #BFE3A8 | #3E6B2A | #2E5420 | #D7EFC9 | #1F4A33 | #00573F |
| `--mkt` | İşaretli hücre yazısı | #111111 | #FFFFFF | #FFFFFF | #1A1A1A | #E6EBF0 | #FFFFFF |
| `--hg` | Turuncu: sadece bekleyen hedge | #E07A14 | #F28C28 | #F28C28 | #E07A14 | #F28C28 | #FF8C00 |
| `--plg` | Kâr çubuğu | #4CA03A | #3E8527 | #3E8527 | #4CA03A | #3E7A4A | #00A651 |

## Ek: bütün ekranlar

| No | Ekran | Eski | Yeni |
|---|---|---|---|
| 1 | Ana ekran | `img/bugun/01_ana_ekran.jpg` | `img/yeni/01_ana_ekran.png` |
| 2 | Market View | `img/bugun/02_market_view.jpg` | `img/yeni/02_market_view.png` |
| 3 | Trader | `img/bugun/03_trader.jpg` | `img/yeni/03_trader.png` |
| 4 | Trader: emir girişi ve ⚙ Emir limitleri | `img/bugun/04_trader__emir_girisi_ve___emir_limitleri.jpg` | `img/yeni/04_trader__emir_girisi_ve___emir_limitleri.png` |
| 5 | Ladder | `img/bugun/05_ladder.jpg` | `img/yeni/05_ladder.png` |
| 6 | OMS / Tickets, BIST Emirleri, Stop Emirleri | `img/bugun/06_oms___tickets__bist_emirleri__stop_emirl.jpg` | `img/yeni/06_oms___tickets__bist_emirleri__stop_emirl.png` |
| 7 | Positions | `img/bugun/07_positions.jpg` | `img/yeni/07_positions.png` |
| 8 | Account Summary | `img/bugun/08_account_summary.jpg` | `img/yeni/08_account_summary.png` |
| 9 | Index Arb: liste ve pozisyonlar | `img/bugun/09_index_arb__liste_ve_pozisyonlar.jpg` | `img/yeni/09_index_arb__liste_ve_pozisyonlar.png` |
| 10 | Index Arb: Gerçekleşmeler | `img/bugun/10_index_arb__gerceklesmeler.jpg` | `img/yeni/10_index_arb__gerceklesmeler.png` |
| 11 | Botu düzenle ve hesaplayıcı | `img/bugun/11_botu_duzenle_ve_hesaplayici.jpg` | `img/yeni/11_botu_duzenle_ve_hesaplayici.png` |
| 12 | Yeni bot formu | `img/bugun/12_yeni_bot_formu.jpg` | `img/yeni/12_yeni_bot_formu.png` |
| 13 | Üst bar menüleri | `img/bugun/13_ust_bar_menuleri.jpg` | `img/yeni/13_ust_bar_menuleri.png` |
| 14 | Dialoglar | `img/bugun/14_dialoglar.jpg` | `img/yeni/14_dialoglar.png` |
| 15 | Faz 4/5 panelleri | `img/bugun/15_faz_4_5_panelleri.jpg` | `img/yeni/15_faz_4_5_panelleri.png` |
| 16 | Pairs | `img/bugun/16_pairs.jpg` | `img/yeni/16_pairs.png` |
| 17 | Settle Dates | `img/bugun/17_settle_dates.jpg` | `img/yeni/17_settle_dates.png` |
| 18 | Index Stocks | `img/bugun/18_index_stocks.jpg` | `img/yeni/18_index_stocks.png` |
