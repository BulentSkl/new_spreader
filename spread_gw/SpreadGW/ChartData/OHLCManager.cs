using SpreadGW.DB;
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Diagnostics;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.DB
{

    public class OHLCManager
    {
        public static readonly IReadOnlyList<string> Frames = new List<string>() { "m1", "m5", "m15", "m30", "h1", "d1" };
        private readonly ConcurrentDictionary<string, OHLC> _ohlcCache = new();

        /// <summary>Bir bar güncellendi veya yeni bar açıldı (web grafikleri için). Nesne canlıdır, saklanacaksa kopyalanmalı.</summary>
        public event Action<OHLC>? OnBarUpdated;

        /// <summary>Pair/zaman dilimi için bellekteki açık bar'ın kopyası (yoksa null).</summary>
        public OHLC? GetCurrentBar(long pair_id, string frame) =>
            _ohlcCache.TryGetValue($"{pair_id}_{frame}", out var bar) ? bar.Clone() : null;

        public void UpdateOHLC(long pair_id, DateTime timestamp, double bidspd, double askspd, double ayield, double byield)
        {
            bool add_new = false;
            foreach (var frame in Frames)
            {
                string key = $"{pair_id}_{frame}";
                var period_start_time = TimeFrameHelper.GetTimeFrameStart(DateTime.Now, frame);
                add_new = false;
                if (_ohlcCache.TryGetValue(key, out var ohlc))
                {
                    if (ohlc.Timestamp == period_start_time.Ticks)
                    {
                       // var prev_ohlc = ohlc.Clone();
                        ohlc.AOpen = ohlc.AOpen == 0 ? askspd : ohlc.AOpen;
                        ohlc.AHigh = Math.Max(ohlc.AHigh, askspd);
                        ohlc.ALow = ohlc.ALow == 0 ? askspd : Math.Min(ohlc.ALow, askspd);
                        ohlc.AClose = askspd;
                        ohlc.AYield = ayield;
                        ohlc.BYield = byield;
                        ohlc.BOpen = ohlc.BOpen == 0 ? bidspd : ohlc.BOpen;
                        ohlc.BHigh = Math.Max(ohlc.BHigh, bidspd);
                        ohlc.BLow = ohlc.BLow == 0 ? bidspd : Math.Min(ohlc.BLow, bidspd);
                        ohlc.BClose = bidspd;
                        SaveBar(ohlc);
                        OnBarUpdated?.Invoke(ohlc);
                    }
                    else
                    {
                       // SaveBar(ohlc);
                        _ohlcCache.TryRemove(key, out _);
                        add_new = true;
                    }
                }
                else add_new = true;

                if (add_new)
                {
                    //  Console.WriteLine($"Adding OHLC for PairID: {pair_id}, Frame: {frame}, Timestamp: {timestamp}, Bid: {bidspd}, Ask: {askspd}");
                    _ohlcCache[key] = new OHLC()
                    {
                        PairID = pair_id,
                        Frame = frame,
                        Timestamp = period_start_time.Ticks,
                        AOpen = askspd,
                        AClose = askspd,
                        AHigh = askspd,
                        ALow = askspd,
                        BOpen = bidspd,
                        BClose = bidspd,
                        BHigh = bidspd,
                        BLow = bidspd,
                        AYield = ayield,
                        BYield = byield,
                    };
                    SaveBar(_ohlcCache[key]);
                    OnBarUpdated?.Invoke(_ohlcCache[key]);

                }
                //SaveBar(ohlc);
            }
        }

        private void SaveBar(OHLC ohlc)
        {
            ChartDB.Instance.SaveOHLC(ohlc);
        }     
    }
}
