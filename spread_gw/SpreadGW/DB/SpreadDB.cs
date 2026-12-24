
using Npgsql;
using spreadgw;
using SpreadGW.Positions;
using System;
using System.Collections.Concurrent;

namespace SpreadGW.DB
{
    public sealed class SpreadDB
    {
        private static SpreadDB _instance = null;
        private static readonly object _padlock = new object();
        private static readonly object _last_id_lock = new object();
        private static readonly object _write_db_lock = new object();
        public static string DBPath { get; set; }

        /// <summary>Postgres bağlantı cümlesi. Program başlangıcında config'den (ConnectionStrings:SpreadDB) atanır.</summary>
        public static string ConnectionString { get; set; }

        private readonly string _connectionString;
        private NpgsqlConnection _connection = null;
        private readonly CancellationTokenSource _cts = new CancellationTokenSource();
        private readonly SemaphoreSlim _signal = new SemaphoreSlim(0);
        private readonly ConcurrentQueue<DBQueueItem> _writeQueue = new ConcurrentQueue<DBQueueItem>();
        private Dictionary<long, string> cancel_reasons = new Dictionary<long, string>();

        private SpreadDB(string dbPath)
        {
            if (string.IsNullOrWhiteSpace(ConnectionString))
                throw new InvalidOperationException("ConnectionStrings:SpreadDB tanımlı değil (appsettings.Local.json veya ConnectionStrings__SpreadDB env).");
            _connectionString = ConnectionString;
            _ = ProcessQueueAsync();
        }

