using Google.FlatBuffers;
using Microsoft.Extensions.Configuration;
using Newtonsoft.Json;
using spreadgw;
using SpreadGW.ClientService;
using SpreadGW.ClientService.Incoming;
using SpreadGW.ClientService.Outgoing;
using SpreadGW.DB;
using SpreadGW.Geneks;
using SpreadGW.Geneks.Hisse;
using SpreadGW.Geneks.VIOP;
using SpreadGW.SPAN;
using SpreadGW.Pipe;
using SpreadGW.Positions;
using System.Diagnostics;
using System.Net.Sockets;
using System.Text.Json;

namespace SpreadGW
{
    public class Gateway
    {

        private FlatBufferBuilder flat_builder = new FlatBufferBuilder(1024);
        private FlatBufferBuilder _ladderBuilder = new FlatBufferBuilder(4096);
        private SpreadGW.ClientService.LadderCache _ladderCache = new SpreadGW.ClientService.LadderCache();

        private string SMS_OTP = "";
        private ClientTCPService clientTCPService = new ClientTCPService();
        //  private PipeServer pipesrv = new PipeServer();
        //  private PipeServerBin price_pipe_srv = new PipeServerBin();
        private OHLCManager ohlcManager = new OHLCManager();
        private System.Timers.Timer tmrOneSec;
        private int cntMarginSent = 30;
        private int cntPosSent = 3;
        private bool trade_received = false;

        private MBridgeClient mBridgeClient = null;

        // Mobil tarafin OP abonelikleri. ds_client ve mBridgeClient ayri thread'lerden
        // dokundugu icin erisim _mobileBookSubsLock ile korunuyor.
        private readonly HashSet<long> _mobileBookSubs = new HashSet<long>();
        private readonly object _mobileBookSubsLock = new object();

        private HashSet<string> all_executions = new HashSet<string>();
        private CancellationTokenSource cts = new CancellationTokenSource();
        private object syncExec = new object();

        private DSClient ds_client;

        /// <summary>
        /// Gateway'i başlatır. Config, web host'u tarafından (appsettings.json + appsettings.Local.json + env) sağlanır.
        /// </summary>
        public void Start(string local_ip, IConfiguration config)
        {
            AppLogger.Instance.Log("INFO", "SpreadGW Starting...");

            SpreadDB.ConnectionString = config.GetConnectionString("SpreadDB");

            AppSettings.SpreadDBPath = config["paths:SpreadDBPath"];
            AppSettings.ChartDBPath = config["paths:ChartDBPath"];
            AppSettings.DataPath = config["paths:DataPath"];
            AppSettings.TempPath = config["paths:TempPath"];

            if (config.GetSection("connections").Exists())
            {
                AppSettings.MBridgeIP = config["connections:MBridgeIP"];
                AppSettings.MBridgePort = int.Parse(config["connections:MBridgePort"]);
                AppLogger.Instance.Log("INFO", $"MBridgeIP: {AppSettings.MBridgeIP}");
                AppLogger.Instance.Log("INFO", $"MBridgePort: {AppSettings.MBridgePort}");
            }
            AppLogger.Instance.Log("INFO", $"SpreadDBPath: {AppSettings.SpreadDBPath}");
            AppLogger.Instance.Log("INFO", $"ChartDBPath: {AppSettings.ChartDBPath}");
            SpreadDB.DBPath = AppSettings.SpreadDBPath;
            ChartDB.DBPath = AppSettings.ChartDBPath;
            SymbolStore.Instance.Init();

            tmrOneSec = new System.Timers.Timer(1000);
            tmrOneSec.Elapsed += TmrOneSec_Elapsed;
            tmrOneSec.Start();

            TicketIDGenerator.Init();
            //   PositionManager.Instance.Init();
            SpreadCalculator.Instance.OnSpreadCalculated += Calculator_OnSpreadCalculated;
            var pairs = SpreadDB.Instance.GetPairList();


            PairStore.Clear();
            foreach (var pd in pairs)
                if (pd.FutureExpireDate >= DateTime.Now.Date)
                    PairStore.AddDef(pd);

            SpreadCalculator.Instance.SetPairs(pairs);

            CheckAndLoadSpanFile();

            clientTCPService.OnClientMessageReceived += ClientTCPService_OnClientMessageReceived;
            clientTCPService.LocalPort = int.TryParse(config["connections:LegacyTcpPort"], out var tcpPort) ? tcpPort : 2727;
            _ = clientTCPService.StartAsync(local_ip);

            var acc_defs = SpreadDB.Instance.GetAccounts();
            foreach (var def in acc_defs)
            {
                Account acc = new Account(def.AccountID);
                acc.AccountName = def.AccountName;
                AccountManager.Instance.AddAccount(acc);
                acc.StartSpotWeb();
                SendMarginInfo(acc);
            }
            CheckOfflineMessages();

            ds_client = new DSClient(config["connections:EngineSocket"] ?? "/tmp/my_gateway_socket");
            ds_client.OnMarketData += OnMarketDataUpdate;
            ds_client.OnTicketChanged += Pipesrv_OnTicketChange;
            ds_client.OnMarketTime += Pipesrv_OnMarketTime;
            ds_client.OnExchangeOrder += Pipesrv_OnExchangeOrderUpdate;
            ds_client.OnExchangeExecution += Pipesrv_OnExecution;
            ds_client.OnJobChanged += Pipesrv_OnJobChanged;
            ds_client.OnStopOrderChanged += Pipesrv_OnStopOrderChanged;
            ds_client.OnLadderSnapshot += OnLadderSnapshotReceived;
            ds_client.OnLadderDelta += OnLadderDeltaReceived;

            _ = ds_client.ConnectWithRetryAsync();

            BulletinManager.DownloadPrevCloseBulletins();

            if (!string.IsNullOrEmpty(AppSettings.MBridgeIP))
            {
                AppLogger.Instance.Log("INFO", $"Connecting to MBridge at {AppSettings.MBridgeIP}:{AppSettings.MBridgePort}...");
                mBridgeClient = new MBridgeClient(AppSettings.MBridgeIP, AppSettings.MBridgePort, "929419402384029502938402938425SFSFDGG£x", true);
                mBridgeClient.Handlers["NT"] = HandleMobile_NewTicket;
                mBridgeClient.Handlers["UT"] = HandleMobile_TicketUpdate;
                mBridgeClient.Handlers["CT"] = HandleMobile_TicketCancel;
                mBridgeClient.Handlers["NO"] = HandleMobile_ManualOrder;
                mBridgeClient.Handlers["CO"] = HandleMobile_CancelManualOrder;
                mBridgeClient.Handlers["UO"] = HandleMobile_UpdateManualOrder;
                mBridgeClient.Handlers["SOP"] = HandleMobile_SubscribeBookPrice;
                mBridgeClient.Authenticated += onBridgeClient_Authenticated;
                _ = mBridgeClient.ConnectAsync();
            }
        }

        private async Task HandleMobile_SubscribeBookPrice(JsonElement element)
        {
            MCSubscribeBookPrice req = JsonConvert.DeserializeObject<MCSubscribeBookPrice>(element.GetRawText());
            if (req == null || req.orderbook_id == 0)
                return;

            if (req.action == "subscribe")
            {
                lock (_mobileBookSubsLock)
                    _mobileBookSubs.Add(req.orderbook_id);

                // Abonelik anindaki fiyati hemen gonder; sonraki tick'i beklemesin.
                var sym = SymbolStore.Instance.GetSymbolByOrderBookID(req.orderbook_id);
                if (sym != null && mBridgeClient != null)
                    mBridgeClient.SendBookPrice(sym.OrderBookID, sym.Bid, sym.Ask);
            }
            else if (req.action == "unsubscribe")
            {
                lock (_mobileBookSubsLock)
                    _mobileBookSubs.Remove(req.orderbook_id);
            }
        }

