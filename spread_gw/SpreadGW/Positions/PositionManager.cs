using SpreadGW.DB;
using SpreadGW.Geneks;
using SpreadGW.Geneks.Hisse;
using SpreadGW.Geneks.VIOP;
using System.Collections.Concurrent;
using System.Data.Entity.Core.Common.CommandTrees;

namespace SpreadGW.Positions
{
    public class PositionManager
    {
        class SymbolDayWavg
        {
            public DateTime Day { get; set; }
            //  public string Market { get; set; }
            public decimal Wavg { get; set; }
            public long Qty { get; set; }
        }

        class PairDaySpread
        {
            public DateTime Day { get; set; }
            public long Qty { get; set; }
            public decimal Spread { get; set; }
        }


        private object trade_lock = new object();
        private object pair_lock = new object();
        /*   private static PositionManager _instance;

           public static PositionManager Instance
           {
               get
               {
                   if (_instance == null)
                       _instance = new PositionManager();
                   return _instance;
               }
           }
   */
        private ConcurrentDictionary<long, PairPosition> _positions = new ConcurrentDictionary<long, PairPosition>();

        private readonly List<PairOpenPosition> pair_open_positions = new List<PairOpenPosition>();

        // Sembol katmani: hesabin sembol bazli gercek acik pozisyonu (symbolopenpositions tablosu).
        // PairID'den bagimsizdir; pair kirilimi Exch_execution.PairID uzerinden ayrica islenir.
        private readonly SymbolPositionBook symbol_book = new SymbolPositionBook();

        private readonly HashSet<long> processed_tickets = new HashSet<long>();

        // Pair bazinda bacak miktari/ortalamasi (ortalama spread icin). trade_lock altinda.
        private readonly Dictionary<long, PairLegs> pair_legs = new Dictionary<long, PairLegs>();

        public bool SymbolOpenPosChanged => symbol_book.Changed;

        public long AccountID { get; private set; }

        public void Init(long account_id)
        {
            AccountID = account_id;

            try
            {
                _positions.Clear();
                var _pos_list = SpreadDB.Instance.GetPositions(AccountID);

                if (_pos_list != null)
                {
                    foreach (var pos in _pos_list)
                    {
                      //  AppLogger.Instance.Log("INFO", $"Position: {pos.PairID}, Account: {pos.AccountID}, F.Qty: {pos.Future_Quantity}, S.Qty: {pos.Spot_Quantity}");
                        _positions.TryAdd(pos.PairID, pos);
                    }
                }
                symbol_book.Load(AccountID);

                lock (trade_lock)
                    RebuildPairLegs();

                AppLogger.Instance.Log("INFO", "Positions initialized..");
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", "Error On Initializing Positions: " + ex.Message);
            }
        }

        public PairPosition GetPairPosition(long pair_id)
        {
            if (_positions.TryGetValue(pair_id, out var pos))
            {
             //   AppLogger.Instance.Log("INFO", $"Pair Position Found: {pair_id}, Account: {pos.AccountID}, F.Qty: {pos.Future_Quantity}, S.Qty: {pos.Spot_Quantity}");
                return pos;
            }
            else
            {
                AppLogger.Instance.Log("WARNING", $"Pair Position Not Found: {pair_id}, Creating New Position");
                var p = new PairPosition() { PairID = pair_id, AccountID = AccountID };
                _positions.TryAdd(pair_id, p);
                return p;
            }
        }

        public List<PairPosition> GetAllPairPositions()
        {
            return _positions.Values.ToList();
        }

        public List<SymbolPosSum> GetSymbolPositionSummary()
        {
            return symbol_book.GetSnapshot();
        }

        // Son cagridan bu yana degisen sembol satirlari. Tamamen kapanan semboller
        // OpenQty = 0 ile bildirilir.
        public List<SymbolPosSum> GetSymbolPositionSummaryDiff()
        {
            return symbol_book.GetChanges();
        }


