
using Microsoft.Data.Sqlite;
using SpreadGW.Positions;
using System;
using System.Collections.Concurrent;
using System.Data.SQLite;
using System.Diagnostics;
using System.Runtime.Intrinsics.X86;

namespace SpreadGW.DB
{
    public sealed class ChartDB
    {
        private static ChartDB _instance = null;
        private static readonly object _padlock = new object();
        private static readonly object _last_id_lock = new object();
        private static readonly object _write_db_lock = new object();
        public static string DBPath { get; set; }

        private readonly string _connectionString;
        private SqliteConnection _cconnection = null;
        private readonly CancellationTokenSource _cts = new CancellationTokenSource();
        private readonly SemaphoreSlim _signal = new SemaphoreSlim(0);
        private readonly ConcurrentQueue<DBQueueItem> _writeQueue = new ConcurrentQueue<DBQueueItem>();

        private ChartDB(string dbPath)
        {
            _connectionString = new SqliteConnectionStringBuilder { DataSource = dbPath, }.ToString();
            _ = ProcessQueueAsync();
        }

        public static ChartDB Instance
        {
            get
            {
                if (_instance == null)
                {
                    lock (_padlock)
                    {
                        if (_instance == null)
                        {
                            _instance = new ChartDB(DBPath);
                        }
                    }
                }
                return _instance;
            }
        }

        public void EnqueueWrite(DBQueueItem item)
        {
            _writeQueue.Enqueue(item);
            _signal.Release();
        }

        private async Task ProcessQueueAsync()
        {
            while (!_cts.Token.IsCancellationRequested)
            {
                await _signal.WaitAsync(_cts.Token);

                while (_writeQueue.TryDequeue(out var item))
                {
                    try
                    {
                        await WriteToDbAsync(item);
                    }
                    catch (Exception ex)
                    {
                        // Hata işleme
                        AppLogger.Instance.Log("ERROR", $"Error writing chartdata to database: {ex.Message}");
                    }
                }
            }
        }

        private async Task WriteToDbAsync(DBQueueItem item)
        {
          if (item.ItemType == QueueItemType.SaveOHLC)
            {
                await SaveOHLCAsync(item.Item as OHLC);
            }
        }

        private async Task SaveOHLCAsync(OHLC ohlc)
        {
            using (var _connection = new SqliteConnection(_connectionString))
            {
                await _connection.OpenAsync();
                string commandText = @$"
            INSERT INTO ohlc_{ohlc.Frame} (pair_id, timestamp, a_open, a_high, a_low, a_close, b_open, b_high, b_low, b_close, a_yield, b_yield, volume) 
            VALUES (@pair_id, @timestamp, @a_open, @a_high, @a_low, @a_close, @b_open, @b_high, @b_low, @b_close, @a_yield, @b_yield, @volume)
            ON CONFLICT(pair_id, timestamp) 
            DO UPDATE SET 
                a_open = @a_open,
                a_high = @a_high,
                a_low = @a_low,
                a_close = @a_close,
                b_open = @b_open,
                b_high = @b_high,
                b_low = @b_low,
                b_close = @b_close,
                a_yield = @a_yield,
                b_yield = @b_yield,
                volume = @volume;";
                using var command = _connection.CreateCommand();
                command.CommandText = commandText;
                command.Parameters.AddWithValue("@pair_id", ohlc.PairID);
                command.Parameters.AddWithValue("@timestamp", ohlc.Timestamp);
                command.Parameters.AddWithValue("@a_open", ohlc.AOpen);
                command.Parameters.AddWithValue("@a_high", ohlc.AHigh);
                command.Parameters.AddWithValue("@a_low", ohlc.ALow);
                command.Parameters.AddWithValue("@a_close", ohlc.AClose);
                command.Parameters.AddWithValue("@b_open", ohlc.BOpen);
                command.Parameters.AddWithValue("@b_high", ohlc.BHigh);
                command.Parameters.AddWithValue("@b_low", ohlc.BLow);
                command.Parameters.AddWithValue("@b_close", ohlc.BClose);
                command.Parameters.AddWithValue("@a_yield", ohlc.AYield);
                command.Parameters.AddWithValue("@b_yield", ohlc.BYield);
                command.Parameters.AddWithValue("@volume", ohlc.Volume);

                await command.ExecuteNonQueryAsync();
            }
        }    

        public static bool IsValidFrame(string? frame) => frame is not null && OHLCManager.Frames.Contains(frame);

        /// <summary>Pair'in son <paramref name="limit"/> bar'ı, zamana göre artan sırada.</summary>
        public List<OHLC> GetBars(long pairId, string frame, int limit)
        {
            if (!IsValidFrame(frame)) throw new ArgumentException($"Geçersiz zaman dilimi: {frame}");
            var list = new List<OHLC>();
            using var conn = new SqliteConnection(_connectionString);
            conn.Open();
            using var cmd = conn.CreateCommand();
            cmd.CommandText = $@"
                SELECT timestamp, a_open, a_high, a_low, a_close, b_open, b_high, b_low, b_close, a_yield, b_yield
                FROM (SELECT * FROM ohlc_{frame} WHERE pair_id = @pid ORDER BY timestamp DESC LIMIT @lim)
                ORDER BY timestamp";
            cmd.Parameters.AddWithValue("@pid", pairId);
            cmd.Parameters.AddWithValue("@lim", limit);
            using var r = cmd.ExecuteReader();
            static double D(SqliteDataReader r, int i) => r.IsDBNull(i) ? 0 : r.GetDouble(i);
            while (r.Read())
            {
                list.Add(new OHLC
                {
                    PairID = pairId, Frame = frame, Timestamp = r.GetInt64(0),
                    AOpen = D(r, 1), AHigh = D(r, 2), ALow = D(r, 3), AClose = D(r, 4),
                    BOpen = D(r, 5), BHigh = D(r, 6), BLow = D(r, 7), BClose = D(r, 8),
                    AYield = D(r, 9), BYield = D(r, 10),
                });
            }
            return list;
        }

        /// <summary>Tek bar'ı siler (hatalı veri temizliği). Silinen satır varsa true.</summary>
        public bool DeleteBar(long pairId, string frame, long timestamp)
        {
            if (!IsValidFrame(frame)) throw new ArgumentException($"Geçersiz zaman dilimi: {frame}");
            using var conn = new SqliteConnection(_connectionString);
            conn.Open();
            using var cmd = conn.CreateCommand();
            cmd.CommandText = $"DELETE FROM ohlc_{frame} WHERE pair_id = @pid AND timestamp = @ts";
            cmd.Parameters.AddWithValue("@pid", pairId);
            cmd.Parameters.AddWithValue("@ts", timestamp);
            return cmd.ExecuteNonQuery() > 0;
        }

        public void SaveOHLC(OHLC ohlc)
        {
            DBQueueItem item = new();
            item.ItemType = QueueItemType.SaveOHLC;
            item.Item = ohlc;
            EnqueueWrite(item);
        }             

    }
}