        public static SpreadDB Instance
        {
            get
            {
                if (_instance == null)
                {
                    lock (_padlock)
                    {
                        if (_instance == null)
                        {
                            _instance = new SpreadDB(DBPath);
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
                        AppLogger.Instance.Log("ERROR", $"Error writing to database: {ex.Message}");
                    }
                }
            }
        }

        private async Task WriteToDbAsync(DBQueueItem item)
        {
            if (item.ItemType == QueueItemType.SavePairPosition)
            {
                await SavePositionAsync(item.Item as PairPosition);
            }
            else if (item.ItemType == QueueItemType.SaveOrder)
            {
                await SaveOrderAsync(item.Item as BIST_Order);
            }
            else if (item.ItemType == QueueItemType.SaveExecution)
            {
                await SaveExecutionAsync(item.Item as BIST_Execution);
            }
            else if (item.ItemType == QueueItemType.SaveLastID)
            {
                Tuple<string, long> tpl = item.Item as Tuple<string, long>;

                await SaveLastIDAsync(tpl.Item1, tpl.Item2);
            }
            else if (item.ItemType == QueueItemType.SaveTicket)
            {
                await SaveTicketAsync(item.Item as BaseTicket);
            }
            else if (item.ItemType == QueueItemType.InsertSymbolOpenPos)
            {
                await InsertSymbolOpenPosAsync(item.Item as SymbolOpenPosition);
            }
            else if (item.ItemType == QueueItemType.UpdateSymbolOpenPos)
            {
                await UpdateSymbolOpenPosAsync(item.Item as SymbolOpenPosition);
            }
            else if (item.ItemType == QueueItemType.DeleteSymbolOpenPos)
            {
                await DeleteSymbolOpenPosAsync((string)item.Item);
            }
            else if (item.ItemType == QueueItemType.InsertSymbolClosedPos)
            {
                await InsertSymbolClosedPosAsync(item.Item as SymbolClosedPosition);
            }
            else if (item.ItemType == QueueItemType.InsertPairOpenPos)
            {
                await InsertPairOpenPosAsync(item.Item as PairOpenPosition);
            }
            else if (item.ItemType == QueueItemType.UpdatePairOpenPos)
            {
                await UpdatePairOpenPosAsync(item.Item as PairOpenPosition);
            }
            else if (item.ItemType == QueueItemType.DeletePairOpenPos)
            {
                await DeletePairOpenPosAsync((string)item.Item);
            }
            else if (item.ItemType == QueueItemType.InsertPairClosedPos)
            {
                await InsertPairClosedPosAsync(item.Item as PairClosedPosition);
            }
            else if (item.ItemType == QueueItemType.SaveScanRate)
            {
                await SaveScanRateAsync(item.Item as Tuple<string, double>);
            }
            else if (item.ItemType == QueueItemType.SaveBotJob)
            {
                await SaveJobAsync(item.Item as BotJob);
            }
            else if (item.ItemType == QueueItemType.SaveStopOrder)
            {
                await SaveStopOrderAsync(item.Item as SpreadGW.Engine.StopOrderInfo);
            }
        }


        private async Task InsertPairClosedPosAsync(PairClosedPosition? pcp)
        {
            using (var _connection = new NpgsqlConnection(_connectionString))
            {
                await _connection.OpenAsync();
                string commandText = @"INSERT INTO PairClosedPositions 
                                        (PairID, Side, OpeningTime, ClosingTime, OpeningPrice, ClosingPrice, 
                                            OpeningTicketID, ClosingTicketID, Qty, PL)
                                        VALUES  (@Pair, @Side, @OpeningTime, @ClosingTime, @OpeningPrice, @ClosingPrice,
                                            @OpeningTicketID, @ClosingTicketID, @Qty, @PL)";
                try
                {
                    using var command = _connection.CreateCommand();
                    command.CommandText = commandText;
                    command.Parameters.AddWithValue("@PairID", pcp.PairID);
                    command.Parameters.AddWithValue("@Side", pcp.Side);
                    command.Parameters.AddWithValue("@OpeningTime", pcp.OpeningTime);
                    command.Parameters.AddWithValue("@ClosingTime", pcp.ClosingTime);
                    command.Parameters.AddWithValue("@OpeningPrice", pcp.OpeningPrice);
                    command.Parameters.AddWithValue("@ClosingPrice", pcp.ClosingPrice);
                    command.Parameters.AddWithValue("@OpeningTicketID", pcp.OpeningTicketID);
                    command.Parameters.AddWithValue("@ClosingTicketID", pcp.ClosingTicketID);
                    command.Parameters.AddWithValue("@Qty", pcp.Qty);
                    command.Parameters.AddWithValue("@PL", pcp.PL);

                    await command.ExecuteScalarAsync();
                }
                catch (Exception ex)
                {
                    AppLogger.Instance.Log("ERROR", $"Error on InsertPairClosedPosAsync: {ex.Message}");
                }
            }
        }


        private async Task<bool> SaveOrderAsync(BIST_Order ord)
        {
            try
            {
                using (var conn = new NpgsqlConnection(_connectionString))
                {
                    await conn.OpenAsync();
                    using var cmd = new NpgsqlCommand("CALL save_order(@ordertoken, @orderbookid, @accountid, @ticketid, @symbol, @side, @orderid, @origordertoken, @description, @algoref,"
                    + " @clientaccount, @quantity, @leavesqty, @price, @timeinforce, @orderstate, @orderstatus, @timestamp, @cancelreason, @channel)", conn);

                    cmd.Parameters.AddWithValue("@ordertoken", ord.OrderToken ?? (object)DBNull.Value);
                    cmd.Parameters.AddWithValue("@orderbookid", ord.OrderBookID);
                    cmd.Parameters.AddWithValue("@accountid", ord.AccountID);
                    cmd.Parameters.AddWithValue("@ticketid", ord.TicketID);
                    cmd.Parameters.AddWithValue("@symbol", ord.Symbol ?? (object)DBNull.Value);
                    cmd.Parameters.AddWithValue("@side", ord.Side ?? (object)DBNull.Value);
                    cmd.Parameters.AddWithValue("@orderid", ord.OrderID);
                    cmd.Parameters.AddWithValue("@origordertoken", ord.OrigOrderToken ?? (object)DBNull.Value);
                    cmd.Parameters.AddWithValue("@description", ord.Description ?? (object)DBNull.Value);
                    cmd.Parameters.AddWithValue("@algoref", ord.AlgoRef ?? (object)DBNull.Value);
                    cmd.Parameters.AddWithValue("@clientaccount", ord.ClientAccount ?? (object)DBNull.Value);
                    cmd.Parameters.AddWithValue("@quantity", ord.Quantity);
                    cmd.Parameters.AddWithValue("@leavesqty", ord.LeavesQty);
                    cmd.Parameters.AddWithValue("@price", ord.Price);
                    cmd.Parameters.AddWithValue("@timeinforce", ord.TimeInForce);
                    cmd.Parameters.AddWithValue("@orderstate", ord.OrderState);
                    cmd.Parameters.AddWithValue("@orderstatus", ord.OrderStatus ?? (object)DBNull.Value);
                    cmd.Parameters.AddWithValue("@timestamp", ord.TimeStamp);
                    cmd.Parameters.AddWithValue("@cancelreason", ord.CancelReason);
                    cmd.Parameters.AddWithValue("@channel", ord.Channel);

                    await cmd.ExecuteNonQueryAsync();
                    return true;
                }
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Postgres DB Error on saving order: {ex.Message}");
                return false;
            }
        }

        private async Task<bool> SaveExecutionAsync(BIST_Execution tra)
        {
            try
            {
                using (var conn = new NpgsqlConnection(_connectionString))
                {
                    await conn.OpenAsync();

                    // function çağrısı: SELECT save_execution(...)
                    using var cmd = new NpgsqlCommand(@"
                CALL save_execution(
                    @ordertoken, @orderbookid, @accountid, @ticketid, @pairid, 
                    @symbol, @side, @market, @qty, @price, @matchid, @timestamp
                )", conn);

                    cmd.Parameters.AddWithValue("@ordertoken", tra.OrderToken ?? (object)DBNull.Value);
                    cmd.Parameters.AddWithValue("@orderbookid", tra.OrderBookID);
                    cmd.Parameters.AddWithValue("@accountid", tra.AccountID);
                    cmd.Parameters.AddWithValue("@ticketid", tra.TicketID);
                    cmd.Parameters.AddWithValue("@pairid", tra.PairID);
                    cmd.Parameters.AddWithValue("@symbol", tra.Symbol ?? (object)DBNull.Value);
                    cmd.Parameters.AddWithValue("@side", tra.Side ?? (object)DBNull.Value);
                    cmd.Parameters.AddWithValue("@market", tra.Market ?? (object)DBNull.Value);
                    cmd.Parameters.AddWithValue("@qty", tra.Qty);
                    cmd.Parameters.AddWithValue("@price", tra.Price);
                    cmd.Parameters.AddWithValue("@matchid", tra.MatchID ?? (object)DBNull.Value);
                    cmd.Parameters.AddWithValue("@timestamp", tra.TimeStamp);

                    await cmd.ExecuteNonQueryAsync();
                    return true;
                }
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Postgres DB Error on SaveExecutionAsync: {ex.Message}");
                return false;
            }
        }


        private async Task<bool> SaveTicketAsync(BaseTicket ticket)
        {
            try
            {
                using (var conn = new NpgsqlConnection(_connectionString))
                {
                    await conn.OpenAsync();

                    using var cmd = new NpgsqlCommand(@"
                CALL save_ticket(
                    @ticketid, @accountid, @pairid, @ticker, @side,
                    @quantity, @cumqty, @leavesqty, @spread, @avgspread,
                    @timestamp, @exectype, @owner, @reason, @status
                )", conn);

                    cmd.Parameters.AddWithValue("@ticketid", ticket.TicketID);
                    cmd.Parameters.AddWithValue("@accountid", ticket.AccountID);
                    cmd.Parameters.AddWithValue("@pairid", ticket.PairID);
                    cmd.Parameters.AddWithValue("@ticker", ticket.Ticker ?? (object)DBNull.Value);
                    cmd.Parameters.AddWithValue("@side", ticket.Side ?? (object)DBNull.Value);
                    cmd.Parameters.AddWithValue("@quantity", ticket.Quantity);
                    cmd.Parameters.AddWithValue("@cumqty", ticket.CumQty);
                    cmd.Parameters.AddWithValue("@leavesqty", ticket.LeavesQty);
                    cmd.Parameters.AddWithValue("@spread", ticket.Spread);
                    cmd.Parameters.AddWithValue("@avgspread", ticket.AvgSpread);
                    cmd.Parameters.AddWithValue("@timestamp", ticket.TimeStamp);
                    cmd.Parameters.AddWithValue("@exectype", (long)ticket.ExecType);
                    cmd.Parameters.AddWithValue("@owner", ticket.Owner ?? (object)DBNull.Value);
                    cmd.Parameters.AddWithValue("@reason", ticket.Reason ?? (object)DBNull.Value);
                    cmd.Parameters.AddWithValue("@status", ticket.Status ?? (object)DBNull.Value);

                    await cmd.ExecuteNonQueryAsync();
                    return true;
                }
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Postgres DB Error on saving ticket: {ex.Message}");
                return false;
            }
        }


        private async Task<bool> SavePositionAsync(PairPosition position)
        {
            try
            {
                using (var conn = new NpgsqlConnection(_connectionString))
                {
                    await conn.OpenAsync();

                    using var cmd = new NpgsqlCommand(@"
                CALL save_position(
                    @pairid, @accountid, @future_quantity, @spot_quantity, 
                    @avgspread, @adjavgspread, @lastupdate
                )", conn);

                    cmd.Parameters.AddWithValue("@pairid", position.PairID);
                    cmd.Parameters.AddWithValue("@accountid", position.AccountID);
                    cmd.Parameters.AddWithValue("@future_quantity", position.Future_Quantity);
                    cmd.Parameters.AddWithValue("@spot_quantity", position.Spot_Quantity);
                    cmd.Parameters.AddWithValue("@avgspread", position.AvgSpread);
                    cmd.Parameters.AddWithValue("@adjavgspread", position.AdjAvgSpread);
                    cmd.Parameters.AddWithValue("@lastupdate", DateTime.Now);

                    await cmd.ExecuteNonQueryAsync();
                    return true;
                }
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Postgres DB Error on saving pair position: {ex.Message}");
                return false;
            }
        }

        private async Task<bool> SaveScanRateAsync(Tuple<string, double> scanRate)
        {
            try
            {
                using (var conn = new NpgsqlConnection(_connectionString))
                {
                    await conn.OpenAsync();

                    using var cmd = new NpgsqlCommand(@"UPDATE orderbooks SET PrcScanRate = @scrate WHERE symbol=@symbol", conn);

                    cmd.Parameters.AddWithValue("@symbol", scanRate.Item1);
                    cmd.Parameters.AddWithValue("@scrate", scanRate.Item2);
                    await cmd.ExecuteNonQueryAsync();
                    return true;
                }
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Postgres DB Error on saving price scan rate: {ex.Message}");
                return false;
            }
        }


        public List<PairDef> GetPairList()
        {
            List<PairDef> results = new List<PairDef>();

            try
            {
                using (var _connection = new NpgsqlConnection(_connectionString))
                {
                    _connection.Open();
                    using var cmd = _connection.CreateCommand();
                    {
                        cmd.CommandText = "SELECT * FROM pairs WHERE Deleted = 0";
                        using (var reader = cmd.ExecuteReader())
                        {
                            while (reader.Read())
                            {
                                results.Add(new PairDef()
                                {
                                    PairID = DBUtilSQLT.ReadLong(reader["pairid"]),
                                    SpotOBookID = DBUtilSQLT.ReadLong(reader["spotobookid"]),
                                    SpotSymbol = DBUtilSQLT.ReadString(reader["spotsymbol"]),
                                    FutureOBookID = DBUtilSQLT.ReadLong(reader["futureobookid"]),
                                    FutureExpireDate = DBUtilSQLT.ReadDate(reader["futureexpiredate"]),
                                    FutureSymbol = DBUtilSQLT.ReadString(reader["futuresymbol"]),
                                    PairType = DBUtilSQLT.ReadLong(reader["pairtype"]),
                                    Deleted = DBUtilSQLT.ReadLong(reader["deleted"]),
                                });
                            }
                        }
                    }

                    return results;
                }
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"DB Error on getting pairs: {ex.Message}");
                return null;
            }
        }

        public List<BIST_Order> GetOrders()
        {
            List<BIST_Order> results = new List<BIST_Order>();

            try
            {
                using (var _connection = new NpgsqlConnection(_connectionString))
                {
                    _connection.Open();
                    using var cmd = _connection.CreateCommand();
                    {
                        cmd.CommandText = "select * from bist_orders bo where bo.\"timestamp\" >= CURRENT_DATE;";
                        using (var reader = cmd.ExecuteReader())
                        {
                            while (reader.Read())
                            {
                                results.Add(new BIST_Order()
                                {
                                    OrderBookID = DBUtilSQLT.ReadLong(reader["orderbookid"]),
                                    Symbol = DBUtilSQLT.ReadString(reader["symbol"]),
                                    OrderToken = DBUtilSQLT.ReadString(reader["ordertoken"]),
                                    OrigOrderToken = DBUtilSQLT.ReadString(reader["origordertoken"]),
                                    Channel = DBUtilSQLT.ReadString(reader["channel"]),
                                    TicketID = DBUtilSQLT.ReadLong(reader["ticketid"]),
                                    OrderID = DBUtilSQLT.ReadLong(reader["orderid"]),
                                    Side = DBUtilSQLT.ReadString(reader["side"]),
                                    Quantity = DBUtilSQLT.ReadLong(reader["quantity"]),
                                    LeavesQty = DBUtilSQLT.ReadLong(reader["leavesqty"]),
                                    Price = (decimal)DBUtilSQLT.ReadDouble(reader["price"]),
                                    AccountID = DBUtilSQLT.ReadLong(reader["accountid"]),
                                    OrderStatus = DBUtilSQLT.ReadString(reader["orderstatus"]),
                                    Description = DBUtilSQLT.ReadString(reader["description"]),
                                    CancelReason = DBUtilSQLT.ReadLong(reader["cancelreason"])
                                });
                            }
                        }
                    }

                    return results;
                }
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"DB Error on getting BIST_Orders: {ex.Message}");
                Console.WriteLine(ex.Message);
                return null;
            }
        }

        public List<OrderBookDef> GetOrderBooks()
        {
            List<OrderBookDef> result = new List<OrderBookDef>();
            using (var _connection = new NpgsqlConnection(_connectionString))
            {
                _connection.Open();
                using var cmd = _connection.CreateCommand();
                cmd.CommandText = "SELECT * FROM orderbooks ORDER BY symbol";
                using var reader = cmd.ExecuteReader();
                while (reader.Read())
                {
                    OrderBookDef book = new OrderBookDef()
                    {
                        OrderBookID = DBUtilSQLT.ReadLong(reader["orderbookid"]),
                        LongName = DBUtilSQLT.ReadString(reader["longname"]),
                        Symbol = DBUtilSQLT.ReadString(reader["symbol"]),
                        ExpireDate = DBUtilSQLT.ReadDate(reader["expiredate"]),
                        Product = DBUtilSQLT.ReadLong(reader["product"]),
                        DecimalInPrice = DBUtilSQLT.ReadLong(reader["decimalinprice"]),
                        IsSpreadTicker = DBUtilSQLT.ReadLong(reader["isspreadticker"]) == 1,
                        ContractSize = DBUtilSQLT.ReadLong(reader["contractsize"]),
                    };

                    result.Add(book);
                }
            }
            return result;
        }

        public List<AccountDef> GetAccounts()
        {
            List<AccountDef> result = new List<AccountDef>();
            using (var _connection = new NpgsqlConnection(_connectionString))
            {
                _connection.Open();
                using var cmd = _connection.CreateCommand();
                cmd.CommandText = "SELECT * FROM accounts WHERE isactive = 1 ORDER BY accountid";
                using var reader = cmd.ExecuteReader();
                while (reader.Read())
                {
                    AccountDef acc = new AccountDef()
                    {
                        AccountID = DBUtilSQLT.ReadLong(reader["accountid"]),
                        AccountName = DBUtilSQLT.ReadString(reader["accountname"]),
                    };

                    result.Add(acc);
                }
            }
            return result;
        }


        public List<BaseTicket> GetTickets()
        {
            List<BaseTicket> tickets = new List<BaseTicket>();

            string commandText = $"SELECT * FROM tickets WHERE to_char(timestamp, 'YYYY-MM-DD') = to_char(CURRENT_DATE, 'YYYY-MM-DD')";
            try
            {
                using (var _connection = new NpgsqlConnection(_connectionString))
                {
                    _connection.Open();

                    try
                    {
                        using var cmd = _connection.CreateCommand();

                        cmd.CommandText = commandText;
                        using var reader = cmd.ExecuteReader();
                        while (reader.Read())
                        {
                            BaseTicket ticket = new BaseTicket()
                            {
                                TicketID = DBUtilSQLT.ReadLong(reader["ticketid"]),
                                AccountID = DBUtilSQLT.ReadLong(reader["accountid"]),
                                PairID = DBUtilSQLT.ReadLong(reader["pairid"]),
                                Ticker = DBUtilSQLT.ReadString(reader["ticker"]),
                                Side = DBUtilSQLT.ReadString(reader["side"]),
                                Quantity = DBUtilSQLT.ReadLong(reader["quantity"]),
                                CumQty = DBUtilSQLT.ReadLong(reader["cumqty"]),
                                LeavesQty = DBUtilSQLT.ReadLong(reader["leavesqty"]),
                                Spread = DBUtilSQLT.ReadDouble(reader["spread"]),
                                AvgSpread = DBUtilSQLT.ReadDouble(reader["avgspread"]),
                                TimeStamp = DBUtilSQLT.ReadDate(reader["timestamp"]),
                                Status = DBUtilSQLT.ReadString(reader["status"]),
                                Owner = DBUtilSQLT.ReadString(reader["owner"]),
                                Reason = DBUtilSQLT.ReadString(reader["reason"]),
                                ExecType = (ExecutionType)DBUtilSQLT.ReadLong(reader["exectype"]),
                            };
                            tickets.Add(ticket);
                        }
                    }
                    finally
                    {

                    }
                    return tickets;
                }
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", "DB Error on GetTickets : " + ex.Message);
                return null;
            }
        }
        private async Task InsertSymbolClosedPosAsync(SymbolClosedPosition pos)
        {
            using (var _connection = new NpgsqlConnection(_connectionString))
            {
                await _connection.OpenAsync();
                string commandText = @"INSERT INTO symbolclosedpositions
                                            (market, symbol, pairid, accountid, side, openingtime, closingtime, openingprice, closingprice, qty, pl)
                                        VALUES (@market, @symbol, @pairid, @accountid, @side, @openingtime, @closingtime, @openingprice, @closingprice, @qty, @pl)";
                try
                {
                    using var command = _connection.CreateCommand();
                    command.CommandText = commandText;
                    command.Parameters.AddWithValue("@market", pos.Market);
                    command.Parameters.AddWithValue("@symbol", pos.Symbol);
                    command.Parameters.AddWithValue("@pairid", pos.PairID);
                    command.Parameters.AddWithValue("@accountid", pos.AccountID);
                    command.Parameters.AddWithValue("@side", pos.Side);
                    command.Parameters.AddWithValue("@openingtime", pos.OpeningTime);
                    command.Parameters.AddWithValue("@closingtime", pos.ClosingTime);
                    command.Parameters.AddWithValue("@openingprice", pos.OpeningPrice);
                    command.Parameters.AddWithValue("@closingprice", pos.ClosingPrice);
                    command.Parameters.AddWithValue("@qty", pos.Qty);
                    command.Parameters.AddWithValue("@pl", pos.PL);

                    await command.ExecuteScalarAsync();
                }
                catch (Exception ex)
                {
                    AppLogger.Instance.Log("ERROR", $"DB Error on InsertSymbolClosedPos: {ex.Message}");
                }
            }
        }

        private async Task UpdateSymbolOpenPosAsync(SymbolOpenPosition pos)
        {
            using (var _connection = new NpgsqlConnection(_connectionString))
            {
                await _connection.OpenAsync(); string commandText = $"UPDATE symbolopenpositions SET openquantity = @open_qty WHERE posid = @pos_id";
                try
                {
                    using var command = _connection.CreateCommand();
                    command.CommandText = commandText;
                    command.Parameters.AddWithValue("@pos_id", pos.PosID);
                    command.Parameters.AddWithValue("@open_qty", pos.OpenQuantity);
                    await command.ExecuteNonQueryAsync();
                }
                catch (Exception ex)
                {
                    AppLogger.Instance.Log("ERROR", $"DB Error on SaveLastID: {ex.Message}");
                }
            }
        }

        private async Task DeletePairOpenPosAsync(string pos_id)
        {
            using (var _connection = new NpgsqlConnection(_connectionString))
            {
                await _connection.OpenAsync();
                string commandText = $"DELETE FROM pairopenpositions WHERE posid = @pos_id";
                try
                {
                    using var command = _connection.CreateCommand();
                    command.CommandText = commandText;
                    command.Parameters.AddWithValue("@pos_id", pos_id);

                    await command.ExecuteNonQueryAsync();
                }
                catch (Exception ex)
                {
                    AppLogger.Instance.Log("ERROR", $"DB Error on DeletePairOpenPosAsync: {ex.Message}");
                }
            }
        }

        private async Task DeleteSymbolOpenPosAsync(string pos_id)
        {
            using (var _connection = new NpgsqlConnection(_connectionString))
            {
                await _connection.OpenAsync();
                string commandText = $"DELETE FROM symbolopenpositions WHERE posid = @pos_id";
                try
                {
                    using var command = _connection.CreateCommand();
                    command.CommandText = commandText;
                    command.Parameters.AddWithValue("@pos_id", pos_id);

                    await command.ExecuteNonQueryAsync();
                }
                catch (Exception ex)
                {
                    AppLogger.Instance.Log("ERROR", $"DB Error on DeleteSymbolOpenPos: {ex.Message}");
                }
            }
        }

        private async Task InsertSymbolOpenPosAsync(SymbolOpenPosition pos)
        {
            using (var _connection = new NpgsqlConnection(_connectionString))
            {
                await _connection.OpenAsync();
                string commandText = @"INSERT INTO symbolopenpositions
                                            (posid, market, symbol, accountid, openingtime, openingprice, side, qty, openquantity, contractsize)
                                        VALUES (@posid, @market, @symbol, @accountid, @openingtime, @openingprice, @side, @qty, @openquantity, @contractsize)
                                        ON CONFLICT (posid) DO NOTHING";
                try
                {
                    using var command = _connection.CreateCommand();
                    command.CommandText = commandText;
                    command.Parameters.AddWithValue("@posid", pos.PosID);
                    command.Parameters.AddWithValue("@market", pos.Market);
                    command.Parameters.AddWithValue("@symbol", pos.Symbol);
                    command.Parameters.AddWithValue("@accountid", pos.AccountID);
                    command.Parameters.AddWithValue("@openingtime", pos.OpeningTime);
                    command.Parameters.AddWithValue("@openingprice", pos.OpeningPrice);
                    command.Parameters.AddWithValue("@qty", pos.Qty);
                    command.Parameters.AddWithValue("@side", pos.Side);
                    command.Parameters.AddWithValue("@openquantity", pos.OpenQuantity);
                    command.Parameters.AddWithValue("@contractsize", pos.ContractSize);

                    await command.ExecuteNonQueryAsync();
                }
                catch (Exception ex)
                {
                    AppLogger.Instance.Log("ERROR", $"DB Error on InsertSymbolOpenPos: {ex.Message}");
                }
            }
        }

        public void InsertBulletin(DateTime bulletin_date, string symbol, string market, double closing_price)
        {

            using (var _connection = new NpgsqlConnection(_connectionString))
            {
                _connection.Open();

                // ON CONFLICT ile duplicate kayıtları önleyen INSERT
                string commandText = @"INSERT INTO public.bulletins 
                                    (bulletin_date, market, symbol, closing_price)
                                VALUES (@bulletin_date, @market, @symbol, @closing_price)
                                ON CONFLICT (bulletin_date, market, symbol) 
                                DO UPDATE SET 
                                    closing_price = EXCLUDED.closing_price";

                try
                {
                    using var command = _connection.CreateCommand();
                    command.CommandText = commandText;
                    command.Parameters.AddWithValue("@bulletin_date", bulletin_date);
                    command.Parameters.AddWithValue("@market", market ?? (object)DBNull.Value);
                    command.Parameters.AddWithValue("@symbol", symbol);
                    command.Parameters.AddWithValue("@closing_price", closing_price);

                    command.ExecuteNonQuery();
                }
                catch (Exception ex)
                {
                    AppLogger.Instance.Log("ERROR", $"DB Error on InsertBulletin: {ex.Message}");
                }
            }
        }

        private async Task SaveJobAsync(BotJob bot)
        {
            using (var _connection = new NpgsqlConnection(_connectionString))
            {
                await _connection.OpenAsync();
                string commandText = @"INSERT INTO bots 
                                (bot_id, bot_type, account_id, bot_name, owner, status, parameters, report)
                                VALUES (@bot_id, @bot_type, @account_id, @bot_name, @owner, @status, @parameters, @report)
                                ON CONFLICT (bot_id) 
                                DO UPDATE SET
                                    bot_type = EXCLUDED.bot_type,
                                    account_id = EXCLUDED.account_id,
                                    bot_name = EXCLUDED.bot_name,
                                    owner = EXCLUDED.owner,
                                    status = EXCLUDED.status,
                                    parameters = EXCLUDED.parameters,
                                    report = EXCLUDED.report";
                try
                {
                    using var command = _connection.CreateCommand();
                    command.CommandText = commandText;
                    command.Parameters.AddWithValue("@bot_id", bot.JobID);
                    command.Parameters.AddWithValue("@bot_type", bot.JobType ?? (object)DBNull.Value);
                    command.Parameters.AddWithValue("@account_id", bot.AccountID);
                    command.Parameters.AddWithValue("@bot_name", bot.JobName ?? (object)DBNull.Value);
                    command.Parameters.AddWithValue("@owner", bot.Owner ?? (object)DBNull.Value);
                    command.Parameters.AddWithValue("@status", bot.Status ?? (object)DBNull.Value);
                    // JSON parametreler için tip belirtimi
                    var parametersParam = command.Parameters.Add("@parameters", NpgsqlTypes.NpgsqlDbType.Json);
                    parametersParam.Value = bot.Parameters ?? (object)DBNull.Value;

                    var reportParam = command.Parameters.Add("@report", NpgsqlTypes.NpgsqlDbType.Json);
                    reportParam.Value = bot.Report ?? (object)DBNull.Value;

                    await command.ExecuteNonQueryAsync();
                }
                catch (Exception ex)
                {
                    AppLogger.Instance.Log("ERROR", $"DB Error on UpsertBotAsync: {ex.Message}");
                }
            }
        }
        private async Task SaveLastIDAsync(string id_name, long lastID)
        {
            string commandText = $"UPDATE ids SET last_id = @id WHERE id_name = '{id_name}'";
            try
            {
                using (var _connection = new NpgsqlConnection(_connectionString))
                {
                    await _connection.OpenAsync();
                    using var command = _connection.CreateCommand();
                    command.CommandText = commandText;
                    command.Parameters.AddWithValue("@id", lastID);
                    await command.ExecuteNonQueryAsync();
                }
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"DB Error on SaveLastID: {ex.Message}");
            }
        }

        private async Task InsertPairOpenPosAsync(PairOpenPosition pos)
        {
            using (var _connection = new NpgsqlConnection(_connectionString))
            {
                await _connection.OpenAsync();
                string commandText = @"INSERT INTO pairopenpositions 
                                        (posid, pairid, ticketid, openingtime, openingprice, side, qty, openquantity)
                                        VALUES (@posid, @pairid, @ticketid, @openingtime, @openingprice, @side, @qty, @openquantity)";
                try
                {
                    using var command = _connection.CreateCommand();
                    command.CommandText = commandText;
                    command.Parameters.AddWithValue("@posid", pos.PosID);
                    command.Parameters.AddWithValue("@pairid", pos.PairID);
                    command.Parameters.AddWithValue("@ticketid", pos.TicketID);
                    command.Parameters.AddWithValue("@openingtime", pos.OpeningTime);
                    command.Parameters.AddWithValue("@openingprice", pos.OpeningPrice);
                    command.Parameters.AddWithValue("@qty", pos.Qty);
                    command.Parameters.AddWithValue("@side", pos.Side);
                    command.Parameters.AddWithValue("@openquantity", pos.OpenQuantity);

                    await command.ExecuteNonQueryAsync();
                }
                catch (Exception ex)
                {
                    AppLogger.Instance.Log("ERROR", $"DB Error on InsertPairOpenPosAsync: {ex.Message}");
                }
            }
        }

        public async Task SaveStopOrderAsync(SpreadGW.Engine.StopOrderInfo stopOrder)
        {
            using (var _connection = new NpgsqlConnection(_connectionString))
            {
                await _connection.OpenAsync();
                string commandText = @"INSERT INTO stop_orders 
                                (stop_order_id, orderbook_id, side, qty, rule_type, rule_value, status, account_id, create_date)
                                VALUES (@stop_order_id, @orderbook_id, @side, @qty, @rule_type, @rule_value, @status, @account_id, @create_date)
                                ON CONFLICT (stop_order_id) 
                                DO UPDATE SET
                                    orderbook_id = EXCLUDED.orderbook_id,
                                    side = EXCLUDED.side,
                                    qty = EXCLUDED.qty,
                                    rule_type = EXCLUDED.rule_type,
                                    rule_value = EXCLUDED.rule_value,
                                    status = EXCLUDED.status,
                                    account_id = EXCLUDED.account_id";
                try
                {
                    using var command = _connection.CreateCommand();
                    command.CommandText = commandText;
                    command.Parameters.AddWithValue("@stop_order_id", stopOrder.StopOrderId);
                    command.Parameters.AddWithValue("@orderbook_id", stopOrder.OrderbookId);
                    command.Parameters.AddWithValue("@side", stopOrder.Side ?? (object)DBNull.Value);
                    command.Parameters.AddWithValue("@qty", stopOrder.Qty);
                    command.Parameters.AddWithValue("@rule_type", stopOrder.RuleType);
                    command.Parameters.AddWithValue("@rule_value", stopOrder.RuleValue);
                    command.Parameters.AddWithValue("@status", stopOrder.Status);
                    command.Parameters.AddWithValue("@account_id", stopOrder.AccountId);
                    command.Parameters.AddWithValue("@create_date", DateTime.Now.Date);

                    await command.ExecuteNonQueryAsync();
                }
                catch (Exception ex)
                {
                    AppLogger.Instance.Log("ERROR", $"DB Error on SaveStopOrderAsync: {ex.Message}");
                }
            }
        }

        private async Task UpdatePairOpenPosAsync(PairOpenPosition pos)
        {
            using (var _connection = new NpgsqlConnection(_connectionString))
            {
                await _connection.OpenAsync(); string commandText = $"UPDATE pairopenpositions SET openquantity = @open_qty WHERE posid = @pos_id";
                try
                {
                    using var command = _connection.CreateCommand();
                    command.CommandText = commandText;
                    command.Parameters.AddWithValue("@pos_id", pos.PosID);
                    command.Parameters.AddWithValue("@open_qty", pos.OpenQuantity);
                    await command.ExecuteNonQueryAsync();
                }
                catch (Exception ex)
                {
                    AppLogger.Instance.Log("ERROR", $"DB Error on update PairOpenPositions: {ex.Message}");
                }
            }
        }



        public void InsertPairOpenPos(PairOpenPosition opos)
        {
            DBQueueItem item = new();
            item.ItemType = QueueItemType.InsertPairOpenPos;
            item.Item = opos;
            EnqueueWrite(item);
        }

        public void InsertPairClosedPos(PairClosedPosition cpos)
        {
            DBQueueItem item = new();
            item.ItemType = QueueItemType.InsertPairClosedPos;
            item.Item = cpos;
            EnqueueWrite(item);
        }

        public void InsertSymbolOpenPos(SymbolOpenPosition pos)
        {
            DBQueueItem item = new();
            item.ItemType = QueueItemType.InsertSymbolOpenPos;
            item.Item = pos;
            EnqueueWrite(item);
        }
        public void InsertSymbolClosedPos(SymbolClosedPosition pos)
        {
            DBQueueItem item = new();
            item.ItemType = QueueItemType.InsertSymbolClosedPos;
            item.Item = pos;
            EnqueueWrite(item);
            // EnqueueWrite(new DBQueueItem(QueueItemType.InsertSymbolClosedPos, pos));
        }
        public void SaveOrder(BIST_Order ord)
        {
            DBQueueItem item = new();
            item.ItemType = QueueItemType.SaveOrder;
            item.Item = ord;
            EnqueueWrite(item);
        }
        public void SaveExecution(BIST_Execution tra)
        {
            DBQueueItem item = new();
            item.ItemType = QueueItemType.SaveExecution;
            item.Item = tra;
            EnqueueWrite(item);
        }
        public void SaveTicket(BaseTicket ticket)
        {
            DBQueueItem item = new();
            item.ItemType = QueueItemType.SaveTicket;
            item.Item = ticket;
            EnqueueWrite(item);
        }

        public void SavePairPosition(PairPosition pos)
        {
            DBQueueItem item = new();
            item.ItemType = QueueItemType.SavePairPosition;
            item.Item = pos;
            EnqueueWrite(item);
            //  EnqueueWrite(new DBQueueItem(QueueItemType.SavePairPosition, pos));
        }

        public void UpdateSymbolOpenPos(SymbolOpenPosition pos)
        {
            DBQueueItem item = new();
            item.ItemType = QueueItemType.UpdateSymbolOpenPos;
            item.Item = pos;
            EnqueueWrite(item);
            //EnqueueWrite(new DBQueueItem(QueueItemType.UpdateSymbolOpenPos, pos));
        }
        public void DeleteSymbolOpenPos(string pos_id)
        {
            DBQueueItem item = new();
            item.ItemType = QueueItemType.DeleteSymbolOpenPos;
            item.Item = pos_id;
            EnqueueWrite(item);
        }
        public void DeletePairOpenPos(string pos_id)
        {
            DBQueueItem item = new();
            item.ItemType = QueueItemType.DeletePairOpenPos;
            item.Item = pos_id;
            EnqueueWrite(item);
        }

        internal void UpdatePairOpenPos(PairOpenPosition pairOpenPosition)
        {
            DBQueueItem item = new();
            item.ItemType = QueueItemType.UpdatePairOpenPos;
            item.Item = pairOpenPosition;
            EnqueueWrite(item);
        }

        internal void UpdateJob(BotJob job)
        {
            DBQueueItem item = new();
            item.ItemType = QueueItemType.SaveBotJob;
            item.Item = job;
            EnqueueWrite(item);
        }

        internal void SaveScanRate(Tuple<string, double> scanRate)
        {
            DBQueueItem item = new();
            item.ItemType = QueueItemType.SaveScanRate;
            item.Item = scanRate;
            EnqueueWrite(item);
        }

        internal List<PairPosition> GetPositions(long AccountID)
        {
            List<PairPosition> positions = new List<PairPosition>();

            string commandText = $"SELECT * FROM pairpositions WHERE accountid = {AccountID}";
            try
            {
                using (var _connection = new NpgsqlConnection(_connectionString))
                {
                    _connection.Open();
                    using var cmd = _connection.CreateCommand();
                    cmd.CommandText = commandText;

                    using var reader = cmd.ExecuteReader();
                    try
                    {
                        while (reader.Read())
                        {
                            PairPosition pos = new PairPosition()
                            {
                                AccountID = DBUtilSQLT.ReadLong(reader["accountID"]),
                                PairID = DBUtilSQLT.ReadLong(reader["pairID"]),
                                Future_Quantity = DBUtilSQLT.ReadLong(reader["future_quantity"]),
                                Spot_Quantity = DBUtilSQLT.ReadLong(reader["spot_quantity"]),
                                AvgSpread = DBUtilSQLT.ReadDouble(reader["avgspread"]),
                                // Okunmazsa sonraki kayıtta 0 ile ezilir
                                AdjAvgSpread = DBUtilSQLT.ReadDouble(reader["adjavgspread"]),
                            };
                            positions.Add(pos);
                        }
                    }
                    finally
                    {
                        if (!reader.IsClosed)
                            reader.Close();
                    }
                    return positions;
                }
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"DB Error on GetPositions: {ex.Message}");
                return null;
            }
        }

