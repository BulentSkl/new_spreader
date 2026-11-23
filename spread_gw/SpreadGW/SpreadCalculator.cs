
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


        private Dictionary<long, List<SpreadPair>> book_pairs = new Dictionary<long, List<SpreadPair>>();
        private List<SpreadPair> pairs = new List<SpreadPair>();

        public List<SpreadPair> Pairs
        {
            get { return pairs.ToList(); }
        }

        public List<SpreadPair> SetPairs(List<PairDef> pair_list)
        {
            var changed_pairs = new List<SpreadPair>();

            var settle_dates = SpreadDB.Instance.GetSettleDates();
            if (settle_dates == null)
                    settle_dates = new List<SettleDate>();

            foreach (var pdef in pair_list)
            {
                var existing = pairs.Find(p => p.SpotSymbol.Code == pdef.SpotSymbol && p.FutureSymbol.Code == pdef.FutureSymbol);
                if (existing != null)
                {
                    var settle_date = settle_dates.FirstOrDefault(s => s.expire_date == existing.FutureSymbol.ExpireDate)?.settle_date ?? existing.FutureSymbol.ExpireDate;
                    var days_to_expire = (int)settle_date.Subtract(DateTime.Now.Date).TotalDays;
                    if (existing.DaysToExpire != days_to_expire)
                    {
                        existing.DaysToExpire = days_to_expire;
                        changed_pairs.Add(existing);
                    }
                    continue;
                }

                if (pdef.FutureExpireDate < DateTime.Now.Date)
                    continue;
                //var spot_sym = SymbolStore.Instance.GetSpotSymbol(pdef.SpotSymbol);
                //var fut_sym = SymbolStore.Instance.GetSymbolByCode(pdef.FutureSymbol);
                var spot_sym = SymbolStore.Instance.GetSymbolByOrderBookID(pdef.SpotOBookID);
                var fut_sym = SymbolStore.Instance.GetSymbolByOrderBookID(pdef.FutureOBookID);

                if (fut_sym == null || spot_sym == null)
                {
                    AppLogger.Instance.Log("WARNING", $"Pair not added, symbol not found: {pdef.SpotSymbol} / {pdef.FutureSymbol}");
                    continue;
                }

                var SettleDate = settle_dates.FirstOrDefault(s => s.expire_date == fut_sym.ExpireDate)?.settle_date ?? fut_sym.ExpireDate;
                var new_days_to_expire = (int)SettleDate.Subtract(DateTime.Now.Date).TotalDays;
                SpreadPair pair_f = new SpreadPair(pdef.PairID, spot_sym, fut_sym, new_days_to_expire);
                pair_f.PairType = pdef.PairType;
                pairs.Add(pair_f);
                changed_pairs.Add(pair_f);

                if (!book_pairs.ContainsKey(spot_sym.OrderBookID))
                    book_pairs.Add(spot_sym.OrderBookID, new List<SpreadPair>());

                if (!book_pairs.ContainsKey(fut_sym.OrderBookID))
                    book_pairs.Add(fut_sym.OrderBookID, new List<SpreadPair>());

                if (!book_pairs[spot_sym.OrderBookID].Exists(px => px.SpotSymbol.Code == spot_sym.Code && px.FutureSymbol.Code == fut_sym.Code))
                    book_pairs[spot_sym.OrderBookID].Add(pair_f);

                if (!book_pairs[fut_sym.OrderBookID].Exists(px => px.SpotSymbol.Code == spot_sym.Code && px.FutureSymbol.Code == fut_sym.Code))
                    book_pairs[fut_sym.OrderBookID].Add(pair_f);
            }

            return changed_pairs;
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