        public void AddTrade(BIST_Execution trade)
        {
            lock (trade_lock)
            {
                string symbol = SymbolPositionBook.NormalizeSymbol(trade.Symbol);

                // Defterin piyasasi sembolden bulunur; trade.Market token harfidir ve yalnizca pair
                // katmaninda bacak ayrimi icin kullanilir.
                string market = SymbolStore.Instance.GetLedgerMarket(symbol);

                // Kontrat buyuklugu gerceklesmeden gelir; yoksa piyasaya gore varsayilana duseriz.
                long contract_size = trade.ContractSize > 0
                    ? trade.ContractSize
                    : (market == "V" ? 100 : 1);

                // Tek netlestirme: (Market, Symbol) bazinda FIFO. Kapanan lot parcalari geri doner.
                var closes = symbol_book.ApplyFill(market, symbol, trade.Side, (long)trade.Qty,
                    trade.Price, trade.TimeStamp, contract_size);

                foreach (var c in closes)
                {
                    SpreadDB.Instance.InsertSymbolClosedPos(new SymbolClosedPosition()
                    {
                        Symbol = c.Symbol,
                        Market = c.Market,
                        Side = c.OpenSide,
                        Qty = c.Qty,
                        AccountID = AccountID,
                        // Kapatan gerceklesmenin pair'i. Kapanan lot birden fazla pair'den beslenmis
                        // olabilecegi icin bu yalnizca bilgi amaclidir, netlestirmeyi etkilemez.
                        PairID = trade.PairID,
                        OpeningPrice = (double)c.OpeningPrice,
                        ClosingPrice = (double)c.ClosingPrice,
                        OpeningTime = c.OpeningTime,
                        ClosingTime = c.ClosingTime,
                        PL = c.RealizedPL(),
                    });
                }

                UpdatePairPositionFromTrade(trade);
            }
        }

        private void UpdatePairPositionFromTrade(BIST_Execution trade)
        {
            if (trade.PairID <= 0)
                return;

            var pair_def = PairStore.GetPairDef(trade.PairID);
            if (pair_def == null)
                return;

            bool isFuture;
            if (pair_def.PairType == 0)
                isFuture = trade.Market == "V";
            else if (pair_def.PairType == 1) //FRA
                isFuture = trade.Market == "F";
            else
                return;

            var pair_pos = GetPairPosition(trade.PairID);
            pair_pos.UpdatePosition(isFuture, trade.Side, trade.Qty);
            GetLegs(trade.PairID).Apply(trade.Market, trade.Side, trade.Qty, trade.Price);
        }

        private PairLegs GetLegs(long pair_id)
        {
            if (!pair_legs.TryGetValue(pair_id, out var legs))
            {
                legs = new PairLegs();
                pair_legs[pair_id] = legs;
            }
            return legs;
        }

        // Bacak ortalamalarini pair'e bagli tum gerceklesmelerden yeniden kurar ve her pozisyonun
        // ortalama spread'ini hesaplar. Gerceklesme gecmisi pozisyonla tutmayan pair'lerde DB'deki
        // deger korunur. trade_lock altinda cagrilir.
        private void RebuildPairLegs()
        {
            pair_legs.Clear();
            var rows = SpreadDB.Instance.GetPairExecutions(AccountID);
            if (rows == null)
            {
                // Gecmis okunamadi: hicbir pair'e guvenilmez, DB degerleri korunur.
                foreach (var pos in _positions.Values)
                    GetLegs(pos.PairID).Trusted = false;
                return;
            }

            foreach (var r in rows)
                GetLegs(r.PairId).Apply(r.Market, r.Side, r.Qty, r.Price);

            foreach (var pos in _positions.Values)
            {
                var legs = GetLegs(pos.PairID);
                legs.Trusted = legs.Matches(pos);
                if (!legs.Trusted)
                {
                    AppLogger.Instance.Log("WARNING",
                        $"Pair {pos.PairID}: gerceklesme gecmisi pozisyonla tutmuyor (vadeli {legs.Future.Qty}/{pos.Future_Quantity}, " +
                        $"spot {legs.Spot.Qty}/{pos.Spot_Quantity}); ortalama spread DB'deki degerinde ({pos.AvgSpread}) birakildi.");
                    continue;
                }
                double before = pos.AvgSpread;
                ApplyAvgSpread(pos, legs);
                if (pos.AvgSpread != before)
                    SpreadDB.Instance.SavePairPosition(pos);
            }
        }