        /// <summary>
        /// Hesabın pair'e bağlı tüm gerçekleşmeleri, zaman sırasıyla (bacak ortalamalarını
        /// yeniden kurmak için). Hata olursa null.
        /// </summary>
        internal List<PairExecutionRow> GetPairExecutions(long accountId)
        {
            try
            {
                using var conn = new NpgsqlConnection(_connectionString);
                conn.Open();
                using var cmd = new NpgsqlCommand(@"
                    SELECT id, pairid, coalesce(symbol, ''), coalesce(market, ''), coalesce(side, ''), qty, price, timestamp,
                           coalesce(ordertoken, '')
                    FROM bist_executions
                    WHERE accountid = @acc AND pairid > 0
                    ORDER BY timestamp, id", conn);
                cmd.Parameters.AddWithValue("@acc", accountId);
                return ReadExecutionRows(cmd);
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"DB Error on GetPairExecutions: {ex.Message}");
                return null;
            }
        }

        /// <summary>
        /// Verilen sembollerde hiçbir pair'e bağlanmamış (ladder / elle emir) gerçekleşmeler, yeniden eskiye.
        /// </summary>
        internal List<PairExecutionRow> GetUnassignedExecutions(long accountId, string[] symbols, DateTime since)
        {
            using var conn = new NpgsqlConnection(_connectionString);
            conn.Open();
            using var cmd = new NpgsqlCommand(@"
                SELECT id, coalesce(pairid, 0), coalesce(symbol, ''), coalesce(market, ''), coalesce(side, ''), qty, price, timestamp,
                       coalesce(ordertoken, '')
                FROM bist_executions
                WHERE accountid = @acc AND coalesce(pairid, 0) = 0 AND symbol = ANY(@syms) AND timestamp >= @since
                ORDER BY timestamp DESC, id DESC
                LIMIT 500", conn);
            cmd.Parameters.AddWithValue("@acc", accountId);
            cmd.Parameters.AddWithValue("@syms", symbols);
            cmd.Parameters.AddWithValue("@since", since);
            return ReadExecutionRows(cmd);
        }

        /// <summary>
        /// Seçilen gerçekleşmeleri pair'e bağlar. Yalnızca hâlâ bağlanmamış ve pair'in sembollerinden
        /// olanlar güncellenir; aynı gerçekleşme iki kez bağlanamaz. Güncellenen satırlar döner.
        /// </summary>
        internal List<PairExecutionRow> AssignExecutionsToPair(long accountId, long pairId, long[] ids, string[] symbols)
        {
            using var conn = new NpgsqlConnection(_connectionString);
            conn.Open();
            using var cmd = new NpgsqlCommand(@"
                UPDATE bist_executions SET pairid = @pair
                WHERE id = ANY(@ids) AND accountid = @acc AND coalesce(pairid, 0) = 0 AND symbol = ANY(@syms)
                RETURNING id, pairid, coalesce(symbol, ''), coalesce(market, ''), coalesce(side, ''), qty, price, timestamp,
                          coalesce(ordertoken, '')", conn);
            cmd.Parameters.AddWithValue("@pair", pairId);
            cmd.Parameters.AddWithValue("@ids", ids);
            cmd.Parameters.AddWithValue("@acc", accountId);
            cmd.Parameters.AddWithValue("@syms", symbols);
            return ReadExecutionRows(cmd);
        }

        /// <summary>Pair tanımı; vadesi geçmiş ve silinmiş pair'ler dahil (açık pozisyonu kalmış olabilir).</summary>
        internal PairDef GetPairDefAny(long pairId)
        {
            using var conn = new NpgsqlConnection(_connectionString);
            conn.Open();
            using var cmd = new NpgsqlCommand(
                "SELECT pairid, coalesce(pairtype, 0), coalesce(spotsymbol, ''), coalesce(futuresymbol, '') FROM pairs WHERE pairid = @pair", conn);
            cmd.Parameters.AddWithValue("@pair", pairId);
            using var r = cmd.ExecuteReader();
            if (!r.Read())
                return null;
            return new PairDef
            {
                PairID = r.GetInt64(0),
                PairType = Convert.ToInt64(r.GetValue(1)),
                SpotSymbol = r.GetString(2),
                FutureSymbol = r.GetString(3),
            };
        }

        private static List<PairExecutionRow> ReadExecutionRows(NpgsqlCommand cmd)
        {
            var list = new List<PairExecutionRow>();
            using var r = cmd.ExecuteReader();
            while (r.Read())
            {
                list.Add(new PairExecutionRow(
                    r.GetInt64(0), Convert.ToInt64(r.GetValue(1)), r.GetString(2), r.GetString(3), r.GetString(4),
                    Convert.ToInt64(r.GetValue(5)), Convert.ToDecimal(r.GetValue(6)), r.GetDateTime(7), r.GetString(8)));
            }
            return list;
        }

        internal List<BIST_Execution> GetExecutions(long accountID)
        {
            List<BIST_Execution> positions = new List<BIST_Execution>();

            string commandText = $"SELECT * FROM bist_executions WHERE accountid = {accountID} ORDER BY timestamp DESC";
            try
            {
                using (var _connection = new NpgsqlConnection(_connectionString))
                {
                    _connection.Open();
                    using var cmd = _connection.CreateCommand();
                    cmd.CommandText = commandText;

                    using var reader = cmd.ExecuteReader();
                    try
                    {
                        while (reader.Read())
                        {
                            BIST_Execution pos = new BIST_Execution()
                            {
                                Market = DBUtilSQLT.ReadString(reader["market"]),
                                //   ContractSize = DBUtilSQLT.ReadLong(reader["ContractSize"]),
                                OrderToken = DBUtilSQLT.ReadString(reader["ordertoken"]),
                                //  OrderID = DBUtilSQLT.ReadString(reader["OrderID"]),
                                AccountID = DBUtilSQLT.ReadLong(reader["accountid"]),
                                OrderBookID = DBUtilSQLT.ReadLong(reader["orderbookid"]),
                                TicketID = DBUtilSQLT.ReadLong(reader["ticketid"]),
                                PairID = DBUtilSQLT.ReadLong(reader["pairid"]),
                                Symbol = DBUtilSQLT.ReadString(reader["symbol"]),
                                Qty = DBUtilSQLT.ReadLong(reader["qty"]),
                                Price = (decimal)DBUtilSQLT.ReadDouble(reader["price"]),
                                MatchID = DBUtilSQLT.ReadString(reader["matchid"]),
                                TimeStamp = DBUtilSQLT.ReadDate(reader["timestamp"]),
                                Side = DBUtilSQLT.ReadString(reader["side"]),
                            };
                            positions.Add(pos);
                        }
                    }
                    finally
                    {
                        if (!reader.IsClosed)
                            reader.Close();
                    }
                    return positions;
                }
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"DB Error on GetExecutions: {ex.Message}");
                return null;
            }
        }

        /// <summary>
        /// Son 7 günün gerçekleşme anahtarları (ordertoken, matchid); tablodaki tekil anahtarla aynı.
        /// Gateway açılışında, engine'in tekrar gönderdiği gerçekleşmeleri tanımak için okunur.
        /// </summary>
        internal List<(string OrderToken, string MatchID)> GetRecentExecutionKeys()
        {
            var keys = new List<(string, string)>();
            using var conn = new NpgsqlConnection(_connectionString);
            conn.Open();
            using var cmd = new NpgsqlCommand(@"
                SELECT coalesce(ordertoken, ''), coalesce(matchid, '')
                FROM bist_executions WHERE timestamp >= CURRENT_DATE - 7", conn);
            using var r = cmd.ExecuteReader();
            while (r.Read())
                keys.Add((r.GetString(0), r.GetString(1)));
            return keys;
        }

        // Yazma kuyrugu bosalana kadar (en fazla timeout_ms) bekler.
        private void WaitForPendingWrites(int timeout_ms)
        {
            var started = DateTime.UtcNow;
            while (!_writeQueue.IsEmpty && (DateTime.UtcNow - started).TotalMilliseconds < timeout_ms)
                Thread.Sleep(20);
        }

        internal List<SymbolOpenPosition> GetSymOpenPositions(long accountID)
        {
            List<SymbolOpenPosition> results = new List<SymbolOpenPosition>();
            string commandText = $"SELECT * FROM symbolopenpositions WHERE accountid = {accountID} ORDER BY symbol";

            try
            {
                using (var _connection = new NpgsqlConnection(_connectionString))
                {
                    _connection.Open();
                    using var command = _connection.CreateCommand();
                    command.CommandText = commandText;

                    using var reader = command.ExecuteReader();
                    while (reader.Read())
                    {
                        results.Add(new SymbolOpenPosition()
                        {
                            PosID = DBUtilSQLT.ReadString(reader["posid"]),
                            AccountID = DBUtilSQLT.ReadLong(reader["accountid"]),
                            Market = DBUtilSQLT.ReadString(reader["market"]),
                            Symbol = DBUtilSQLT.ReadString(reader["symbol"]),
                            OpeningTime = DBUtilSQLT.ReadDate(reader["openingtime"]),
                            OpeningPrice = (decimal)DBUtilSQLT.ReadDouble(reader["openingprice"]),
                            Side = DBUtilSQLT.ReadString(reader["side"]),
                            Qty = DBUtilSQLT.ReadLong(reader["qty"]),
                            OpenQuantity = DBUtilSQLT.ReadLong(reader["openquantity"]),
                            ContractSize = DBUtilSQLT.ReadLong(reader["contractsize"]),
                        });
                    }
                }
                return results;
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"DB Error on GetSymOpenPositionsAync: {ex.Message}");
                return null;
            }
        }

        internal List<PortfoyKalemi> GetLatestPortfoyKalemleri(string fonKodu)
        {
            List<PortfoyKalemi> results = new List<PortfoyKalemi>();
            string commandText = @"
                SELECT pk.rapor_id, pk.tip, pk.sembol, pk.nominal_deger, pk.birim_alis_fiyati, pk.satin_alis_tarihi, fr.rapor_tarihi
                FROM portfoy_kalemi pk
                JOIN fon_rapor fr ON fr.id = pk.rapor_id
                WHERE fr.fon_kodu = @fonkodu
                  AND fr.rapor_tarihi = (SELECT MAX(rapor_tarihi) FROM fon_rapor WHERE fon_kodu = @fonkodu)
                ORDER BY pk.tip, pk.sembol";

            try
            {
                using (var _connection = new NpgsqlConnection(_connectionString))
                {
                    _connection.Open();
                    using var command = _connection.CreateCommand();
                    command.CommandText = commandText;
                    command.Parameters.AddWithValue("@fonkodu", fonKodu);

                    using var reader = command.ExecuteReader();
                    while (reader.Read())
                    {
                        results.Add(new PortfoyKalemi()
                        {
                            RaporID = DBUtilSQLT.ReadLong(reader["rapor_id"]),
                            Tip = DBUtilSQLT.ReadString(reader["tip"]),
                            Sembol = DBUtilSQLT.ReadString(reader["sembol"]),
                            NominalDeger = DBUtilSQLT.ReadDecimal(reader["nominal_deger"]),
                            BirimAlisFiyati = DBUtilSQLT.ReadDecimal(reader["birim_alis_fiyati"]),
                            SatinAlisTarihi = DBUtilSQLT.ReadString(reader["satin_alis_tarihi"]),
                            RaporTarihi = DBUtilSQLT.ReadDate(reader["rapor_tarihi"]),
                        });
                    }
                }
                return results;
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"DB Error on GetLatestPortfoyKalemleri: {ex.Message}");
                return null;
            }
        }