        private async Task HandleMobile_CancelManualOrder(JsonElement element)
        {
            MCCancelOrder req = JsonConvert.DeserializeObject<MCCancelOrder>(element.GetRawText());
            Process_Mobile_CancelManualOrder(req);
        }
        private async Task Process_Mobile_CancelManualOrder(MCCancelOrder? req)
        {
            flat_builder.Clear();

            var cancel_manual_ord_offset = CancelBistOrder.CreateCancelBistOrder(
                flat_builder,
                req.account_id,
                flat_builder.CreateString(req.order_token),
                flat_builder.CreateString(req.channel)
              );

            Envelope.StartEnvelope(flat_builder);

            Envelope.AddContentType(flat_builder, MessageContent.CancelBistOrder);
            Envelope.AddContent(flat_builder, cancel_manual_ord_offset.Value);
            var envelopeOffset = Envelope.EndEnvelope(flat_builder);

            flat_builder.Finish(envelopeOffset.Value); // root_type Envelope

            try
            {
                await ds_client.SendAsync(flat_builder.SizedByteArray());
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Error sending cancel manual order: {ex.Message}");
                // Handle the error, e.g., log it or notify the user
            }
        }
        private async Task HandleMobile_UpdateManualOrder(JsonElement element)
        {
            MCUpdateOrder req = JsonConvert.DeserializeObject<MCUpdateOrder>(element.GetRawText());
            Process_Mobile_UpdateManualOrder(req);
        }

        private async Task Process_Mobile_UpdateManualOrder(MCUpdateOrder? req)
        {
            if (req == null || string.IsNullOrEmpty(req.order_token))
                return;

            flat_builder.Clear();

            var replace_order_off = ReplaceBistOrder.CreateReplaceBistOrder(
                flat_builder,
                req.account_id,
                flat_builder.CreateString(req.order_token),
                req.orderbook_id,
                flat_builder.CreateString(req.channel ?? ""),
                flat_builder.CreateString(req.side ?? ""),
                (long)Math.Round(req.price),
                req.quantity
              );

            Envelope.StartEnvelope(flat_builder);

            Envelope.AddContentType(flat_builder, MessageContent.ReplaceBistOrder);
            Envelope.AddContent(flat_builder, replace_order_off.Value);
            var envelopeOffset = Envelope.EndEnvelope(flat_builder);

            flat_builder.Finish(envelopeOffset.Value); // root_type Envelope

            try
            {
                await ds_client.SendAsync(flat_builder.SizedByteArray());
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Error sending mobile replace order: {ex.Message}");
            }
        }

        private async Task HandleMobile_ManualOrder(JsonElement element)
        {
            MCManualOrder req = JsonConvert.DeserializeObject<MCManualOrder>(element.GetRawText());
            Process_Mobile_ManualOrder(req);
        }

        private async Task Process_Mobile_ManualOrder(MCManualOrder? req)
        {
            flat_builder.Clear();

            var manual_ord_offset = ManualOrder.CreateManualOrder(
                flat_builder,
                req.account_id,
                flat_builder.CreateString(req.user_name),
                flat_builder.CreateString("X"),
                flat_builder.CreateString(req.side),
                req.orderbook_id,
              0,
                req.price,
                req.quantity,
                req.timeInForce,
                flat_builder.CreateString("")
              );

            Envelope.StartEnvelope(flat_builder);

            Envelope.AddContentType(flat_builder, MessageContent.ManualOrder);
            Envelope.AddContent(flat_builder, manual_ord_offset.Value);
            var envelopeOffset = Envelope.EndEnvelope(flat_builder);

            flat_builder.Finish(envelopeOffset.Value); // root_type Envelope

            try
            {
                await ds_client.SendAsync(flat_builder.SizedByteArray());
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Error sending manual order: {ex.Message}");
                // Handle the error, e.g., log it or notify the user
            }
        }

        private async Task HandleMobile_TicketCancel(JsonElement element)
        {
            MCCancelTicket req = JsonConvert.DeserializeObject<MCCancelTicket>(element.GetRawText());
            ProcessCancelTicket(req.ticket_id);
        }

        private async Task HandleMobile_TicketUpdate(JsonElement element)
        {
            MCUpdateTicket req = JsonConvert.DeserializeObject<MCUpdateTicket>(element.GetRawText());
            Console.WriteLine(element.GetRawText());

            flat_builder.Clear();

            var replace_ticket_offset = ReplaceTicket.CreateReplaceTicket(
                flat_builder,
                req.ticket_id,
                req.account_id,
                req.px
              );

            Envelope.StartEnvelope(flat_builder);

            Envelope.AddContentType(flat_builder, MessageContent.ReplaceTicket);
            Envelope.AddContent(flat_builder, replace_ticket_offset.Value);
            var envelopeOffset = Envelope.EndEnvelope(flat_builder);

            flat_builder.Finish(envelopeOffset.Value); // root_type Envelope

            try
            {
                await ds_client.SendAsync(flat_builder.SizedByteArray());
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Error sending replace ticket: {ex.Message}");
                // Handle the error, e.g., log it or notify the user
            }

        }

        private async void onBridgeClient_Authenticated(object? sender, EventArgs e)
        {
            // async void: buradan sizan her istisna process'i dusurur.
            try
            {
                await SendInitialBridgeSnapshot();
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Error sending initial bridge snapshot: {ex.Message}");
            }
        }

        private async Task SendInitialBridgeSnapshot()
        {
            var accounts = AccountManager.Instance.GetAllAccounts();
            foreach (var acc in accounts)
            {
                await mBridgeClient.SendAccount(acc);
                foreach (var t in acc.Tickets.GetTickets())
                {
                    await mBridgeClient.SendTicketUpdate(t);
                }
            }
            await mBridgeClient.SendOrders(SpreadDB.Instance.GetOrders());
            await mBridgeClient.SendSymbolList(SymbolStore.Instance.GetAllSymbols());

            foreach (var acc in accounts)
            {
                await mBridgeClient.SendPairPositions(acc.AccountID,
                    BuildPairPositionRows(acc.Positions.GetAllPairPositions()));
                await mBridgeClient.SendSymbolPositions(acc.AccountID,
                    BuildSymbolPositionRows(acc.Positions.GetSymbolPositionSummary()));
            }
        }

        private async Task HandleMobile_NewTicket(JsonElement data)
        {
            MCNewTicket mticket = JsonConvert.DeserializeObject<MCNewTicket>(data.GetRawText());

            if (mticket != null)
            {
                var cp_ticket = new CPTicketUpdate()
                {
                    PairID = mticket.pair_id,
                    Side = mticket.side,
                    Quantity = mticket.qty,
                    Spread = mticket.px,
                    AccountID = mticket.account_id,
                    ExecType = 1,
                    ExecParams = "",
                    TicketID = 0,
                    Owner = mticket.owner
                };
                ProcessUpdateTicket(cp_ticket);
            }
        }

        private void Pipesrv_OnJobChanged(object? sender, Job e)
        {
            BotJob job = new BotJob()
            {
                AccountID = e.AccountID,
                JobID = e.JobID,
                JobName = e.Name,
                JobType = e.JobType,
                Owner = e.Owner,
                Status = e.Status,
                Parameters = e.Parameters,
                Report = e.Report
            };
            clientTCPService.SendData(job, OutPacketType.BotJob);
            SpreadDB.Instance.UpdateJob(job);
        }

