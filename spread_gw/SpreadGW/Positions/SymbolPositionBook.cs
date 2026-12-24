using SpreadGW.DB;

namespace SpreadGW.Positions
{
    // Hesabin sembol bazli acik pozisyon defteri.
    //
    // Pair katmanindan tamamen bagimsizdir: netlestirme anahtari sadece (Market, Symbol)'dur,
    // PairID hesaba katilmaz. Boylece iki farkli pair ayni sembolde ters bacak tasiyorsa
    // defter kurumdaki gercek net pozisyonu gosterir.
    //
    // Netlestirme FIFO'dur: en eski lot once kapanir. Tamamen kapanan lot hem bellekten
    // hem de DB'den silinir, dolayisiyla defterde yalnizca gercekten acik lotlar durur.
    //
    // Hesaptaki tek acik pozisyon defteridir (symbolopenpositions tablosu). Gerceklesen K/Z
    // kayitlari da bu defterin FIFO kapanislarindan uretilir.
    public class SymbolPositionBook
    {
        private readonly object _lock = new object();

        // key: Market + "|" + Symbol
        private readonly Dictionary<string, List<SymbolOpenPosition>> _lots = new Dictionary<string, List<SymbolOpenPosition>>();

        private List<SymbolPosSum> _prev_snapshot = new List<SymbolPosSum>();

        public long AccountID { get; private set; }

        // Son snapshot/diff aliminden bu yana defterde degisiklik oldu mu.
        public bool Changed { get; private set; }

        // Spot sembolleri ".E" ekiyle de gelebiliyor; defterin her yerinde ayni yazim kullanilsin diye
        // tek noktada sadelestiriyoruz. Aksi halde ayni sembol iki ayri satir olarak birikir.
        public static string NormalizeSymbol(string symbol)
        {
            if (string.IsNullOrEmpty(symbol))
                return "";
            if (symbol.EndsWith(".E"))
                return symbol.Substring(0, symbol.Length - 2);
            return symbol;
        }

        private static string Key(string market, string symbol) => market + "|" + symbol;

        public void Load(long account_id)
        {
            lock (_lock)
            {
                AccountID = account_id;
                _lots.Clear();
                _prev_snapshot.Clear();

                var stored = SpreadDB.Instance.GetSymOpenPositions(account_id);
                if (stored != null)
                {
                    foreach (var lot in stored)
                    {
                        if (lot.OpenQuantity <= 0)
                            continue;
                        // Eski kayitlar token harfiyle (F/N/T/L/R) yazilmis olabilir.
                        lot.Market = SymbolStore.Instance.GetLedgerMarket(lot.Symbol);
                        GetOrCreateList(lot.Market, lot.Symbol).Add(lot);
                    }

                    foreach (var list in _lots.Values)
                        if (list.Any(l => l.Side != list[0].Side))
                            AppLogger.Instance.Log("WARNING",
                                $"Sembol defterinde ayni sembolde iki yonlu lot var: {list[0].Symbol}, hesap {account_id}. " +
                                "Kurumdan guncelleyin.");
                }

                Changed = true;
            }
        }

        private List<SymbolOpenPosition> GetOrCreateList(string market, string symbol)
        {
            string key = Key(market, symbol);
            if (!_lots.TryGetValue(key, out var list))
            {
                list = new List<SymbolOpenPosition>();
                _lots[key] = list;
            }
            return list;
        }