        // Pozisyon kapandiysa bacaklari sifirlar; aksi halde guvenilir pair'de ortalama spread'i yazar.
        private static void ApplyAvgSpread(PairPosition pos, PairLegs legs)
        {
            if (pos.Future_Quantity == 0 && pos.Spot_Quantity == 0)
            {
                legs.Reset();
                pos.AvgSpread = 0;
                return;
            }
            if (!legs.Trusted)
                return;
            if (legs.AvgSpread() is double spread)
                pos.AvgSpread = Math.Round(spread, 4);
        }

        /// <summary>
        /// Elle bağlanan gerçekleşmeleri (DB'de pairid'si yazılmış) pair pozisyonuna işler. Sembol
        /// defterine dokunmaz: işlem oraya zaten yansımıştır.
        /// </summary>
        public PairPosition ApplyAssignedExecutions(long pair_id, IReadOnlyList<PairExecutionRow> rows)
        {
            lock (trade_lock)
            {
                var pos = GetPairPosition(pair_id);
                var legs = GetLegs(pair_id);
                foreach (var r in rows)
                {
                    pos.UpdatePosition(PairLegs.IsFutureMarket(r.Market), r.Side, r.Qty);
                    legs.Apply(r.Market, r.Side, r.Qty, r.Price);
                }
                // Eksik bacak tamamlaninca gecmis pozisyonla tutabilir
                if (!legs.Trusted && legs.Matches(pos))
                    legs.Trusted = true;
                ApplyAvgSpread(pos, legs);
                SpreadDB.Instance.SavePairPosition(pos);
                return pos;
            }
        }

        // Sabah yuklenen fon_rapor/portfoy_kalemi verisinden SEMBOL defterini sifirdan kurar,
        // ardindan gunun gerceklesen islemlerini (spot: HESAPGUNLUKISLEM, viop: VIOP_GER) uzerine ekler.
        // Rapor gayrinakdi teminata verilmis kalemleri de icerdigi icin gercek baslangic pozisyonunu
        // temsil eder; API'den gelen HESAPPORTFOYG ise bunlari gostermediginden tek basina yeterli degildir.
        //
        // Raporda pair kirilimi yoktur; defter zaten PairID tutmadigi icin bu bir kayip degildir.
        //
        // Rapor ya da gunun islemleri alinamazsa defter eksik kurulacagi icin hicbir sey degistirilmez.
        // Donus: basariliysa null, degilse kullaniciya gosterilecek hata.
        public string? RebuildSymbolOpenPositionsFromReport(string fonKodu, GeneksWebHisseV304 spotWeb, GeneksWebVIOP viopWeb)
        {
            lock (trade_lock)
            {
                var kalemler = SpreadDB.Instance.GetLatestPortfoyKalemleri(fonKodu);
                if (kalemler == null)
                    return RebuildFailed($"{fonKodu} raporu okunamadı.");
                if (kalemler.Count == 0)
                    return RebuildFailed($"{fonKodu} için yüklenmiş rapor yok.");

                var new_lots = new List<SymbolOpenPosition>();

                foreach (var k in kalemler)
                {
                    string market;
                    if (k.Tip == "HisseSenedi")
                        market = "S";
                    else if (k.Tip == "VadeliKontrat")
                        market = "V";
                    else
                        continue;

                    new_lots.Add(BuildSymbolLotFromReport(k, market));
                }

                string? error = ApplyTodaysSpotOrders(new_lots, spotWeb) ?? ApplyTodaysViopTrades(new_lots, viopWeb);
                if (error != null)
                    return RebuildFailed(error);

                if (!symbol_book.Rebuild(new_lots))
                    return RebuildFailed("Yeni defter veritabanına yazılamadı.");
                return null;
            }
        }

        private static string RebuildFailed(string reason)
        {
            AppLogger.Instance.Log("ERROR", $"RebuildSymbolOpenPositionsFromReport: {reason}");
            return $"Pozisyonlar değiştirilmedi: {reason}";
        }