        private void CheckAndLoadSpanFile()
        {
            string dayCode = DateTime.Now.ToString("yyMMdd");

            string xmlFullPath = Path.Combine(AppSettings.DataPath, "span", $"TAKASINT_-CCP__-BI-_____-{dayCode}-001.xml");
            if (File.Exists(xmlFullPath))
                SPAN.SpanUtil.LoadFromFile(xmlFullPath);
            else
            {
                try
                {
                    SpanUtil.LoadFromWeb();
                }
                catch
                {

                }
            }
            Console.WriteLine("SPAN data loaded.");
        }

        private void Pipesrv_OnStopOrderChanged(object? sender, StopOrderUpdate e)
        {
            TCPStopOrderUpdate so = new TCPStopOrderUpdate()
            {
                stop_order_id = e.StopOrderID,
                orderbook_id = e.OrderbookID,
                side = e.Side,
                qty = e.Qty,
                rule_type = e.RuleType,
                rule_value = (decimal)e.RuleValue,
                status = e.Status,
                account_id = e.AccountID
            };
            SpreadDB.Instance.SaveStopOrder(so);
            clientTCPService.SendData(so, OutPacketType.StopOrderUpdate);
        }

        private void OnLadderSnapshotReceived(object? sender, spreadgw.LadderSnapshot snap)
        {
            _ladderCache.ApplySnapshot(snap);
            if (!_ladderCache.TryGetBook(snap.OrderbookId, out var book)) return;
            var bytes = SpreadGW.ClientService.LadderCache.SerializeSnapshot(book, _ladderBuilder);
            clientTCPService.SendData(bytes, OutPacketType.LadderSnapshot);
        }

        private void OnLadderDeltaReceived(object? sender, spreadgw.LadderDelta delta)
        {
            _ladderCache.ApplyDelta(delta);
            var bytes = SpreadGW.ClientService.LadderCache.SerializeDelta(delta, _ladderBuilder);
            clientTCPService.SendData(bytes, OutPacketType.LadderDelta);
        }

        private void Pipesrv_OnMarketTime(object? sender, MarketTime e)
        {
            MarketTimePacket packet = new MarketTimePacket() { Ticks = e.Second };
            clientTCPService.SendData(packet, OutPacketType.MarketTime);
        }

        private void Pipesrv_OnExecution(object? sender, Exch_execution e)
        {
            lock (syncExec)
            {
                //           Console.WriteLine($"Execution: {e.MatchID}, Market:{e.Market} * Symbol: {e.Symbol}, Price: {e.Price}, Qty: {e.Quantity}, Side: {e.Side}");
                var symDef = SymbolStore.Instance.GetSymbolByOrderBookID(e.OrderBookID);
                if (symDef == null)
                {
                    AppLogger.Instance.Log("ERROR", $"Order book ID {e.OrderBookID} /  {e.Symbol} not found in symbol store.");
                    return;
                }

                BIST_Execution execution = new BIST_Execution()
                {
                    Market = e.Market,
                    MatchID = e.MatchID,
                    OrderID = e.OrderID,
                    OrderToken = e.OrderToken,
                    OrderBookID = e.OrderBookID,
                    Symbol = e.Symbol,
                    Price = (decimal)(e.Price / symDef.PriceMultiplier),
                    Qty = e.Quantity,
                    Side = e.Side,
                    TicketID = e.TicketID,
                    PairID = e.PairID,
                    AccountID = e.AccountID,
                    TimeStamp = new DateTime(1970, 1, 1).AddTicks((long)e.TimeStamp / 100)
                };

                //spot sembolu standardize ediyoruz.. .E olunca client tarafinda karisiyor..
                if (execution.Market == "S" && execution.Symbol.EndsWith(".E"))
                {
                    execution.Symbol = execution.Symbol.Substring(0, execution.Symbol.Length - 2);
                }

                try
                {
                    Console.WriteLine($"Execution: {execution.MatchID}, COUNT: {all_executions.Count} * Symbol: {execution.Symbol}, Price: {execution.Price}, Qty: {execution.Qty}, Side: {execution.Side}");
                    if (all_executions.Contains(execution.MatchID))
                    {
                        Console.WriteLine($"Already has execution: {execution.MatchID}");
                        return;
                    }
                    all_executions.Add(execution.MatchID);

                    // bist_execution client'a gonderilmiyor; ortalama gerceklesme fiyati
                    // engine tarafinda hesaplanip bist_order icinde AvgPrice olarak geliyor.
                    if (AccountManager.Instance.TryGetAccount(execution.AccountID, out var account))
                    {

                        account.Positions.AddTrade(execution);
                        var ppos = account.Positions.GetPairPosition(execution.PairID);

                        account.Positions.CalcPairAvgSpread(ppos);
                        clientTCPService.SendData(ppos, OutPacketType.PairPosition);
                    }
                }
                finally
                {
                    SpreadDB.Instance.SaveExecution(execution);
                }
            }
        }

        private void Pipesrv_OnExchangeOrderUpdate(object? sender, Exch_order e)
        {
            var symDef = SymbolStore.Instance.GetSymbolByOrderBookID(e.OrderBookID);
            if (symDef == null)
            {
                //  Console.WriteLine($"[ERROR] Order book ID {e.OrderBookID} /  {e.Symbol} not found in symbol store.");
                return;
            }

            BIST_Order order = new BIST_Order()
            {
                OrderBookID = e.OrderBookID,
                Symbol = e.Symbol,
                OrderToken = e.OrderToken,
                OrigOrderToken = e.OrigOrderToken,
                TicketID = e.TicketID,
                AlgoRef = e.AlgoRef,
                AccountID = e.AccountID,
                Side = e.Side,
                ClientAccount = e.ClientAccount,
                OrderID = e.OrderID,
                Quantity = e.Quantity,
                CumQty = e.CumQty,
                LeavesQty = e.LeavesQty,
                Price = (decimal)(e.Price / symDef.PriceMultiplier),
                // Engine gercek fiyat adiminda ortalama alamiyor; ham toplam tutari
                // gonderiyor. Ortalamayi burada tam hassasiyetle hesapliyoruz.
                AvgPrice = e.CumQty > 0 ? (decimal)e.TotalAmount / e.CumQty / symDef.PriceMultiplier : 0m,
                TimeInForce = e.TimeInForce,
                OrderState = e.OrderState,
                OrderStatus = e.OrderStatus,
                Description = e.Description,
                CancelReason = e.CancelReason,
                Channel = e.Channel,
                TimeStamp = new DateTime(1970, 1, 1).AddTicks((long)e.TimeStamp / 100)
            };
            //spot sembolu standardize ediyoruz.. .E olunca client tarafinda karisiyor..
            if (order.Symbol.EndsWith(".E"))
            {
                order.Symbol = order.Symbol.Substring(0, order.Symbol.Length - 2);
            }

            if (mBridgeClient != null)
                _ = mBridgeClient.SendOrderUpdate(order);

            SpreadDB.Instance.SaveOrder(order);
            clientTCPService.SendData(order, OutPacketType.BISTOrderUpdate);
        }