        internal bool ReplaceSymbolOpenPositions(long accountId, List<SymbolOpenPosition> positions)
        {
            // Kuyrukta bekleyen lot yazimlari DELETE'ten sonra islenirse silinen lotlari geri
            // diriltir; once kuyrugun bosalmasini bekliyoruz.
            WaitForPendingWrites(5000);

            try
            {
                using (var _connection = new NpgsqlConnection(_connectionString))
                {
                    _connection.Open();
                    using var tx = _connection.BeginTransaction();

                    using (var delCmd = _connection.CreateCommand())
                    {
                        delCmd.Transaction = tx;
                        delCmd.CommandText = "DELETE FROM symbolopenpositions WHERE accountid = @accountid";
                        delCmd.Parameters.AddWithValue("@accountid", accountId);
                        delCmd.ExecuteNonQuery();
                    }

                    foreach (var pos in positions)
                    {
                        using var insCmd = _connection.CreateCommand();
                        insCmd.Transaction = tx;
                        insCmd.CommandText = @"INSERT INTO symbolopenpositions
                                                    (posid, market, symbol, accountid, openingtime, openingprice, side, qty, openquantity, contractsize)
                                                VALUES (@posid, @market, @symbol, @accountid, @openingtime, @openingprice, @side, @qty, @openquantity, @contractsize)";
                        insCmd.Parameters.AddWithValue("@posid", pos.PosID);
                        insCmd.Parameters.AddWithValue("@market", pos.Market);
                        insCmd.Parameters.AddWithValue("@symbol", pos.Symbol);
                        insCmd.Parameters.AddWithValue("@accountid", pos.AccountID);
                        insCmd.Parameters.AddWithValue("@openingtime", pos.OpeningTime);
                        insCmd.Parameters.AddWithValue("@openingprice", pos.OpeningPrice);
                        insCmd.Parameters.AddWithValue("@side", pos.Side);
                        insCmd.Parameters.AddWithValue("@qty", pos.Qty);
                        insCmd.Parameters.AddWithValue("@openquantity", pos.OpenQuantity);
                        insCmd.Parameters.AddWithValue("@contractsize", pos.ContractSize);
                        insCmd.ExecuteNonQuery();
                    }

                    tx.Commit();
                }
                return true;
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"DB Error on ReplaceSymbolOpenPositions: {ex.Message}");
                return false;
            }
        }