        // Donus: basariliysa null, degilse hata.
        private string? ApplyTodaysSpotOrders(List<SymbolOpenPosition> lots, GeneksWebHisseV304 spotWeb)
        {
            if (spotWeb == null)
                return "Aracı kurum spot bağlantısı tanımlı değil.";

            List<Order> orders;
            try
            {
                orders = spotWeb.GetOrders();
            }
            catch (Exception ex)
            {
                return $"Günün spot işlemleri alınamadı: {ex.Message}";
            }

            foreach (var ord in orders)
            {
                // CumQty = Miktar - Kalan. Iptal/red durumunda Kalan miktara esitlendigi icin 0 cikar;
                // duzeltilen emirlerde eski kayit kendi gerceklesmesini tasir, yeni kayit kalani tasir.
                long qty = (long)ord.CumQty;
                if (qty <= 0)
                    continue;

                string side = ord.Side == OrderSide.Buy ? "B" : ord.Side == OrderSide.Sell ? "S" : null;
                if (side == null)
                    continue;

                decimal price = ord.AvgPx != 0 ? ord.AvgPx : ord.Price;

                SymbolPositionBook.ApplyFillOffline(lots, AccountID, "S", ord.Symbol, side, qty, price, ord.OrderTime, 1);
            }
            return null;
        }

        // Donus: basariliysa null, degilse hata.
        private string? ApplyTodaysViopTrades(List<SymbolOpenPosition> lots, GeneksWebVIOP viopWeb)
        {
            if (viopWeb == null)
                return "Aracı kurum VİOP bağlantısı tanımlı değil.";

            List<Trade> trades;
            try
            {
                trades = viopWeb.GetTrades();
            }
            catch (Exception ex)
            {
                return $"Günün VİOP işlemleri alınamadı: {ex.Message}";
            }

            foreach (var trd in trades)
            {
                long qty = (long)trd.Qty;
                if (qty <= 0)
                    continue;

                string side = trd.Side == OrderSide.Buy ? "B" : trd.Side == OrderSide.Sell ? "S" : null;
                if (side == null)
                    continue;

                var sym = SymbolStore.Instance.GetSymbolByCode(trd.Symbol);
                long contract_size = sym?.ContractSize ?? 100;

                SymbolPositionBook.ApplyFillOffline(lots, AccountID, "V", trd.Symbol, side, qty, trd.Price, trd.TradeTime, contract_size);
            }
            return null;
        }

        private SymbolOpenPosition BuildSymbolLotFromReport(PortfoyKalemi k, string market)
        {
            long qty = (long)Math.Round(Math.Abs(k.NominalDeger));
            string side = k.NominalDeger < 0 ? "S" : "B";
            DateTime opening_time = ParseSatinAlisTarihi(k.SatinAlisTarihi) ?? k.RaporTarihi;

            long contract_size = 1;
            if (market == "V" || market == "F")
            {
                var sym = SymbolStore.Instance.GetSymbolByCode(k.Sembol);
                contract_size = sym?.ContractSize ?? 100;
            }

            return new SymbolOpenPosition()
            {
                PosID = Guid.NewGuid().ToString(),
                Symbol = SymbolPositionBook.NormalizeSymbol(k.Sembol),
                Market = market,
                AccountID = AccountID,
                OpeningTime = opening_time,
                OpeningPrice = k.BirimAlisFiyati,
                Side = side,
                Qty = qty,
                OpenQuantity = qty,
                ContractSize = contract_size,
            };
        }

        private static DateTime? ParseSatinAlisTarihi(string raw)
        {
            if (string.IsNullOrWhiteSpace(raw))
                return null;
            if (DateTime.TryParseExact(raw, "dd/MM/yy", System.Globalization.CultureInfo.InvariantCulture, System.Globalization.DateTimeStyles.None, out var dt))
                return dt;
            return null;
        }

        // Gerceklesme akisindan sonra cagrilir: pair'in ortalama spread'ini bacak ortalamalarindan
        // (vadeli ort. - spot ort.) x 100 olarak gunceller ve pozisyonu kaydeder.
        public void CalcPairAvgSpread(PairPosition pair_pos)
        {
            lock (trade_lock)
                ApplyAvgSpread(pair_pos, GetLegs(pair_pos.PairID));
            SpreadDB.Instance.SavePairPosition(pair_pos);
        }
    }
}
