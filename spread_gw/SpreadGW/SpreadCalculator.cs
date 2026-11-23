
using System;
using System.Collections.Concurrent;

using System.Diagnostics;
using System.Net.Sockets;
using System.Security.Cryptography;
using System.Security.Policy;
using SpreadGW.DB;
using SpreadGW.SPAN;

namespace SpreadGW
{
    public class SpreadCalculator
    {
        private static readonly Lazy<SpreadCalculator> lazy = new Lazy<SpreadCalculator>(() => new SpreadCalculator());
        public static SpreadCalculator Instance => lazy.Value;
        public event EventHandler<SpreadPair> OnSpreadCalculated;


        // Yeniden yüklemede değiştirilmez; yeni koleksiyonlar kurulup referans atomik olarak değiştirilir
        // (fiyat thread'i Calculate içinde eski kopyayı güvenle okumaya devam edebilir).
        private volatile Dictionary<long, List<SpreadPair>> book_pairs = new Dictionary<long, List<SpreadPair>>();
        private volatile List<SpreadPair> pairs = new List<SpreadPair>();
        private readonly object set_lock = new object();

        public List<SpreadPair> Pairs
        {
            get { return pairs.ToList(); }
        }

        /// <summary>
        /// Aktif pair listesini verilen tanımlarla eşitler: yeni pair'ler eklenir, listede olmayanlar
        /// (silinmiş/vadesi geçmiş) çıkarılır, mevcutlar korunur (son fiyatlarıyla birlikte).
        /// </summary>
        public List<SpreadPair> SetPairs(List<PairDef> pair_list)
        {
            lock (set_lock)
            {
                var changed_pairs = new List<SpreadPair>();

                var settle_dates = SpreadDB.Instance.GetSettleDates();
                if (settle_dates == null)
                    settle_dates = new List<SettleDate>();

                var old_by_id = new Dictionary<long, SpreadPair>();
                foreach (var p in pairs) old_by_id[p.PairID] = p;

                var new_pairs = new List<SpreadPair>();
                var new_book_pairs = new Dictionary<long, List<SpreadPair>>();

                foreach (var pdef in pair_list)
                {
                    if (pdef.Deleted != 0 || pdef.FutureExpireDate < DateTime.Now.Date)
                        continue;

                    var spot_sym = SymbolStore.Instance.GetSymbolByOrderBookID(pdef.SpotOBookID);
                    var fut_sym = SymbolStore.Instance.GetSymbolByOrderBookID(pdef.FutureOBookID);
                    if (fut_sym == null || spot_sym == null)
                    {
                        AppLogger.Instance.Log("WARNING", $"Pair not added, symbol not found: {pdef.SpotSymbol} / {pdef.FutureSymbol}");
                        continue;
                    }

                    var settle_date = settle_dates.FirstOrDefault(s => s.expire_date.Date == fut_sym.ExpireDate.Date)?.settle_date ?? fut_sym.ExpireDate.Date;
                    var days_to_expire = (int)settle_date.Subtract(DateTime.Now.Date).TotalDays;

                    SpreadPair pair_f;
                    if (old_by_id.TryGetValue(pdef.PairID, out var existing)
                        && existing.SpotSymbol == spot_sym && existing.FutureSymbol == fut_sym)
                    {
                        pair_f = existing;
                        if (existing.DaysToExpire != days_to_expire)
                        {
                            existing.DaysToExpire = days_to_expire;
                            changed_pairs.Add(existing);
                        }
                    }
                    else
                    {
                        pair_f = new SpreadPair(pdef.PairID, spot_sym, fut_sym, days_to_expire);
                        pair_f.PairType = pdef.PairType;
                        changed_pairs.Add(pair_f);
                    }

                    new_pairs.Add(pair_f);
                    foreach (var ob in new[] { spot_sym.OrderBookID, fut_sym.OrderBookID })
                    {
                        if (!new_book_pairs.TryGetValue(ob, out var list))
                            new_book_pairs[ob] = list = new List<SpreadPair>();
                        if (!list.Contains(pair_f)) list.Add(pair_f);
                    }
                }

                pairs = new_pairs;
                book_pairs = new_book_pairs;
                return changed_pairs;
            }
        }