        private void OnMarketDataUpdate(object? sender, MarketData e)
        {
            try
            {
                //    Console.WriteLine(e.Symbol, e.OrderbookId);
                var sym = SymbolStore.Instance.UpdatePrice(e);

                if (sym != null)
                {
                    // Pair tanimi olsun olmasin, mobilde abonelik varsa book fiyatini ilet.
                    if (mBridgeClient != null)
                    {
                        bool subscribed;
                        lock (_mobileBookSubsLock)
                            subscribed = _mobileBookSubs.Contains(e.OrderbookId);

                        if (subscribed)
                            mBridgeClient.SendBookPrice(e.OrderbookId, sym.Bid, sym.Ask);
                    }

                    SpreadCalculator.Instance.Calculate(e.OrderbookId);
                }
                //   else Console.WriteLine("sym is null");
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", "OnMarketDataUpdate exception");
            }
        }




        private void Pipesrv_OnTicketChange(object? sender, TicketChanged ticket)
        {
            if (AccountManager.Instance.TryGetAccount(ticket.AccountID, out var account))
            {
                if (account.Tickets.GetTicket(ticket.TicketID, out var existingTicket))
                {
                    existingTicket.PairID = ticket.PairID;
                    existingTicket.Quantity = ticket.Quantity;
                    existingTicket.CumQty = ticket.CumQty;
                    existingTicket.LeavesQty = ticket.LeavesQty;
                    existingTicket.Spread = ticket.Spread;
                    existingTicket.AvgSpread = ticket.AvgSpread;
                    existingTicket.Side = ticket.Side;
                    existingTicket.ExecType = (ExecutionType)ticket.ExecType;
                    existingTicket.Owner = ticket.Owner;
                    existingTicket.Status = ticket.Status;
                    existingTicket.Reason = ticket.Reason;
                    // existingTicket.TimeStamp = DateTime.UnixEpoch.AddMicroseconds(ticket.TimeStamp);
                    SpreadDB.Instance.SaveTicket(existingTicket);
                    clientTCPService.SendData(existingTicket, OutPacketType.UpdateTicket);
                    if (mBridgeClient != null)
                        mBridgeClient.SendTicketUpdate(existingTicket);
                }
            }
        }

        private void CheckOfflineMessages()
        {
            List<long> fileNumbers = new List<long>();

            var files = Directory.GetFiles(AppSettings.TempPath);
            foreach (var file in files)
                if (Path.GetExtension(file).ToLower() == ".msg")
                {
                    var fn = Path.GetFileNameWithoutExtension(file);
                    fileNumbers.Add(long.Parse(fn));
                }

            fileNumbers.Sort();
            foreach (var x in fileNumbers)
            {
                string file_name = Path.Combine(AppSettings.TempPath, $"{x}.msg");
                ProcTempMsgFile(file_name);
                File.Delete(file_name);
            }
        }

        private void ProcTempMsgFile(string fn)
        {
            var packet = File.ReadAllText(fn);
            var pipe_packet = JsonConvert.DeserializeObject<PipePacket>(packet);
            if ((PipeInPacketType)pipe_packet.PType == PipeInPacketType.TicketUpdate)
            {
                BaseTicket baseTicket = JsonConvert.DeserializeObject<BaseTicket>(pipe_packet.Data.ToString());
                if (baseTicket != null)
                    SpreadDB.Instance.SaveTicket(baseTicket);
            }
            else if ((PipeInPacketType)pipe_packet.PType == PipeInPacketType.Execution)
            {
                BIST_Execution execution = JsonConvert.DeserializeObject<BIST_Execution>(pipe_packet.Data.ToString());
                if (execution != null)
                    SpreadDB.Instance.SaveExecution(execution);
            }
            else if ((PipeInPacketType)pipe_packet.PType == PipeInPacketType.OrderUpdate)
            {
                BIST_Order order = JsonConvert.DeserializeObject<BIST_Order>(pipe_packet.Data.ToString());
                if (order != null)
                    SpreadDB.Instance.SaveOrder(order);
            }
            else if ((PipeInPacketType)pipe_packet.PType == PipeInPacketType.PairPosition)
            {
                PairPosition pos = JsonConvert.DeserializeObject<PairPosition>(pipe_packet.Data.ToString());
                if (pos != null)
                    SpreadDB.Instance.SavePairPosition(pos);
            }
        }

        private void Calculator_OnSpreadCalculated(object? sender, SpreadPair pair)
        {
            var pair_struct = pair.ToStruct();
            var data = StructHelper.ToArray(pair_struct);
            clientTCPService?.SendData(data, OutPacketType.PairData);
            SpreadGW.Web.WebBridge.Instance?.PublishPair(pair);
            if (mBridgeClient != null)
                mBridgeClient.SendMarketData(pair);
            if (pair.SpotAsk != 0 && pair.SpotBid != 0 && pair.FutureAsk != 0 && pair.FutureBid != 0)
            {
                if (pair.PairType == 1 || (pair.PairType == 0 && DateTime.Now.Hour >= 10 && DateTime.Now.Hour < 18))
                {
                    ohlcManager.UpdateOHLC(pair.PairID, DateTime.Now, pair.BidSpread_LM, pair.AskSpread_LM, pair.AskYield_LM, pair.BidYield_LM);
                }
            }
        }

        private void TmrOneSec_Elapsed(object? sender, System.Timers.ElapsedEventArgs e)
        {
            cntMarginSent--;
            if ((cntMarginSent <= 0) || (cntMarginSent % 5 == 0 && AppGlobal.TradeReceiveFlag))
            {
                AppGlobal.TradeReceiveFlag = false;
                foreach (var acc in AccountManager.Instance.GetAllAccounts())
                {
                    SendMarginInfo(acc);
                    //SendOpenPosSum(acc);
                    //SendViopPositions(acc);
                    //SendSpotPositions(acc);
                }

                cntMarginSent = 30;
            }
            cntPosSent--;
            if (cntPosSent <= 0)
            {
                try
                {

                    foreach (var acc in AccountManager.Instance.GetAllAccounts())
                    {
                        SendOpenPosSum(acc);
                        SendPairPositionsToBridge(acc);
                    }
                }
                catch (Exception ex)
                {
                    AppLogger.Instance.Log("ERROR", "Error On Sending Open Position Summary: " + ex.Message);
                    Console.WriteLine("Error On Sending Open Position Summary: " + ex.Message);
                }
                cntPosSent = 3;
            }

            if (DateTime.Now.Hour == 22 && DateTime.Now.Minute == 0)
            {
                BulletinManager.DownloadTodayBulletins();
                AppLogger.Instance.Log("INFO", "SpreadGW Terminating..");
                System.Environment.Exit(0);
            }
        }

        private void SendOpenPosSum(Account acc)
        {
            // Dikkat: GetSymbolPositionSummaryDiff() dahili durum guncelliyor.
            // Ikinci kez cagirmak masaustu client'in verisini calar, bu yuzden
            // ayni listeyi her iki hedefe de gonderiyoruz.
            var lst = acc.Positions.GetSymbolPositionSummaryDiff();
            foreach (var item in lst)
            {
                clientTCPService.SendData(item, OutPacketType.SymPosSum);
            }

            if (mBridgeClient != null)
                _ = mBridgeClient.SendSymbolPositions(acc.AccountID, BuildSymbolPositionRows(lst));
        }

        private static List<object> BuildSymbolPositionRows(List<SymbolPosSum> lst)
        {
            var rows = new List<object>();
            foreach (var item in lst)
            {
                rows.Add(new
                {
                    symbol = item.Symbol,
                    market = item.Market,
                    side = item.Side,
                    open_qty = item.OpenQty,
                    avg_price = (double)item.AvgPrice,
                });
            }
            return rows;
        }

