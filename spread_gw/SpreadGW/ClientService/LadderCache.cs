using Google.FlatBuffers;
using spreadgw;
using System.Collections.Concurrent;

namespace SpreadGW.ClientService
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

        // Serializes a LadderBook back to a raw FlatBuffers LadderSnapshot byte array
        // (not wrapped in Envelope — sent directly as the TCP payload).
        public static byte[] SerializeSnapshot(LadderBook book, FlatBufferBuilder builder)
        {
            builder.Clear();

            int totalLevels = book.Bids.Count + book.Asks.Count;
            var levelOffsets = new Offset<spreadgw.LadderLevel>[totalLevels];
            int idx = 0;

            foreach (var kv in book.Bids)
                levelOffsets[idx++] = spreadgw.LadderLevel.CreateLadderLevel(
                    builder, kv.Key, kv.Value.Qty, kv.Value.Count, 0);

            foreach (var kv in book.Asks)
                levelOffsets[idx++] = spreadgw.LadderLevel.CreateLadderLevel(
                    builder, kv.Key, kv.Value.Qty, kv.Value.Count, 1);

            var levelsVec = spreadgw.LadderSnapshot.CreateLevelsVector(builder, levelOffsets);
            var symbolOff = builder.CreateString(book.Symbol);
            
            var snapOffset = spreadgw.LadderSnapshot.CreateLadderSnapshot(
                builder, book.OrderbookId, symbolOff, levelsVec, book.UpperLimit, book.LowerLimit, book.Vwap);

            builder.Finish(snapOffset.Value);
            return builder.SizedByteArray();
        }

        // Serializes changed levels from a LadderDelta back to raw FlatBuffers bytes.
        public static byte[] SerializeDelta(LadderDelta delta, FlatBufferBuilder builder)
        {
            builder.Clear();

            var levelOffsets = new Offset<spreadgw.LadderLevel>[delta.LevelsLength];
            for (int i = 0; i < delta.LevelsLength; i++)
            {
                var lv = delta.Levels(i)!.Value;
                levelOffsets[i] = spreadgw.LadderLevel.CreateLadderLevel(
                    builder, lv.Price, lv.Qty, lv.Count, lv.Side);
            }

            var levelsVec  = spreadgw.LadderDelta.CreateLevelsVector(builder, levelOffsets);
            var deltaOffset = spreadgw.LadderDelta.CreateLadderDelta(
                builder, delta.OrderbookId, levelsVec, delta.Vwap);

            builder.Finish(deltaOffset.Value);
            return builder.SizedByteArray();
        }

        private static void AddLevel(LadderBook book, long price, long qty, int count, sbyte side)
        {
            var entry = new LadderEntry { Qty = qty, Count = count };
            if (side == 0) book.Bids[price] = entry;
            else           book.Asks[price] = entry;
        }
    }
}
