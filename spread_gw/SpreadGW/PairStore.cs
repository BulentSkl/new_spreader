
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;
using SpreadGW.DB;

public static class PairStore
{
    private static ConcurrentDictionary<long, PairDef> pairs = new ConcurrentDictionary<long, PairDef>();

    public static void AddDef(PairDef pair)
    {
        pairs.AddOrUpdate(pair.PairID, pair, (k, v) => pair);
    }

  public static void Clear()
    {
        pairs.Clear();
    }

    public static PairDef GetPairDef(long pair_id)
    {
        if (pairs.TryGetValue(pair_id, out var pairDef))
            return pairDef;
        return null;
    }
}