        // Canli gerceklesme. Defteri gunceller, degisen lotlari DB'ye yazar ve bu gerceklesmenin
        // kapattigi lot parcalarini doner; gerceklesen K/Z cagiran tarafta bu listeden uretilir.
        public List<SymbolFillClose> ApplyFill(string market, string symbol, string side, long qty,
            decimal price, DateTime time, long contract_size)
        {
            if (qty <= 0 || string.IsNullOrEmpty(side))
                return new List<SymbolFillClose>();

            symbol = NormalizeSymbol(symbol);

            lock (_lock)
            {
                var list = GetOrCreateList(market, symbol);
                var result = Net(list, AccountID, market, symbol, side, qty, price, time, contract_size);

                foreach (var lot in result.Reduced)
                    SpreadDB.Instance.UpdateSymbolOpenPos(lot);
                foreach (var pos_id in result.Closed)
                    SpreadDB.Instance.DeleteSymbolOpenPos(pos_id);
                if (result.Opened != null)
                    SpreadDB.Instance.InsertSymbolOpenPos(result.Opened);

                if (list.Count == 0)
                    _lots.Remove(Key(market, symbol));

                Changed = true;
                return result.Closes;
            }
        }

        // Rapor + gunun islemlerinden kurulan defteri komple degistirir.
        public bool Rebuild(List<SymbolOpenPosition> lots)
        {
            lock (_lock)
            {
                var kept = lots.Where(l => l.OpenQuantity > 0).ToList();

                if (!SpreadDB.Instance.ReplaceSymbolOpenPositions(AccountID, kept))
                    return false;

                _lots.Clear();
                foreach (var lot in kept)
                    GetOrCreateList(lot.Market, lot.Symbol).Add(lot);

                Changed = true;
                return true;
            }
        }

        // Rebuild icin: bellekteki bir lot listesine, DB'ye dokunmadan gerceklesme uygular.
        public static void ApplyFillOffline(List<SymbolOpenPosition> lots, long account_id, string market, string symbol,
            string side, long qty, decimal price, DateTime time, long contract_size)
        {
            if (qty <= 0 || string.IsNullOrEmpty(side))
                return;

            symbol = NormalizeSymbol(symbol);

            // Offline yolda lotlar tek bir duz listede tutuluyor; netlestirmeyi ayni
            // (Market, Symbol) anahtarina indirgeyip sonucu geri yaziyoruz.
            var scoped = lots.Where(l => l.Market == market && l.Symbol == symbol).ToList();
            var result = Net(scoped, account_id, market, symbol, side, qty, price, time, contract_size);

            lots.RemoveAll(l => result.Closed.Contains(l.PosID));
            if (result.Opened != null)
                lots.Add(result.Opened);
        }

        private class NetResult
        {
            public List<SymbolOpenPosition> Reduced { get; } = new List<SymbolOpenPosition>();
            public HashSet<string> Closed { get; } = new HashSet<string>();
            public List<SymbolFillClose> Closes { get; } = new List<SymbolFillClose>();
            public SymbolOpenPosition? Opened { get; set; }
        }

        // FIFO netlestirme. lots yalnizca tek bir (Market, Symbol) cifti icermelidir.
        private static NetResult Net(List<SymbolOpenPosition> lots, long account_id, string market, string symbol,
            string side, long qty, decimal price, DateTime time, long contract_size)
        {
            var result = new NetResult();
            string cross_side = side == "B" ? "S" : "B";
            long leaves_qty = qty;

            // OrderBy kararli oldugu icin ayni saniyeye dusen lotlar eklenme sirasini korur.
            var cross_lots = lots
                .Where(l => l.Side == cross_side && l.OpenQuantity > 0)
                .OrderBy(l => l.OpeningTime)
                .ToList();

            foreach (var lot in cross_lots)
            {
                if (leaves_qty <= 0)
                    break;

                long close_qty = Math.Min(leaves_qty, lot.OpenQuantity);
                lot.OpenQuantity -= close_qty;
                leaves_qty -= close_qty;

                result.Closes.Add(new SymbolFillClose()
                {
                    Market = market,
                    Symbol = symbol,
                    OpenSide = cross_side,
                    Qty = close_qty,
                    OpeningTime = lot.OpeningTime,
                    OpeningPrice = lot.OpeningPrice,
                    ClosingTime = time,
                    ClosingPrice = price,
                    ContractSize = lot.ContractSize > 0 ? lot.ContractSize : contract_size,
                });

                if (lot.OpenQuantity == 0)
                    result.Closed.Add(lot.PosID);
                else
                    result.Reduced.Add(lot);
            }

            lots.RemoveAll(l => l.OpenQuantity <= 0);

            if (leaves_qty > 0)
            {
                var opened = new SymbolOpenPosition()
                {
                    PosID = Guid.NewGuid().ToString(),
                    AccountID = account_id,
                    Market = market,
                    Symbol = symbol,
                    Side = side,
                    OpeningTime = time,
                    OpeningPrice = price,
                    Qty = leaves_qty,
                    OpenQuantity = leaves_qty,
                    ContractSize = contract_size > 0 ? contract_size : 1,
                };
                lots.Add(opened);
                result.Opened = opened;
            }

            return result;
        }