        private static List<object> BuildPairPositionRows(List<PairPosition> lst)
        {
            var rows = new List<object>();
            foreach (var pos in lst)
            {
                // Market data ile ayni ticker formati: mobil ikisini eslestirebilsin.
                string ticker = "";
                var def = PairStore.GetPairDef(pos.PairID);
                if (def != null)
                    ticker = $"{def.SpotSymbol} {def.FutureExpireDate.Month:00}";

                rows.Add(new
                {
                    pair_id = pos.PairID,
                    ticker = ticker,
                    future_qty = pos.Future_Quantity,
                    spot_qty = pos.Spot_Quantity,
                    avg_spread = pos.AvgSpread,
                    adj_avg_spread = pos.AdjAvgSpread,
                    last_update = pos.LastUpdate,
                    has_error = pos.HasError,
                    error_message = pos.ErrorMessage ?? "",
                });
            }
            return rows;
        }

        private void SendPairPositionsToBridge(Account acc)
        {
            if (mBridgeClient == null)
                return;

            var lst = acc.Positions.GetAllPairPositions();
            _ = mBridgeClient.SendPairPositions(acc.AccountID, BuildPairPositionRows(lst));
        }

        private async void ClientTCPService_OnClientMessageReceived(object? sender, ClientMsgReceivedEventArgs e)
        {
            if (e.PacketType == InPacketType.UpdateTicket)
            {
                ProcessUpdateTicket((CPTicketUpdate)e.Packet);
            }
            else if (e.PacketType == InPacketType.CancelTicket)
            {
                ProcessCancelTicket(((CPCancelTicket)e.Packet).TicketID);
            }
            else if (e.PacketType == InPacketType.ReplaceTicket)
            {
                ProcessReplaceTicket((CPReplaceTicket)e.Packet);
            }
            else if (e.PacketType == InPacketType.CancelBistOrder)
            {
                ProcessCancelBISTOrder((CPCancelBistOrder)e.Packet);
                //await pipesrv.SendMessagesAsync(strData);
            }
            else if (e.PacketType == InPacketType.ManualOrder)
            {
                ProcessManualOrder((CPManualOrder)e.Packet);

            }
            else if (e.PacketType == InPacketType.ReplaceBistOrder)
            {
                ProcessReplaceBISTOrder((CPReplaceOrder)e.Packet);
            }
            else if (e.PacketType == InPacketType.StopOrder)
            {
                ProcessStopOrder((TCPStopOrderUpdate)e.Packet);
            }
            else if (e.PacketType == InPacketType.EmergencyStop)
            {
                CPEmergencyStop emgstop = e.Packet as CPEmergencyStop;
                Console.WriteLine($"{DateTime.Now:HH:mm:ss}  -  ACIL DURDURMA!!! User: {emgstop.user}");
                KillSpreadEngine();
            }
            /*else if (e.PacketType == InPacketType.SMS_OTP)
            {
                CPSmsOTP otp = e.Packet as CPSmsOTP;
                Console.WriteLine($"{DateTime.Now:HH:mm:ss}  -  Otp Girildi: {otp.OTP}");
                SMS_OTP = otp.OTP;
                spot_web.OTPLogin(SMS_OTP);
            }*/
            else if (e.PacketType == InPacketType.GenericReq)
            {
                CPGenericReq req = e.Packet as CPGenericReq;
                if (req != null)
                {
                    if (req.Req == "geneks_login")
                    {
                        try
                        {
                            int account_id = int.Parse(req.Parameters);
                            if (AccountManager.Instance.TryGetAccount(account_id, out var account))
                            {
                                account.StartSpotWeb();
                            }
                        }
                        catch (Exception ex) { }
                    }
                    else if (req.Req == "reload_pairs")
                    {
                        try
                        {
                            var pairs = SpreadDB.Instance.GetPairList();

                            PairStore.Clear();
                            foreach (var pd in pairs)
                                if (pd.FutureExpireDate >= DateTime.Now.Date)
                                    PairStore.AddDef(pd);

                            SpreadCalculator.Instance.SetPairs(pairs);
                        }
                        catch (Exception ex) { }
                        SendGenericMsgToEngine("reload_pairs", "");
                    }

                }
            }
            else if (e.PacketType == InPacketType.ManualExecution)
            {
                CPAddManualExecution mexec = e.Packet as CPAddManualExecution;
                var sym = SymbolStore.Instance.GetSymbolByCode(mexec.Symbol);
                if (sym != null)
                {
                    if (mexec != null)
                    {
                        BIST_Execution bexec = new BIST_Execution()
                        {
                            Market = mexec.Market,
                            MatchID = "MAN_" + mexec.ExecTime.ToString("yyyyMMddHHmmss"),
                            OrderID = 0,
                            OrderToken = "",
                            OrderBookID = sym.OrderBookID,
                            Symbol = mexec.Symbol,
                            Price = mexec.Price,
                            Qty = mexec.Qty,
                            Side = mexec.Side,
                            TicketID = 0,
                            TimeStamp = mexec.ExecTime,
                        };
                    }
                }
            }
            else if (e.PacketType == InPacketType.AccountWebList)
            {
                CPAccountWebList accountWebList = e.Packet as CPAccountWebList;
                if (accountWebList != null)
                {
                    ProcessAccountWebList(accountWebList);
                }
            }
            else if (e.PacketType == InPacketType.JobUpdate)
            {
                CPJobUpdate jobUpdate = e.Packet as CPJobUpdate;
                if (jobUpdate != null)
                {
                    ProcessJobUpdate(jobUpdate);
                }
            }
            else if (e.PacketType == InPacketType.CancelStopOrder)
            {
                CPCancelStopOrder cancelStopOrder = e.Packet as CPCancelStopOrder;
                Console.WriteLine($"{DateTime.Now:HH:mm:ss}  -  Processing Cancel Stop Order: StopOrderID={cancelStopOrder.stop_order_id}");
                if (cancelStopOrder != null)
                {
                    ProcessCancelStopOrder(cancelStopOrder);
                }
            }
            else if (e.PacketType == InPacketType.LadderSubscribe)
            {
                try
                {

                    var req = (CPLadderSubscribe)e.Packet;
                    if (_ladderCache.TryGetBook(req.OrderbookId, out var book))
                    {
                        var bytes = SpreadGW.ClientService.LadderCache.SerializeSnapshot(book, _ladderBuilder);
                        clientTCPService.SendData(bytes, OutPacketType.LadderSnapshot);
                    }
                    else if (!_ladderCache.IsSubscribed(req.OrderbookId))
                    {
                        _ladderCache.MarkSubscribed(req.OrderbookId);
                        _ = ds_client.SendLadderSubscribeAsync(req.OrderbookId);
                    }
                }
                catch (Exception ex)
                {
                    Console.WriteLine(ex);
                }
            }
            else if (e.PacketType == InPacketType.UpdatePositions)
            {
                CPUpdatePositions updatePositions = e.Packet as CPUpdatePositions;
                if (updatePositions != null)
                {
                    if (AccountManager.Instance.TryGetAccount(updatePositions.AccountID, out var account))
                    {
                        account.Positions.Init(updatePositions.AccountID);
                      //  var all_positions = account.Positions.GetAllPairPositions();
                      //  clientTCPService.SendData(all_positions, OutPacketType.PairPositionList);
                    }
                    SPGenericMsg msg = new SPGenericMsg("reload_positions");
                    clientTCPService.SendData(msg, OutPacketType.GenericMsg);
                }
            }
            else if (e.PacketType == InPacketType.AutoUpdateSymOpenPos)
            {
                CPAutoUpdateSymOpenPos autoUpdate = e.Packet as CPAutoUpdateSymOpenPos;
                if (autoUpdate != null)
                {
                    if (AccountManager.Instance.TryGetAccount(autoUpdate.AccountID, out var account))
                    {
                        account.Positions.RebuildSymbolOpenPositionsFromReport(account.AccountName, account.spot_web, account.viop_web);
                    }
                    SPGenericMsg msg = new SPGenericMsg("reload_positions");
                    clientTCPService.SendData(msg, OutPacketType.GenericMsg);
                }
            }
            else Console.WriteLine($"{DateTime.Now:HH:mm:ss}  -  Unknown Packet Type: {e.PacketType}");
        }

