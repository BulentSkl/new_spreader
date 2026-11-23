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

                  foreach (var pos in _positions.Values)
                  {
                      CalcPairAvgSpread(pos);
                  }  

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
                // Kontrat buyuklugu gerceklesmeden gelir; yoksa piyasaya gore varsayilana duseriz.
                long contract_size = trade.ContractSize > 0
                    ? trade.ContractSize
                    : (trade.Market == "V" ? 100 : 1);

                string symbol = SymbolPositionBook.NormalizeSymbol(trade.Symbol);

                // Tek netlestirme: (Market, Symbol) bazinda FIFO. Kapanan lot parcalari geri doner.
                var closes = symbol_book.ApplyFill(trade.Market, symbol, trade.Side, (long)trade.Qty,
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
        }

        // Sabah yuklenen fon_rapor/portfoy_kalemi verisinden SEMBOL defterini sifirdan kurar,
        // ardindan gunun gerceklesen islemlerini (spot: HESAPGUNLUKISLEM, viop: VIOP_GER) uzerine ekler.
        // Rapor gayrinakdi teminata verilmis kalemleri de icerdigi icin gercek baslangic pozisyonunu
        // temsil eder; API'den gelen HESAPPORTFOYG ise bunlari gostermediginden tek basina yeterli degildir.
        //
        // Raporda pair kirilimi yoktur; defter zaten PairID tutmadigi icin bu bir kayip degildir.
        public void RebuildSymbolOpenPositionsFromReport(string fonKodu, GeneksWebHisseV304 spotWeb, GeneksWebVIOP viopWeb)
        {
            lock (trade_lock)
            {
                var kalemler = SpreadDB.Instance.GetLatestPortfoyKalemleri(fonKodu);
                if (kalemler == null)
                {
                    AppLogger.Instance.Log("ERROR", $"RebuildSymbolOpenPositionsFromReport: Could not load report for {fonKodu}");
                    return;
                }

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

                ApplyTodaysSpotOrders(new_lots, spotWeb);
                ApplyTodaysViopTrades(new_lots, viopWeb);

                if (!symbol_book.Rebuild(new_lots))
                    AppLogger.Instance.Log("ERROR", "RebuildSymbolOpenPositionsFromReport: symbol book could not be persisted");
            }
        }

        private void ApplyTodaysSpotOrders(List<SymbolOpenPosition> lots, GeneksWebHisseV304 spotWeb)
        {
            if (spotWeb == null)
                return;

            List<Order> orders;
            try
            {
                orders = spotWeb.GetOrders();
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"ApplyTodaysSpotOrders: {ex.Message}");
                return;
            }

            if (orders == null)
                return;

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
        }

        private void ApplyTodaysViopTrades(List<SymbolOpenPosition> lots, GeneksWebVIOP viopWeb)
        {
            if (viopWeb == null)
                return;

            List<Trade> trades;
            try
            {
                trades = viopWeb.GetTrades();
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"ApplyTodaysViopTrades: {ex.Message}");
                return;
            }

            if (trades == null)
                return;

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

        // Ortalama spread otomatik hesaplanmiyor.
        //
        // Onceki hesap, sembol lotlarini PairID'ye gore filtreleyip spot/vadeli bacaklari ayni
        // takvim gunune denk gelmeleri sartiyla eslestiriyordu. Sembol defteri artik PairID
        // tutmadigi icin bu kaynak yok; ustelik gun eslestirmesi bacaklari farkli gunlerde acilan
        // pozisyonlari zaten hesaba katmiyordu.
        //
        // PairPosition.AvgSpread simdilik DB'deki degerini korur ve gerektiginde elle duzeltilir.
        // Bu metot yalnizca islem akisiyla guncellenen bacak miktarlarini kalici hale getirir.
        public void CalcPairAvgSpread(PairPosition pair_pos)
        {
            SpreadDB.Instance.SavePairPosition(pair_pos);
        }
    }
}
