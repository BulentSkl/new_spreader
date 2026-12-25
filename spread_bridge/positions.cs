using System.Collections.Generic;

namespace bs_bridge
{
    public class PairPositionRow
    {
        public long pair_id { get; set; }
        public string ticker { get; set; }
        public long future_qty { get; set; }
        public long spot_qty { get; set; }
        public double avg_spread { get; set; }      
        public int has_error { get; set; }
        public string error_message { get; set; }
    }

    public class SymbolPositionRow
    {
        public string symbol { get; set; }
        public string market { get; set; }
        public string side { get; set; }
        public long open_qty { get; set; }
        public double avg_price { get; set; }
    }

    /// <summary>
    /// GW her pakette ilgili hesabin TUM pozisyonlarini gonderir; alici
    /// o hesabin kaydini komple degistirir (kapanan pozisyon listeden duser).
    /// </summary>
    public class PairPositionList
    {
        public long account_id { get; set; }
        public List<PairPositionRow> positions { get; set; }
    }

    public class SymbolPositionList
    {
        public long account_id { get; set; }
        public List<SymbolPositionRow> positions { get; set; }
    }
}