        private void SendGenericMsgToEngine(string msg, string parameters)
        {
            flat_builder.Clear();

            var generic_msg_offset = GenericMsg.CreateGenericMsg(
                flat_builder,
                flat_builder.CreateString(msg),
                flat_builder.CreateString(parameters)
              );

            Envelope.StartEnvelope(flat_builder);
            Envelope.AddContentType(flat_builder, MessageContent.GenericMsg);
            Envelope.AddContent(flat_builder, generic_msg_offset.Value);
            var envelopeOffset = Envelope.EndEnvelope(flat_builder);

            flat_builder.Finish(envelopeOffset.Value); // root_type Envelope

            try
            {
                _ = ds_client.SendAsync(flat_builder.SizedByteArray());
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Error sending generic message: {ex.Message}");
            }
        }
        private void ProcessCancelStopOrder(CPCancelStopOrder packet)
        {
            AppLogger.Instance.Log("INFO", $"Processing Cancel Stop Order: StopOrderID={packet.stop_order_id}");

            flat_builder.Clear();

            var cancel_stop_order_off = CancelStopOrder.CreateCancelStopOrder(
                flat_builder,
                packet.stop_order_id
              );

            Envelope.StartEnvelope(flat_builder);
            Envelope.AddContentType(flat_builder, MessageContent.CancelStopOrder);
            Envelope.AddContent(flat_builder, cancel_stop_order_off.Value);
            var envelopeOffset = Envelope.EndEnvelope(flat_builder);

            flat_builder.Finish(envelopeOffset.Value); // root_type Envelope

            try
            {
                _ = ds_client.SendAsync(flat_builder.SizedByteArray());
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Error sending cancel stop order: {ex.Message}");
            }
        }

        private void ProcessCancelBISTOrder(CPCancelBistOrder packet)
        {
            if (string.IsNullOrEmpty(packet.Channel))
            {
                Console.WriteLine("[ERROR] Channel is null or empty in CancelBistOrder packet.");
            }
            flat_builder.Clear();

            var cancel_order_off = CancelBistOrder.CreateCancelBistOrder(
                flat_builder,
                packet.AccountID,
                flat_builder.CreateString(packet.OrderToken),
                flat_builder.CreateString(packet.Channel)
              );

            Envelope.StartEnvelope(flat_builder);
            Envelope.AddContentType(flat_builder, MessageContent.CancelBistOrder);
            Envelope.AddContent(flat_builder, cancel_order_off.Value);
            var envelopeOffset = Envelope.EndEnvelope(flat_builder);

            flat_builder.Finish(envelopeOffset.Value); // root_type Envelope

            try
            {
                _ = ds_client.SendAsync(flat_builder.SizedByteArray());
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Error sending cancel order: {ex.Message}");
            }
        }

        private void ProcessJobUpdate(CPJobUpdate jobUpdate)
        {

            Console.WriteLine($"{DateTime.Now:HH:mm:ss}  -  Job Received for Account: {jobUpdate.AccountID}, Type: {jobUpdate.JobType}, Status: {jobUpdate.Status}");
            flat_builder.Clear();
            var job_id = jobUpdate.JobID;

            if (job_id == 0)
            {
                job_id = TicketIDGenerator.NewID();
            }

            var job_offset = spreadgw.Job.CreateJob(
                flat_builder,
                job_id,
                flat_builder.CreateString(jobUpdate.JobType),
                jobUpdate.AccountID,
                flat_builder.CreateString(jobUpdate.Owner),
                flat_builder.CreateString(jobUpdate.JobName),
                 flat_builder.CreateString(jobUpdate.Status),
                flat_builder.CreateString(jobUpdate.Parameters)

            );

            Envelope.StartEnvelope(flat_builder);

            Envelope.AddContentType(flat_builder, MessageContent.Job);
            Envelope.AddContent(flat_builder, job_offset.Value);
            var envelopeOffset = Envelope.EndEnvelope(flat_builder);

            flat_builder.Finish(envelopeOffset.Value); // root_type Envelope

            try
            {
                _ = ds_client.SendAsync(flat_builder.SizedByteArray());
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Error sending job update: {ex.Message}");
            }

        }

        private void ProcessAccountWebList(CPAccountWebList accountWebList)
        {

            if (AccountManager.Instance.TryGetAccount(accountWebList.AccountID, out var account))
            {

                if (accountWebList.list_type == 1) // viop positions
                {
                    try
                    {
                        account.viop_web.GetPositions();
                    }
                    catch (Exception ex)
                    {
                        AppLogger.Instance.Log("ERROR", $"Error getting VIOP positions: {ex.Message}");
                        return;
                    }
                    var vpositions = account.viop_web.GetPositions();
                    foreach (var p in vpositions)
                    {
                        BackOfficePosition bop = new BackOfficePosition
                        {
                            AccountID = account.AccountID,
                            Market = "V",
                            Symbol = p.Symbol,
                            StartOfNet = p.StartOfDayLong - p.StartOfDayShort,
                            NetPosition = p.NetPosition,
                            StartOfList = p.StartOfList
                        };
                        clientTCPService.SendData(bop, OutPacketType.AWL_Position);
                    }
                    try
                    {
                        account.viop_web.GetPositions();
                    }
                    catch (Exception ex)
                    {
                        AppLogger.Instance.Log("ERROR", $"Error getting VIOP positions: {ex.Message}");
                        return;
                    }
                    var spositions = account.spot_web.GetPortfolio();
                    bool isFirst = true;
                    foreach (var p in spositions)
                    {
                        BackOfficePosition bop = new BackOfficePosition
                        {
                            AccountID = account.AccountID,
                            Market = "S",
                            Symbol = p.Symbol,
                            StartOfNet = 0,
                            NetPosition = p.Qty,
                            StartOfList = isFirst
                        };
                        clientTCPService.SendData(bop, OutPacketType.AWL_Position);
                        isFirst = false;
                    }
                }
                /*  else if (accountWebList.list_type == 1) // viop
                  {
                      var margin = account.viop_web.GetMargin();
                      clientTCPService.SendData(margin, OutPacketType.MarginInfo);
                  }
                  else if (accountWebList.list_type == 2) // positions
                  {
                      var positions = account.Positions.GetAllPositions();
                      clientTCPService.SendData(positions, OutPacketType.Positions);
                  }
                  else if (accountWebList.list_type == 3) // tickets
                  {
                      var tickets = account.Tickets.GetAllTickets();
                      clientTCPService.SendData(tickets, OutPacketType.Tickets);
                  }
                  else if (accountWebList.list_type == 4) // orders
                  {
                      var orders = SpreadDB.Instance.GetOrdersByAccount(account.AccountID);
                      clientTCPService.SendData(orders, OutPacketType.BISTOrderUpdate);
                  }*/
            }
        }