        private void CalculatePair(SpreadPair pair, bool IsInitializing = false)
        {
            lock (pair.calc_lock)
            {
                try
                {
                    decimal viop_bid = pair.FutureSymbol.Bid;
                    decimal viop_ask = pair.FutureSymbol.Ask;

                    decimal spot_bid = pair.SpotSymbol.Bid;
                    decimal spot_ask = pair.SpotSymbol.Ask;

                    if (IsInitializing) return;

                    pair.SpotBid = spot_bid;
                    pair.SpotAsk = spot_ask;
                    pair.FutureBid = viop_bid;
                    pair.FutureAsk = viop_ask;

                    if (spot_bid <= 0 || spot_ask <= 0 || viop_bid <= 0 || viop_ask <= 0)
                    {
                        pair.BidSpread_MM = 0;
                        pair.AskSpread_MM = 0;
                        pair.BidSpread_LM = 0;
                        pair.AskSpread_LM = 0;
                        pair.BidYield_LM = 0;
                        pair.AskYield_LM = 0;
                        pair.BidYield_MM = 0;
                        pair.AskYield_MM = 0;
                        OnSpreadCalculated?.Invoke(this, pair);
                        return;
                    }

                    /*     bool price_changed = viop_ask != pair.FutureAsk || viop_bid != pair.FutureBid
                             || spot_bid != pair.SpotBid || spot_ask != pair.SpotAsk;*/



                    /*  if (!price_changed)
                          return;*/



                    if (viop_ask > 0 && viop_bid > 0 && spot_ask > 0 && spot_bid > 0)
                    {
                        pair.BidSpread_MM = (double)Math.Round((viop_ask - spot_bid) * 100, 0);

                        pair.AskSpread_MM = (double)Math.Round((viop_bid - spot_ask) * 100, 0);

                        pair.BidSpread_LM = (double)Math.Round((viop_bid - spot_bid) * 100, 0);
                        pair.AskSpread_LM = (double)Math.Round((viop_ask - spot_ask) * 100, 0);

                        if (pair.PairType == 0)
                        {
                            pair.BidYield_LM = CalculateYield(pair.BidSpread_LM, spot_bid, pair.DaysToExpire);
                            pair.AskYield_LM = CalculateYield(pair.AskSpread_LM, spot_ask, pair.DaysToExpire);

                            pair.BidYield_MM = CalculateYield(pair.BidSpread_MM, spot_bid, pair.DaysToExpire);
                            pair.AskYield_MM = CalculateYield(pair.AskSpread_MM, spot_ask, pair.DaysToExpire);
                        }
                        else if (pair.PairType == 1) //future-future
                        {
                            int days_to_expire = (int)pair.FutureSymbol.ExpireDate.Subtract(pair.SpotSymbol.ExpireDate).TotalDays;

                            pair.BidYield_LM = CalculateYieldFRA(spot_bid, viop_bid, days_to_expire);
                            pair.AskYield_LM = CalculateYieldFRA(spot_ask, viop_ask, days_to_expire);

                            pair.BidYield_MM = CalculateYieldFRA(spot_bid, viop_ask, days_to_expire);
                            pair.AskYield_MM = CalculateYieldFRA(spot_ask, viop_bid, days_to_expire);
                        }
                    }
                    else
                    {
                        pair.BidSpread_MM = 0;
                        pair.AskSpread_MM = 0;
                        pair.BidSpread_LM = 0;
                        pair.AskSpread_LM = 0;
                        pair.BidYield_LM = 0;
                        pair.AskYield_LM = 0;
                        pair.BidYield_MM = 0;
                        pair.AskYield_MM = 0;
                    }
                    OnSpreadCalculated?.Invoke(this, pair);

                }
                catch
                {
                }
            }
        }

        private double CalculateYield(double spread, decimal spotPrice, int daysToExpiry)
        {
            double dividend = 0;
            double dSpotPrice = (double)spotPrice;

            if (spotPrice <= 0 || daysToExpiry <= 0) return 0;
            double spreadRatio = spread / 100;
            double p1 = (spread + dividend * 100) / 100 / dSpotPrice + 1;
            double p2 = 1 / (double)daysToExpiry;
            double pow = (Math.Pow(p1, p2) - 1);
            double annualYield = pow * 365;
            return Math.Round(annualYield * 100, 2);
        }

        private double CalculateYieldFRA(decimal m1_price, decimal m2_price, int daysToExpiry)
        {
            if (m1_price <= 0 || m2_price <= 0 || daysToExpiry <= 0) return 0;
            double p2 = 1 / (double)daysToExpiry;

            double yield = ((((double)m2_price / (double)m1_price) * (1 / (double)daysToExpiry)) - 1) * 365;
            double p1 = (double)m2_price / (double)m1_price;

            double pow = Math.Pow(p1, p2) - 1;
            double annualYield = pow * 365;
            return Math.Round(annualYield * 100, 2);
        }

        internal void Calculate(long orderBookID)
        {
            if (book_pairs.TryGetValue(orderBookID, out var spreadPairs))
            {
                foreach (var p in spreadPairs)
                    CalculatePair(p);
            }
        }


    }
}

