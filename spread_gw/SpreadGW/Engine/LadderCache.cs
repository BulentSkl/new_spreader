using spreadgw;
using System.Collections.Concurrent;

namespace SpreadGW.Engine
{
    public class LadderEntry
    {
        public long Qty   { get; set; }
        public int  Count { get; set; }
    }

    public class LadderBook
    {
        public long   OrderbookId { get; set; }
        public string Symbol      { get; set; }
      
        public long UpperLimit { get; set; }
        public long LowerLimit { get; set; }
        public long Vwap { get; set; }

        // key = price, descending (highest bid first)
        public SortedDictionary<long, LadderEntry> Bids { get; } =
            new SortedDictionary<long, LadderEntry>(Comparer<long>.Create((a, b) => b.CompareTo(a)));

        // key = price, ascending (lowest ask first)
        public SortedDictionary<long, LadderEntry> Asks { get; } =
            new SortedDictionary<long, LadderEntry>();
    }

    public class LadderCache
    {
        private readonly ConcurrentDictionary<long, LadderBook> _books      = new();
        private readonly HashSet<long>                          _subscribed = new();
        private readonly object                                 _subLock    = new();

        public void ApplySnapshot(LadderSnapshot snap)
        {
            var book = new LadderBook
            {
                OrderbookId = snap.OrderbookId,
                Symbol      = snap.Symbol ?? string.Empty,
                UpperLimit = snap.UpperLimit,
                LowerLimit = snap.LowerLimit,
                Vwap = snap.Vwap
            };
 
            for (int i = 0; i < snap.LevelsLength; i++)
            {
                var lv = snap.Levels(i)!.Value;
                AddLevel(book, lv.Price, lv.Qty, lv.Count, lv.Side);
            }

            _books[snap.OrderbookId] = book;
        }

        public void ApplyDelta(LadderDelta delta)
        {
            if (!_books.TryGetValue(delta.OrderbookId, out var book))
                return;

            book.Vwap = delta.Vwap;

            for (int i = 0; i < delta.LevelsLength; i++)
            {
                var lv = delta.Levels(i)!.Value;

                if (lv.Qty == 0)
                {
                    // remove level
                    if (lv.Side == 0) book.Bids.Remove(lv.Price);
                    else              book.Asks.Remove(lv.Price);
                }
                else
                {
                    AddLevel(book, lv.Price, lv.Qty, lv.Count, lv.Side);
                }
            }
        }

        public bool TryGetBook(long orderbookId, out LadderBook book) =>
            _books.TryGetValue(orderbookId, out book);

        public bool IsSubscribed(long orderbookId)
        {
            lock (_subLock) return _subscribed.Contains(orderbookId);
        }

        public void MarkSubscribed(long orderbookId)
        {
            lock (_subLock) _subscribed.Add(orderbookId);
        }

        private static void AddLevel(LadderBook book, long price, long qty, int count, sbyte side)
        {
            var entry = new LadderEntry { Qty = qty, Count = count };
            if (side == 0) book.Bids[price] = entry;
            else           book.Asks[price] = entry;
        }
    }
}