        private async void ProcessStopOrder(TCPStopOrderUpdate stop_order)
        {
            flat_builder.Clear();
            long stop_order_id = stop_order.stop_order_id;
            if (stop_order_id == -1)
            {
                stop_order_id = TicketIDGenerator.NewStopOrderID();
            }

            var stop_order_offset = StopOrderUpdate.CreateStopOrderUpdate(flat_builder,
             stop_order_id,
            stop_order.orderbook_id,
            flat_builder.CreateString(stop_order.side),
            stop_order.qty,
            stop_order.rule_type,
            (double)stop_order.rule_value,
            stop_order.status,
            stop_order.account_id);

            Envelope.StartEnvelope(flat_builder);

            Envelope.AddContentType(flat_builder, MessageContent.StopOrderUpdate);
            Envelope.AddContent(flat_builder, stop_order_offset.Value);
            var envelopeOffset = Envelope.EndEnvelope(flat_builder);

            flat_builder.Finish(envelopeOffset.Value); // root_type Envelope

            try
            {
                await ds_client.SendAsync(flat_builder.SizedByteArray());
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Error sending stop order: {ex.Message}");
            }
        }

        private async void ProcessReplaceBISTOrder(CPReplaceOrder packet)
        {
            flat_builder.Clear();
            var replace_order_off = ReplaceBistOrder.CreateReplaceBistOrder(
                    flat_builder,
                    packet.AccountID,
                    flat_builder.CreateString(packet.OrderToken),
                    packet.OrderBookID,
                    flat_builder.CreateString(packet.Channel),
                    flat_builder.CreateString(packet.Side),
                    packet.Price,
                    packet.Qty
            );

            Envelope.StartEnvelope(flat_builder);

            Envelope.AddContentType(flat_builder, MessageContent.ReplaceBistOrder);
            Envelope.AddContent(flat_builder, replace_order_off.Value);
            var envelopeOffset = Envelope.EndEnvelope(flat_builder);

            flat_builder.Finish(envelopeOffset.Value); // root_type Envelope

            try
            {
                await ds_client.SendAsync(flat_builder.SizedByteArray());
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Error sending replace order: {ex.Message}");
            }
        }

        private async void ProcessReplaceTicket(CPReplaceTicket packet)
        {
            flat_builder.Clear();

            var replace_ticket_offset = ReplaceTicket.CreateReplaceTicket(
                flat_builder,
                packet.TicketID,
                packet.AccountID,
                packet.Spread
              );

            Envelope.StartEnvelope(flat_builder);

            Envelope.AddContentType(flat_builder, MessageContent.ReplaceTicket);
            Envelope.AddContent(flat_builder, replace_ticket_offset.Value);
            var envelopeOffset = Envelope.EndEnvelope(flat_builder);

            flat_builder.Finish(envelopeOffset.Value); // root_type Envelope

            try
            {
                await ds_client.SendAsync(flat_builder.SizedByteArray());
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Error sending replace ticket: {ex.Message}");
                // Handle the error, e.g., log it or notify the user
            }
        }

        private async void ProcessCancelTicket(long ticket_id)
        {
            flat_builder.Clear();

            var cancel_ticket_offset = CancelTicket.CreateCancelTicket(
                flat_builder,
                ticket_id
            );

            Envelope.StartEnvelope(flat_builder);

            Envelope.AddContentType(flat_builder, MessageContent.CancelTicket);
            Envelope.AddContent(flat_builder, cancel_ticket_offset.Value);
            var envelopeOffset = Envelope.EndEnvelope(flat_builder);

            flat_builder.Finish(envelopeOffset.Value); // root_type Envelope

            try
            {
                await ds_client.SendAsync(flat_builder.SizedByteArray());
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Error sending cancel ticket: {ex.Message}");
            }
        }

        private async void ProcessUpdateTicket(CPTicketUpdate req)
        {
            BaseTicket ticket = new BaseTicket
            {
                TicketID = TicketIDGenerator.NewID(),
                AccountID = req.AccountID,
                PairID = req.PairID,
                Ticker = req.Ticker,
                Quantity = req.Quantity,
                CumQty = 0,
                LeavesQty = req.Quantity,
                Spread = req.Spread,
                AvgSpread = 0,
                Side = req.Side,
                ExecType = (ExecutionType)req.ExecType,
                Owner = req.Owner,
                Status = "Pending",
                ExecParams = req.ExecParams,
                TimeStamp = DateTime.Now,
            };

            //  ticket.PairCode = calculator.GetPairCode(ticket.Ticker, (MonthType)ticket.MonthSelection);
            if (AccountManager.Instance.TryGetAccount(ticket.AccountID, out var account))
            {
                var pair_def = PairStore.GetPairDef(ticket.PairID);
                if (pair_def == null)
                {
                    ticket.LeavesQty = 0;
                    ticket.Status = "Rejected";
                    ticket.Reason = "Undefined Pair";
                    clientTCPService.SendData(ticket, OutPacketType.UpdateTicket);
                    account.Tickets.UpdateTicket(ticket);
                    SpreadDB.Instance.SaveTicket(ticket);
                    if (mBridgeClient != null)
                        mBridgeClient.SendTicketUpdate(ticket);
                    return;
                }

                ticket.Ticker = $"{pair_def.SpotSymbol} {pair_def.FutureExpireDate.Month:00}";

                if (CheckPairPosition(ticket) || pair_def.PairType == 1/*FRA*/)
                {
                    /*
                                     req.TicketID = ticket.TicketID;              
                                     PipePacket packet = new PipePacket();
                                     packet.PType = (byte)PipeOutPacketType.NewTicket;
                                     packet.Data = req;
                                     var strData = JsonConvert.SerializeObject(packet);
                 */
                    flat_builder.Clear();

                    var ticket_update_offset = NewTicket.CreateNewTicket(
                        flat_builder,
                        ticket.TicketID,
                        ticket.AccountID,
                        ticket.PairID,
                        flat_builder.CreateString(ticket.Ticker),
                        flat_builder.CreateString(ticket.Side),
                        ticket.Quantity,
                        ticket.Spread,
                        flat_builder.CreateString(ticket.Owner),
                        (sbyte)ticket.ExecType,
                        flat_builder.CreateString(ticket.ExecParams)
                      );

                    Envelope.StartEnvelope(flat_builder);

                    Envelope.AddContentType(flat_builder, MessageContent.NewTicket);
                    Envelope.AddContent(flat_builder, ticket_update_offset.Value);
                    var envelopeOffset = Envelope.EndEnvelope(flat_builder);

                    flat_builder.Finish(envelopeOffset.Value); // root_type Envelope

                    try
                    {
                        await ds_client.SendAsync(flat_builder.SizedByteArray());
                    }
                    catch
                    {
                        ticket.LeavesQty = 0;
                        ticket.Status = "Rejected";
                        ticket.Reason = "Spread Engine not running";
                        clientTCPService.SendData(ticket, OutPacketType.UpdateTicket);
                        account.Tickets.UpdateTicket(ticket);
                    }
                }
            }
            else
            {
                ticket.LeavesQty = 0;
                ticket.Status = "Rejected";
                ticket.Reason = "Account not found";
            }
            account.Tickets.UpdateTicket(ticket);
            clientTCPService.SendData(ticket, OutPacketType.UpdateTicket);
            SpreadDB.Instance.SaveTicket(ticket);
            if (mBridgeClient != null)
                mBridgeClient.SendTicketUpdate(ticket);
        }