        internal List<SettleDate> GetSettleDates()
        {
            List<SettleDate> results = new List<SettleDate>();
            // Takas tarihi girilmemiş satırlar atlanır (vade tarihi kullanılır)
            string commandText = $"SELECT * FROM settle_dates WHERE settle_date IS NOT NULL";

            try
            {
                using (var _connection = new NpgsqlConnection(_connectionString))
                {
                    _connection.Open();
                    using var command = _connection.CreateCommand();
                    command.CommandText = commandText;

                    using var reader = command.ExecuteReader();
                    while (reader.Read())
                    {
                        results.Add(new SettleDate()
                        {
                            expire_date = DBUtilSQLT.ReadDate(reader["expire_date"]),
                            settle_date = DBUtilSQLT.ReadDate(reader["settle_date"]),
                        });
                    }
                }

                return results;
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"DB Error on GetSettleDates: {ex.Message}");
                return null;
            }
        }

        public List<PairOpenPosition> GetPairOpenPositions()
        {
            List<PairOpenPosition> result = new List<PairOpenPosition>();
            using (var _connection = new NpgsqlConnection(_connectionString))
            {
                try
                {

                    _connection.Open();
                    using var cmd = _connection.CreateCommand();
                    cmd.CommandText = "SELECT * FROM pairopenpositions Order By openingtime";
                    using var reader = cmd.ExecuteReader();
                    while (reader.Read())
                    {
                        PairOpenPosition book = new PairOpenPosition()
                        {
                            PosID = DBUtilSQLT.ReadString(reader["posid"]),
                            TicketID = DBUtilSQLT.ReadLong(reader["ticketid"]),
                            PairID = DBUtilSQLT.ReadLong(reader["pairid"]),
                            OpeningTime = DBUtilSQLT.ReadDate(reader["openingtime"]),
                            OpeningPrice = (decimal)DBUtilSQLT.ReadDouble(reader["openingprice"]),
                            Side = DBUtilSQLT.ReadString(reader["side"]),
                            Qty = DBUtilSQLT.ReadLong(reader["qty"]),
                            OpenQuantity = DBUtilSQLT.ReadLong(reader["openquantity"]),
                        };
                    }
                }
                catch (Exception ex)
                {
                    AppLogger.Instance.Log("ERROR", $"DB Error on GetPairOpenPositions: {ex.Message}");
                    return null;
                }
            }
            return result;
        }

        public bool VerifyUser(string username, string sessionId)
        {

            using (var _connection = new NpgsqlConnection(_connectionString))
            {
                _connection.Open();
                using var cmd = _connection.CreateCommand();
                cmd.CommandText = "SELECT * FROM users WHERE username = @username AND sessionid = @sessionId";
                cmd.Parameters.AddWithValue("@username", username);
                cmd.Parameters.AddWithValue("@sessionId", sessionId);
                using var reader = cmd.ExecuteReader();
                while (reader.Read())
                {
                    return true; // User found
                }
            }
            return false;
        }


        public void SaveLastID(string id_name, long lastID)
        {
            DBQueueItem item = new();
            item.ItemType = QueueItemType.SaveLastID;
            item.Item = new Tuple<string, long>(id_name, lastID);
            EnqueueWrite(item);
        }

        public void SaveStopOrder(SpreadGW.Engine.StopOrderInfo so)
        {
            DBQueueItem item = new();
            item.ItemType = QueueItemType.SaveStopOrder;
            item.Item = so;
            EnqueueWrite(item);
        }

        public long GetLastID(string id_name)
        {
            string commandText = $"SELECT * FROM ids WHERE id_name = '{id_name}' ";

            try
            {

                using (var _connection = new NpgsqlConnection(_connectionString))
                {
                    _connection.Open();
                    using var command = _connection.CreateCommand();
                    command.CommandText = commandText;


                    using var reader = command.ExecuteReader();

                    if (reader.Read())
                    {
                        return DBUtilSQLT.ReadLong(reader["last_id"]);
                    }

                }
                return 999999; // Position not found
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Error on GetLastID: {ex.Message}");
                return 999999;
            }
        }


    }
}