        // Defterin o anki tam goruntusu. Netlestirme (Market, Symbol) bazinda yapildigi icin
        // her sembol icin tek satir (tek yon) doner.
        //
        // Salt okunurdur: diff durumunu ilerletmez. Aksi halde bir taraftan alinan tam snapshot
        // (ornegin bridge yeniden baglandiginda) diger tarafa gidecek degisiklikleri yutardi.
        public List<SymbolPosSum> GetSnapshot()
        {
            lock (_lock)
            {
                return CloneAll(BuildSnapshot());
            }
        }

        // Son cagridan bu yana degisen satirlar. Tamamen kapanan semboller icin
        // OpenQty = 0 satiri uretilir; aksi halde client'ta eski pozisyon asili kalir.
        public List<SymbolPosSum> GetChanges()
        {
            lock (_lock)
            {
                var snapshot = BuildSnapshot();
                var changes = new List<SymbolPosSum>();

                foreach (var item in snapshot)
                {
                    var prev = _prev_snapshot.FirstOrDefault(p => p.Market == item.Market && p.Symbol == item.Symbol);
                    if (prev == null || prev.Side != item.Side || prev.OpenQty != item.OpenQty || prev.AvgPrice != item.AvgPrice)
                        changes.Add(item);
                }

                foreach (var prev in _prev_snapshot)
                {
                    if (!snapshot.Any(s => s.Market == prev.Market && s.Symbol == prev.Symbol))
                    {
                        changes.Add(new SymbolPosSum()
                        {
                            AccountID = AccountID,
                            Symbol = prev.Symbol,
                            Market = prev.Market,
                            Side = prev.Side,
                            OpenQty = 0,
                            AvgPrice = 0,
                        });
                    }
                }

                _prev_snapshot = snapshot;
                Changed = false;
                return CloneAll(changes);
            }
        }

        private List<SymbolPosSum> BuildSnapshot()
        {
            var snapshot = new List<SymbolPosSum>();

            foreach (var list in _lots.Values)
            {
                var open_lots = list.Where(l => l.OpenQuantity > 0).ToList();
                if (open_lots.Count == 0)
                    continue;

                long total_qty = open_lots.Sum(l => l.OpenQuantity);

                snapshot.Add(new SymbolPosSum()
                {
                    AccountID = AccountID,
                    Symbol = open_lots[0].Symbol,
                    Market = open_lots[0].Market,
                    Side = open_lots[0].Side,
                    OpenQty = total_qty,
                    AvgPrice = open_lots.Sum(l => l.OpeningPrice * l.OpenQuantity) / total_qty,
                });
            }

            return snapshot;
        }

        // Cagiran taraf listeyi tutup sonraki diff ile karsilastirmayi bozmasin diye kopya veriyoruz.
        private static List<SymbolPosSum> CloneAll(List<SymbolPosSum> src)
        {
            return src.Select(s => new SymbolPosSum()
            {
                AccountID = s.AccountID,
                Symbol = s.Symbol,
                Market = s.Market,
                Side = s.Side,
                OpenQty = s.OpenQty,
                AvgPrice = s.AvgPrice,
            }).ToList();
        }
    }
}