        private async void ProcessManualOrder(CPManualOrder order)
        {

            /* var ok = await pipesrv.SendMessagesAsync(strData);
             if (!ok)
             {
                 CPManualOrder cpmo = e.Packet as CPManualOrder;

                 SPManualOrderResponse response = new SPManualOrderResponse
                 {
                     ToUser = cpmo.Username,
                     ClientRef = cpmo.ClientRef,
                     Sent = false,
                     Description = "Spread Engine cevrimdisi!"
                 };
                 var tmp = JsonConvert.SerializeObject(response);
                 clientTCPService.SendData(tmp, OutPacketType.ManualOrdResponse);
             }*/

            flat_builder.Clear();

            var manual_ord_offset = ManualOrder.CreateManualOrder(
                flat_builder,
                order.AccountID,
                flat_builder.CreateString(order.Username),
                flat_builder.CreateString(order.Market),
                flat_builder.CreateString(order.Side),
                order.OrderbookID,
                order.PairID,
                order.Price,
                order.Qty,
                order.OffHours,
                flat_builder.CreateString(order.OrderToken)
              );

            Envelope.StartEnvelope(flat_builder);

            Envelope.AddContentType(flat_builder, MessageContent.ManualOrder);
            Envelope.AddContent(flat_builder, manual_ord_offset.Value);
            var envelopeOffset = Envelope.EndEnvelope(flat_builder);

            flat_builder.Finish(envelopeOffset.Value); // root_type Envelope

            try
            {
                await ds_client.SendAsync(flat_builder.SizedByteArray());
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Error sending manual order: {ex.Message}");
                // Handle the error, e.g., log it or notify the user
            }
        }

        private bool IsShortSellEnabled(BaseTicket ticket)
        {
            var exec_params = ticket.ExecParams.Split(';');
            foreach (var p in exec_params)
            {
                var kv = p.Split(':');
                if (kv.Length == 2 && kv[0] == "ss" && kv[1] == "1")
                    return true;
            }
            return false;
        }

        private long GetContractSize(BaseTicket ticket)
        {
            var exec_params = ticket.ExecParams.Split(';');
            foreach (var p in exec_params)
            {
                var kv = p.Split(':');
                if (kv.Length == 2 && kv[0] == "cs")
                    return long.Parse(kv[1]);
            }
            return 0;
        }


        private bool CheckPairPosition(BaseTicket ticket)
        {
            if (AccountManager.Instance.TryGetAccount(ticket.AccountID, out var account))
            {
                if (ticket.Side == "Buy")
                {

                    var position = account.Positions.GetPairPosition(ticket.PairID);

                    //side = B ise bu viop al spot sat demek.. bekleyenleri ve yeni geleni topla mevcut poz. ile karşılaştır       
                    var pair = PairStore.GetPairDef(ticket.PairID);
                    if (pair == null)
                    {
                        ticket.LeavesQty = 0;
                        ticket.Status = "Rejected";
                        ticket.Reason = "Pair Not Found!";
                        return false;
                    }

                    var fut_contr = SymbolStore.Instance.GetSymbolByOrderBookID(pair.FutureOBookID);
                    if (fut_contr == null)
                    {
                        ticket.LeavesQty = 0;
                        ticket.Status = "Rejected";
                        ticket.Reason = "Future Symbol Not Found!";
                        return false;
                    }

                    long contract_size = GetContractSize(ticket);
                    if (contract_size == 0)
                        contract_size = fut_contr.ContractSize;

                    long working_spot = account.Tickets.GetWorkingQty(ticket.PairID);
                    long tot_spot_need = (working_spot + ticket.Quantity) * contract_size;
                    //Console.WriteLine($"Working Spot: {working_spot}, Pos Spot: {position.Spot_Quantity}, Total Spot Need: {tot_spot_need}");


                    //önce spot long pozisyonları kapatmalı. short sell için izinli olsa bile.
                    if (position.Spot_Quantity > 0 && IsShortSellEnabled(ticket))
                    {
                        ticket.LeavesQty = 0;
                        ticket.Status = "Rejected";
                        ticket.Reason = "You should close your long spot position first!";
                        return false;
                    }

                    if (tot_spot_need > position.Spot_Quantity && !IsShortSellEnabled(ticket))
                    {
                        ticket.LeavesQty = 0;
                        ticket.Status = "Rejected";
                        ticket.Reason = "Not enough long spot position!";
                        return false;
                    }

                    AppLogger.Instance.Log("INFO", $"Future_Quantity: {position.Future_Quantity}, ticket.LeavesQty: {ticket.LeavesQty}");

                    /*  if (position.Future_Quantity + ticket.LeavesQty > 0)
                      {
                          ticket.LeavesQty = 0;
                          ticket.Status = "Rejected";
                          ticket.Reason = "Not enough short position";
                          ticket.LeavesQty = 0;

                          return false;
                      }*/
                }
                return true;
            }
            else return false;
        }


        private void SendMarginInfo(Account acc)
        {
            if (acc.spot_web == null) return;
            MarginInfo margin = null;
            if (acc.spot_web.Status == ChannelStatus.LoggedOn)
                try
                {
                    margin = acc.spot_web.GetMargin();
                }
                catch { }


            if (margin == null)
            {
                margin = new MarginInfo();
                margin.APIConnected = false;
                margin.UpdateTime = DateTime.Now;
            }
            else
                margin.APIConnected = acc.spot_web.Status == ChannelStatus.LoggedOn;
            margin.AccountName = acc.AccountName;
            margin.ChannelName = acc.spot_web.ChannelName;
            margin.AccountID = acc.AccountID;
            //.WriteLine($"Spot Margin: {margin.AccountName}, T+0: {margin.Overall}, T+1: {margin.T1Cash}, T+2: {margin.T2Cash}, UpdateTime: {margin.UpdateTime}");
            var strData = JsonConvert.SerializeObject(margin);
            clientTCPService.SendData(strData, OutPacketType.MarginInfo);
            if (mBridgeClient != null)
                mBridgeClient.SendMarginInfo(margin);
            MarginInfo margin_viop = null;
            if (acc.spot_web.Status == ChannelStatus.LoggedOn)
            {
                //viop_web.SessionID = spot_web.SessionID;
                try
                {
                    acc.viop_web.SetSessionID(acc.spot_web.accDetail.SessionID);
                    margin_viop = acc.viop_web.GetMargin();
                }
                catch { }
            }

            if (margin_viop == null)
            {
                margin_viop = new MarginInfo();
                margin_viop.APIConnected = false;
                margin_viop.UpdateTime = DateTime.Now;

            }
            margin_viop.AccountID = acc.AccountID;
            margin_viop.AccountName = acc.AccountName;
            margin_viop.ChannelName = acc.viop_web.ChannelName;
            //.WriteLine($"Viop Margin: {margin_viop.AccountName}, Viop Cash: {margin_viop.Cash}, UpdateTime: {margin_viop.UpdateTime}");

            strData = JsonConvert.SerializeObject(margin_viop);
            clientTCPService.SendData(strData, OutPacketType.MarginInfo);

            if (mBridgeClient != null)
                mBridgeClient.SendMarginInfo(margin_viop);
        }

        private static void KillSpreadEngine()
        {
            /*  try
              {
                  Process[] processes = Process.GetProcessesByName("SpreadEngine");
                  foreach (Process process in processes)
                  {
                      process.Kill();
                      return;
                  }
              }
              catch (Exception ex)
              {
                  Console.WriteLine($"ProcessKill hata oluştu: {ex.Message}");
              }*/
        }

        internal void ProcUserCmd(string? cmd)
        {


        }


    }
}
