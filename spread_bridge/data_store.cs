
namespace bs_bridge
{
    public class DataStore
    {
        private Dictionary<long, MarketData> market_data = new Dictionary<long, MarketData>();
        private List<Account> accounts = new List<Account>();
        private Dictionary<long, Ticket> tickets = new Dictionary<long, Ticket>();
        private Dictionary<long, AccountSummary> acc_summaries = new Dictionary<long, AccountSummary>();
        private List<Symbol> symbols = new List<Symbol>();
        private Dictionary<string, Order> orders = new Dictionary<string, Order>();

        // Hesap bazinda pozisyonlar. GW tam snapshot gonderdigi icin
        // guncellemede ilgili hesabin listesi komple degistirilir.
        private Dictionary<long, List<PairPositionRow>> pair_positions = new Dictionary<long, List<PairPositionRow>>();
        private Dictionary<long, List<SymbolPositionRow>> symbol_positions = new Dictionary<long, List<SymbolPositionRow>>();

        // Pair tanimindan bagimsiz, orderbook bazli anlik fiyatlar (GW "BP" paketi).
        private Dictionary<long, BookPrice> book_prices = new Dictionary<long, BookPrice>();

        public List<MarketData> GetMarketDatas()
        {
            return market_data.Values.ToList();
        }

        public List<Ticket> GetTickets()
        {
            return tickets.Values.ToList();
        }

        public List<Account> GetAccounts()
        {
            return accounts;
        }

        public void AddAccount(Account acc)
        {
            if (accounts.FirstOrDefault(x => x.account_id == acc.account_id) == null)
                accounts.Add(acc);
        }

        public void update_market_data(MarketData data)
        {
            MarketData mdata = null;
            if (!market_data.TryGetValue(data.pair_id, out mdata))
            {
                market_data[data.pair_id] = data;
                return;
            }

            mdata.bid_spread = data.bid_spread;
            mdata.bid_yield = data.bid_yield;
            mdata.ask_spread = data.ask_spread;
            mdata.ask_yield = data.ask_yield;

            mdata.f_book_id = data.f_book_id;
            mdata.s_book_id = data.s_book_id;
            mdata.f_bid = data.f_bid;
            mdata.f_ask = data.f_ask;
            mdata.s_bid = data.s_bid;
            mdata.s_ask = data.s_ask;
        }

        public MarketData GetMarketDataByBookID(long book_id)
        {
            MarketData mdata = null;
            foreach (var md in market_data.Values)
            {
                if (md.f_book_id == book_id || md.s_book_id == book_id)
                {
                    mdata = md;
                    break;
                }
            }
            return mdata;
        }

        internal void update_ticket(Ticket tdata)
        {
            tickets[tdata.id] = tdata;
        }

        internal void update_symbols(List<Symbol> syms)
        {
            symbols = syms;
        }

        public List<Symbol> GetSymbols()
        {
            return symbols;
        }

        internal AccountSummary update_account_summary(MarginInfo marginInfo)
        {
            long key = marginInfo.AccountID;
            AccountSummary accSum = null;
            if (!acc_summaries.TryGetValue(key, out accSum))
            {
                accSum = new AccountSummary()
                {
                    account_id = (int)marginInfo.AccountID,
                    account_name = marginInfo.AccountName
                };
                acc_summaries[key] = accSum;
            }
            if (marginInfo.ChannelName == "SPOT")
            {
                accSum.spot_t = (double)marginInfo.Available;
                accSum.spot_t1 = (double)marginInfo.T1Cash;
                accSum.spot_t2 = (double)marginInfo.T2Cash;
                accSum.spot_intraday = (double)marginInfo.IntradayNet;
            }
            else
            {
                accSum.viop_available = (double)marginInfo.Available;
                accSum.viop_withdrawble = (double)marginInfo.WithdrawableCash;
                accSum.update_time = marginInfo.UpdateTime;
            }
            return accSum;
        }


        internal List<AccountSummary> GetAccountSummaries()
        {
            return acc_summaries.Values.ToList();
        }

        internal List<Order> GetOrders()
        {
            return orders.Values.ToList();
        }

        public void update_pair_positions(PairPositionList msg)
        {
            pair_positions[msg.account_id] = msg.positions ?? new List<PairPositionRow>();
        }

        public void update_symbol_positions(SymbolPositionList msg)
        {
            symbol_positions[msg.account_id] = msg.positions ?? new List<SymbolPositionRow>();
        }

        /// <summary>
        /// Refresh icin duzlestirilmis liste; her satir kendi account_id'sini tasir
        /// ki mobil tarafi ticket/order'larda oldugu gibi hesaba gore filtreleyebilsin.
        /// </summary>
        internal List<object> GetPairPositions()
        {
            var rows = new List<object>();
            foreach (var kv in pair_positions)
                foreach (var p in kv.Value)
                    rows.Add(new
                    {
                        account_id = kv.Key,
                        p.pair_id,
                        p.ticker,
                        p.future_qty,
                        p.spot_qty,
                        p.avg_spread,
                        p.has_error,
                        p.error_message
                    });
            return rows;
        }

        internal List<object> GetSymbolPositions()
        {
            var rows = new List<object>();
            foreach (var kv in symbol_positions)
                foreach (var p in kv.Value)
                    rows.Add(new
                    {
                        account_id = kv.Key,
                        p.symbol,
                        p.market,
                        p.side,
                        p.open_qty,
                        p.avg_price
                    });
            return rows;
        }

        public void update_book_price(BookPrice bp)
        {
            book_prices[bp.orderbook_id] = bp;
        }

        public BookPrice GetBookPrice(long orderbook_id)
        {
            BookPrice bp = null;
            book_prices.TryGetValue(orderbook_id, out bp);
            return bp;
        }

        internal Order GetOrderByToken(string order_token)
        {
            Order order = null;
            orders.TryGetValue(order_token, out order);
            return order;
        }

        internal void add_order(Order order)
        {
            order.Side = order.Side == "B" ? "BUY" : "SELL";
            string status = order.OrderStatus;
            order.OrderStatus = status switch
            {
                "N" => "New",
                "P" => "Pending",
                "F" => "Filled",
                "R" => "Rejected",
                "C" => "Canceled",
                "A" => "Part.Filled",
                _ => status
            };
            order.LiveToken = order.OrderToken;
            if (!string.IsNullOrEmpty(order.FirstToken))
                order.OrderToken = order.FirstToken;
            orders[order.OrderToken] = order;
        }
    }
}