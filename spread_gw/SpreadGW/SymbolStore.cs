using spreadgw;
using SpreadGW.DB;
using System;
using System.Collections.Generic;
using System.Linq;
using System.Reflection.Emit;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW
{
    internal class SymbolStore
    {
        private static SymbolStore _instance;
        internal static SymbolStore Instance
        {
            get
            {
                if (_instance == null)
                    _instance = new SymbolStore();
                return _instance;
            }
        }

        internal Dictionary<string, Symbol> Symbols = new Dictionary<string, Symbol>();
        internal Dictionary<long, Symbol> SymbolsByID = new Dictionary<long, Symbol>();
        //internal Dictionary<string, Symbol> Futures = new Dictionary<string, Symbol>();

        internal void AddSymbol(OrderBookDef def)
        {
            var symbol = new Symbol()
            {
                Code = def.Symbol,
                ExpireDate = def.ExpireDate,
                OrderBookID = def.OrderBookID,
                ProductType = def.Product,
                UnderOrderBookID = def.Product == 5 ? 0 : GetUnderOrdBookID(def.Symbol),
                MonthCode = def.Product == 5 ? "" : GetMonthCode(def.Symbol),
                PriceMultiplier = (decimal)Math.Pow(10, def.DecimalInPrice),
                ContractSize = def.ContractSize
            };
            try
            {
                Symbols.Add(def.Symbol, symbol);
                SymbolsByID.Add(def.OrderBookID, symbol);
            }
            catch { }
        }

        public Symbol GetSymbolByOrderBookID(long orderBookID)
        {
            if (SymbolsByID.TryGetValue(orderBookID, out Symbol sym))
                return sym;
            else return null;
        }

        private string GetMonthCode(string symbol)
        {
            if (symbol.StartsWith("F_")
                       && !symbol.EndsWith("N1")
                       && !symbol.EndsWith("N2"))
            {
                return symbol.Substring(symbol.Length - 4);
            }
            return "";
        }

        private long GetUnderOrdBookID(string code)
        {
            if (code.StartsWith("F_")
                     && !code.EndsWith("N1")
                     && !code.EndsWith("N2"))
            {
                string underlying = code.Substring(2, code.Length - 6);
                if (Symbols.TryGetValue(underlying, out Symbol sym))
                    return sym.OrderBookID;
            }
            return 0;
        }

        public Symbol GetSymbolByCode(string code)
        {
            if (Symbols.TryGetValue(code, out Symbol sym))
                return sym;
            else return null;
        }
        public List<Symbol> GetAllSymbols()
        {
            return Symbols.Values.ToList();
        }

        public List<Symbol> GetSpotSymbols()
        {
            return Symbols.Values.Where(s => s.ProductType == 5).ToList();
        }
        public Symbol GetSpotSymbol(string code)
        {
            return Symbols.Values.FirstOrDefault(s => s.ProductType == 5 && s.Code == code);
        }

        internal Symbol UpdatePrice(MarketData e)
        {
            if (SymbolsByID.TryGetValue(e.OrderbookId, out var _symbol))
            {
                _symbol.Bid = e.BidPrice / 1000M;
                _symbol.Ask = e.AskPrice / 1000M;
                _symbol.BidSize = e.BidSize;
                _symbol.AskSize = e.AskSize;
                return _symbol;
            }
            return null;
        }

        internal void Init()
        {
            var bookDefs = SpreadDB.Instance.GetOrderBooks();
            var spot_defs = bookDefs.Where(s => s.Product == 5).ToList();
            var future_defs = bookDefs.Where(s => s.Product == 3 || s.Product == 1).ToList();

            AppLogger.Instance.Log("INFO", $"{bookDefs.Count} Orderbook Read.. {spot_defs.Count} Spot, {future_defs.Count} Future..");
            foreach (var bookDef in spot_defs)
            //    if (bookDef.IsSpreadTicker)
            {
                AddSymbol(bookDef);
                //  Console.WriteLine($"Spread Ticker : {bookDef.Symbol} added");
            }
            foreach (var bookDef in future_defs)
            // if (bookDef.ExpireDate >= DateTime.Now.Date)
            {
                AddSymbol(bookDef);
                string month_code = GetMonthCode(bookDef.Symbol);
                if (!string.IsNullOrEmpty(month_code))
                    MonthCodes.Instance.Add(month_code, bookDef.ExpireDate);
            }
        }
    }
}
