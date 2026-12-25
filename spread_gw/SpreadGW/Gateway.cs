using Microsoft.Extensions.Configuration;
using Newtonsoft.Json;
using spreadgw;
using SpreadGW.DB;
using SpreadGW.Engine;
using SpreadGW.Geneks;
using SpreadGW.Pipe;
using SpreadGW.Positions;
using SpreadGW.SPAN;
using SpreadGW.Web;
using System.Text.Json;

namespace SpreadGW
{
    /// <summary>
    /// Engine ile tarayıcılar (ve mobil köprü) arasındaki iş mantığı.
    ///  - Engine olayları  → iş kuralları/DB → <see cref="WebBridge"/> (tipli, hesap bazlı)
    ///  - Web komutları    → doğrulama → <see cref="EngineLink"/>
    /// </summary>
    public class Gateway(WebBridge web)
    {
        private readonly LadderCache _ladderCache = new();
        private readonly OHLCManager ohlcManager = new();
        private System.Timers.Timer tmrOneSec;
        private int cntMarginSent = 30;
        private int cntPosSent = 3;

        private MBridgeClient mBridgeClient = null;

        // Mobil tarafin OP abonelikleri. ds_client ve mBridgeClient ayri thread'lerden
        // dokundugu icin erisim _mobileBookSubsLock ile korunuyor.
        private readonly HashSet<long> _mobileBookSubs = new();
        private readonly object _mobileBookSubsLock = new();

        // İşlenmiş gerçekleşmeler. Anahtar (OrderToken, MatchID): kendi emirlerimiz birbiriyle eşleşince
        // alış ve satış bacağı aynı MatchID ile gelir, yalnız MatchID'ye bakmak ikinci bacağı düşürür.
        private readonly HashSet<(string OrderToken, string MatchID)> all_executions = new();
        private readonly object syncExec = new();

        private DSClient ds_client;
        private EngineLink _engine;

        /// <summary>Son teminat bilgileri (hesap|kanal → bilgi); yeni bağlanan web istemcileri için.</summary>
        private readonly System.Collections.Concurrent.ConcurrentDictionary<string, MarginInfo> _lastMargins = new();

        /// <summary>
        /// Gateway'i başlatır. Config, web host'u tarafından (appsettings.json + appsettings.Local.json + env) sağlanır.
        /// </summary>
        public void Start(IConfiguration config)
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
                AppSettings.MBridgePort = int.Parse(config["connections:MBridgePort"] ?? "0");
                AppLogger.Instance.Log("INFO", $"MBridgeIP: {AppSettings.MBridgeIP}");
                AppLogger.Instance.Log("INFO", $"MBridgePort: {AppSettings.MBridgePort}");
            }
            AppLogger.Instance.Log("INFO", $"ChartDBPath: {AppSettings.ChartDBPath}");
            SpreadDB.DBPath = AppSettings.SpreadDBPath;
            ChartDB.DBPath = AppSettings.ChartDBPath;
            SymbolStore.Instance.Init();

            // Engine bağlantısı komutlardan önce hazır olmalı
            ds_client = new DSClient(config["connections:EngineSocket"] ?? "/tmp/my_gateway_socket");
            _engine = new EngineLink(ds_client);

            tmrOneSec = new System.Timers.Timer(1000);
            tmrOneSec.Elapsed += TmrOneSec_Elapsed;
            tmrOneSec.Start();

            TicketIDGenerator.Init();
            SpreadCalculator.Instance.OnSpreadCalculated += Calculator_OnSpreadCalculated;
            LoadPairs();

            CheckAndLoadSpanFile();

            var acc_defs = SpreadDB.Instance.GetAccounts();
            foreach (var def in acc_defs)
            {
                Account acc = new Account(def.AccountID);
                acc.AccountName = def.AccountName;
                AccountManager.Instance.AddAccount(acc);
                acc.StartSpotWeb();
                SendMarginInfo(acc);
            }
            LoadProcessedExecutions();
            CheckOfflineMessages();

            ds_client.OnMarketData += OnMarketDataUpdate;
            ds_client.OnTicketChanged += Pipesrv_OnTicketChange;
            ds_client.OnMarketTime += (_, e) => web.MarketTime(e.Second);
            ds_client.OnExchangeOrder += Pipesrv_OnExchangeOrderUpdate;
            ds_client.OnExchangeExecution += Pipesrv_OnExecution;
            ds_client.OnJobChanged += Pipesrv_OnJobChanged;
            ds_client.OnStopOrderChanged += Pipesrv_OnStopOrderChanged;
            ds_client.OnLadderSnapshot += OnLadderSnapshotReceived;
            ds_client.OnLadderDelta += OnLadderDeltaReceived;
            ds_client.OnIndexValue += (_, e) => web.PublishIndex(IndexValueDto.From(e.Value, e.Timestamp));
            ohlcManager.OnBarUpdated += web.PublishBar;
            ds_client.OnConnected += (_, _) => _ = ResubscribeLaddersAsync();
            ds_client.OnDisconnected += (_, _) => _ladderCache.Reset();

            _ = ds_client.ConnectWithRetryAsync();

            BulletinManager.DownloadPrevCloseBulletins();

            var mbridgeKey = config["connections:MBridgeDeviceKey"];
            if (!string.IsNullOrEmpty(AppSettings.MBridgeIP) && !string.IsNullOrEmpty(mbridgeKey))
            {
                AppLogger.Instance.Log("INFO", $"Connecting to MBridge at {AppSettings.MBridgeIP}:{AppSettings.MBridgePort}...");
                mBridgeClient = new MBridgeClient(AppSettings.MBridgeIP, AppSettings.MBridgePort, mbridgeKey, true);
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
            else if (!string.IsNullOrEmpty(AppSettings.MBridgeIP))
            {
                AppLogger.Instance.Log("WARNING", "MBridge devre dışı: connections:MBridgeDeviceKey tanımlı değil.");
            }
        }

        // Restart sonrası engine'in tekrar gönderdiği gerçekleşme deftere ikinci kez işlenmesin.
        private void LoadProcessedExecutions()
        {
            try
            {
                lock (syncExec)
                    foreach (var key in SpreadDB.Instance.GetRecentExecutionKeys())
                        all_executions.Add(key);
                AppLogger.Instance.Log("INFO", $"{all_executions.Count} islenmis gerceklesme yuklendi.");
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Islenmis gerceklesmeler okunamadi, tekrar gelenler ayirt edilemeyecek: {ex.Message}");
            }
        }

        private void LoadPairs()
        {
            var pairs = SpreadDB.Instance.GetPairList();
            PairStore.Clear();
            foreach (var pd in pairs)
                if (pd.FutureExpireDate >= DateTime.Now.Date)
                    PairStore.AddDef(pd);
            SpreadCalculator.Instance.SetPairs(pairs);
        }

        // =====================================================================
        //  Mobil köprü (MBridge) komutları
        // =====================================================================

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
            if (req == null) return;
            await _engine.CancelOrderAsync(req.account_id, req.order_token, req.channel);
        }

        private async Task HandleMobile_UpdateManualOrder(JsonElement element)
        {
            MCUpdateOrder req = JsonConvert.DeserializeObject<MCUpdateOrder>(element.GetRawText());
            if (req == null || string.IsNullOrEmpty(req.order_token))
                return;
            await _engine.ReplaceOrderAsync(req.account_id, req.order_token, req.orderbook_id, req.channel ?? "",
                req.side ?? "", (long)Math.Round(req.price), req.quantity);
        }

        private async Task HandleMobile_ManualOrder(JsonElement element)
        {
            MCManualOrder req = JsonConvert.DeserializeObject<MCManualOrder>(element.GetRawText());
            if (req == null) return;

            // Kayan nokta artığı yuvarlanır; gerçekten kesirli fiyat ise ölçeklenmemiş demektir, gönderilmez.
            // (Engine 0 fiyatı "karşı taraf fiyatı" sayar; küçük bir değer 0'a yuvarlanmamalı.)
            double rounded = Math.Round(req.price);
            if (!(Math.Abs(req.price - rounded) < 0.001) || rounded < 0 || rounded > int.MaxValue
                || (rounded == 0 && req.price != 0))
            {
                AppLogger.Instance.Log("ERROR", $"Mobil emir reddedildi, gecersiz fiyat: {req.price} " +
                    $"(hesap {req.account_id}, orderbook {req.orderbook_id}, kullanici {req.user_name})");
                return;
            }

            await _engine.ManualOrderAsync(req.account_id, req.user_name, "X", req.side, req.orderbook_id, 0,
                (int)rounded, req.quantity, req.timeInForce, "");
        }

        private async Task HandleMobile_TicketCancel(JsonElement element)
        {
            MCCancelTicket req = JsonConvert.DeserializeObject<MCCancelTicket>(element.GetRawText());
            if (req == null) return;
            await _engine.CancelTicketAsync(req.ticket_id);
        }

        private async Task HandleMobile_TicketUpdate(JsonElement element)
        {
            MCUpdateTicket req = JsonConvert.DeserializeObject<MCUpdateTicket>(element.GetRawText());
            if (req == null) return;
            await _engine.ReplaceTicketAsync(req.ticket_id, req.account_id, req.px);
        }

        private async Task HandleMobile_NewTicket(JsonElement data)
        {
            MCNewTicket mticket = JsonConvert.DeserializeObject<MCNewTicket>(data.GetRawText());
            if (mticket == null) return;
            await SubmitTicketAsync(mticket.account_id, mticket.pair_id, mticket.side, mticket.qty, mticket.px,
                execType: 1, execParams: "", owner: mticket.owner);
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

        // =====================================================================
        //  Engine olayları
        // =====================================================================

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
            web.JobUpdated(job);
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
            var so = new StopOrderInfo
            {
                StopOrderId = e.StopOrderID,
                OrderbookId = e.OrderbookID,
                Side = e.Side,
                Qty = e.Qty,
                RuleType = e.RuleType,
                RuleValue = (decimal)e.RuleValue,
                Status = e.Status,
                AccountId = e.AccountID
            };
            SpreadDB.Instance.SaveStopOrder(so);
            web.StopOrderUpdated(so);
        }

        private decimal PriceMultiplier(long orderbookId) =>
            SymbolStore.Instance.GetSymbolByOrderBookID(orderbookId)?.PriceMultiplier ?? 0m;

        private void OnLadderSnapshotReceived(object? sender, spreadgw.LadderSnapshot snap)
        {
            _ladderCache.ApplySnapshot(snap);
            if (_ladderCache.TryGetBook(snap.OrderbookId, out var book))
                web.LadderSnapshot(LadderSnapshotDto.From(book, PriceMultiplier(snap.OrderbookId)));
        }

        private void OnLadderDeltaReceived(object? sender, spreadgw.LadderDelta delta)
        {
            _ladderCache.ApplyDelta(delta);
            var mult = PriceMultiplier(delta.OrderbookId);
            decimal P(long raw) => mult == 0 ? raw : raw / mult;
            for (int i = 0; i < delta.LevelsLength; i++)
            {
                var lv = delta.Levels(i)!.Value;
                web.LadderLevel(delta.OrderbookId, P(delta.Vwap), lv.Side, new LadderLevelDto(P(lv.Price), lv.Qty, lv.Count));
            }
        }

        private void Pipesrv_OnExecution(object? sender, Exch_execution e)
        {
            lock (syncExec)
            {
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
                    // Engine tanımı bulamadığında 1 gönderir; o durumda orderbook tablosundaki değer esastır.
                    ContractSize = e.ContractSize > 1 ? e.ContractSize : symDef.ContractSize,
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
                    if (!all_executions.Add((execution.OrderToken ?? "", execution.MatchID ?? "")))
                    {
                        Console.WriteLine($"Already has execution: {execution.OrderToken} / {execution.MatchID}");
                        return;
                    }

                    // bist_execution client'a gonderilmiyor; ortalama gerceklesme fiyati
                    // engine tarafinda hesaplanip bist_order icinde AvgPrice olarak geliyor.
                    if (AccountManager.Instance.TryGetAccount(execution.AccountID, out var account))
                    {
                        account.Positions.AddTrade(execution);
                        // Pair'siz (ladder / elle) gerceklesmede pair 0 pozisyonu olusturulmasin
                        if (execution.PairID > 0)
                        {
                            var ppos = account.Positions.GetPairPosition(execution.PairID);
                            account.Positions.CalcPairAvgSpread(ppos);
                            web.PairPositionUpdated(ppos);
                        }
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
                return;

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
            web.OrderUpdated(order);
        }

        private void OnMarketDataUpdate(object? sender, MarketData e)
        {
            try
            {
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
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", "OnMarketDataUpdate exception: " + ex.Message);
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
                    SpreadDB.Instance.SaveTicket(existingTicket);
                    web.TicketUpdated(existingTicket);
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
            web.PublishPair(pair);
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
                    SendMarginInfo(acc);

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
                }
                cntPosSent = 3;
            }

            try
            {
                foreach (var acc in AccountManager.Instance.GetAllAccounts())
                    SendSymbolPrices(acc);
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", "Error On Sending Symbol Prices: " + ex.Message);
            }

            // Günlük kapanış: bültenleri indir ve süreci sonlandır (systemd Restart=always ile yeniden başlar).
            if (DateTime.Now.Hour == 22 && DateTime.Now.Minute == 0)
            {
                BulletinManager.DownloadTodayBulletins();
                AppLogger.Instance.Log("INFO", "SpreadGW Terminating..");
                System.Environment.Exit(0);
            }
        }

        // Pair'i olmayan semboller (ladder'dan girilen manuel emirler vb.) pair tick'lerinde yer almaz;
        // pozisyon K/Z'si icin fiyat dogrudan sembolden gonderilir.
        private void SendSymbolPrices(Account acc)
        {
            var prices = new List<SymbolPriceDto>();
            foreach (var pos in acc.Positions.GetSymbolPositionSummary())
            {
                var sym = SymbolStore.Instance.GetSymbolByCode(pos.Symbol)
                    ?? SymbolStore.Instance.GetSymbolByCode(pos.Symbol + ".E"); // defter ".E" ekini atar
                if (sym != null && (sym.Bid > 0 || sym.Ask > 0))
                    prices.Add(new SymbolPriceDto(pos.Symbol, sym.Bid, sym.Ask, sym.ContractSize));
            }
            web.SymbolPrices(acc.AccountID, prices);
        }

        private void SendOpenPosSum(Account acc)
        {
            var lst = acc.Positions.GetSymbolPositionSummaryDiff();
            web.SymbolPositionsChanged(acc.AccountID, lst);

            // Mobil köprü hesabın listesini komple değiştirir: fark değil tam liste gitmeli.
            if (mBridgeClient != null)
                _ = mBridgeClient.SendSymbolPositions(acc.AccountID,
                    BuildSymbolPositionRows(acc.Positions.GetSymbolPositionSummary()));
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
            _lastMargins[$"{acc.AccountID}|{margin.ChannelName}"] = margin;
            web.MarginUpdated(margin);
            if (mBridgeClient != null)
                mBridgeClient.SendMarginInfo(margin);

            MarginInfo margin_viop = null;
            if (acc.spot_web.Status == ChannelStatus.LoggedOn)
            {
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
            _lastMargins[$"{acc.AccountID}|{margin_viop.ChannelName}"] = margin_viop;
            web.MarginUpdated(margin_viop);

            if (mBridgeClient != null)
                mBridgeClient.SendMarginInfo(margin_viop);
        }

        // =====================================================================
        //  Web komutları (TradingHub'dan; hesap yetkisi hub'da kontrol edilmiş olarak gelir)
        // =====================================================================

        public Task<CommandResult> NewTicketAsync(NewTicketCmd c, CommandUser u) =>
            SubmitTicketAsync(c.AccountId, c.PairId, c.Side, c.Quantity, c.Spread, c.ExecType, c.ExecParams ?? "", u.UserName);

        /// <summary>Yeni ticket: pozisyon kontrolü → engine. Sonuç her durumda kaydedilir ve yayınlanır.</summary>
        private async Task<CommandResult> SubmitTicketAsync(long accountId, long pairId, string side, long quantity,
            double spread, int execType, string execParams, string owner)
        {
            if (side != "Buy" && side != "Sell") return CommandResult.Fail("Geçersiz yön (Buy/Sell).");
            if (quantity <= 0) return CommandResult.Fail("Miktar sıfırdan büyük olmalı.");
            if (!AccountManager.Instance.TryGetAccount(accountId, out var account))
                return CommandResult.Fail("Hesap bulunamadı.");

            BaseTicket ticket = new BaseTicket
            {
                TicketID = TicketIDGenerator.NewID(),
                AccountID = accountId,
                PairID = pairId,
                Quantity = quantity,
                CumQty = 0,
                LeavesQty = quantity,
                Spread = spread,
                AvgSpread = 0,
                Side = side,
                ExecType = (ExecutionType)execType,
                Owner = owner,
                Status = "Pending",
                ExecParams = execParams,
                TimeStamp = DateTime.Now,
            };

            var pair_def = PairStore.GetPairDef(pairId);
            if (pair_def == null)
            {
                Reject(ticket, "Undefined Pair");
            }
            else
            {
                ticket.Ticker = $"{pair_def.SpotSymbol} {pair_def.FutureExpireDate.Month:00}";

                if (CheckPairPosition(ticket) || pair_def.PairType == 1 /*FRA*/)
                {
                    if (!await _engine.NewTicketAsync(ticket))
                        Reject(ticket, "Spread Engine not running");
                }
                // CheckPairPosition false döndüyse ticket zaten Rejected ve gerekçesi dolu
            }

            account.Tickets.UpdateTicket(ticket);
            SpreadDB.Instance.SaveTicket(ticket);
            web.TicketUpdated(ticket);
            if (mBridgeClient != null)
                _ = mBridgeClient.SendTicketUpdate(ticket);

            return ticket.Status == "Rejected"
                ? new CommandResult(false, ticket.Reason, ticket.TicketID)
                : CommandResult.Success(ticket.TicketID);
        }

        private static void Reject(BaseTicket t, string reason)
        {
            t.LeavesQty = 0;
            t.Status = "Rejected";
            t.Reason = reason;
        }

        public async Task<CommandResult> ReplaceTicketAsync(ReplaceTicketCmd c) =>
            Result(await _engine.ReplaceTicketAsync(c.TicketId, c.AccountId, c.Spread));

        public async Task<CommandResult> CancelTicketAsync(CancelTicketCmd c) =>
            Result(await _engine.CancelTicketAsync(c.TicketId));

        public async Task<CommandResult> ManualOrderAsync(ManualOrderCmd c, CommandUser u)
        {
            if (c.Market != "S" && c.Market != "V") return CommandResult.Fail("Geçersiz piyasa (S/V).");
            if (c.Qty <= 0) return CommandResult.Fail("Miktar sıfırdan büyük olmalı.");
            var sym = SymbolStore.Instance.GetSymbolByOrderBookID(c.OrderbookId);
            if (sym == null) return CommandResult.Fail("Sembol bulunamadı.");

            int rawPrice = (int)Math.Round(c.Price * sym.PriceMultiplier);
            return Result(await _engine.ManualOrderAsync(c.AccountId, u.UserName, c.Market, c.Side, c.OrderbookId,
                c.PairId, rawPrice, c.Qty, c.OffHours ? 1 : 0, u.ShortCode));
        }

        public async Task<CommandResult> ReplaceOrderAsync(ReplaceOrderCmd c)
        {
            var sym = SymbolStore.Instance.GetSymbolByOrderBookID(c.OrderbookId);
            if (sym == null) return CommandResult.Fail("Sembol bulunamadı.");
            long rawPrice = (long)Math.Round(c.Price * sym.PriceMultiplier);
            return Result(await _engine.ReplaceOrderAsync(c.AccountId, c.OrderToken, c.OrderbookId, c.Channel, c.Side, rawPrice, c.Qty));
        }

        public async Task<CommandResult> CancelOrderAsync(CancelOrderCmd c)
        {
            if (string.IsNullOrEmpty(c.Channel)) return CommandResult.Fail("Kanal bilgisi eksik.");
            return Result(await _engine.CancelOrderAsync(c.AccountId, c.OrderToken, c.Channel));
        }

        public async Task<CommandResult> StopOrderAsync(StopOrderCmd c)
        {
            var so = new StopOrderInfo
            {
                StopOrderId = c.StopOrderId is null or <= 0 ? TicketIDGenerator.NewStopOrderID() : c.StopOrderId.Value,
                OrderbookId = c.OrderbookId,
                Side = c.Side,
                Qty = c.Qty,
                RuleType = c.RuleType,
                RuleValue = c.RuleValue,
                Status = c.Status,
                AccountId = c.AccountId,
            };
            return await _engine.StopOrderAsync(so) ? CommandResult.Success(so.StopOrderId) : EngineDown();
        }

        public async Task<CommandResult> CancelStopOrderAsync(CancelStopOrderCmd c) =>
            Result(await _engine.CancelStopOrderAsync(c.StopOrderId));

        public async Task<CommandResult> JobAsync(JobCmd c, CommandUser u)
        {
            long jobId = c.JobId is null or 0 ? TicketIDGenerator.NewID() : c.JobId.Value;
            AppLogger.Instance.Log("INFO", $"Job: account={c.AccountId} type={c.JobType} status={c.Status} user={u.UserName}");
            return await _engine.JobAsync(jobId, c.JobType, c.AccountId, u.UserName, c.JobName, c.Status, c.Parameters)
                ? CommandResult.Success(jobId) : EngineDown();
        }

        /// <summary>Pair tanımlarını DB'den yeniden yükler (admin).</summary>
        public async Task<CommandResult> ReloadPairsAsync()
        {
            try
            {
                // Engine orderbook tablosunu çalışırken doldurmuş olabilir: önce sembolleri tazele
                SymbolStore.Instance.Init();
                LoadPairs();
            }
            catch (Exception ex) { return CommandResult.Fail("Pair'ler yüklenemedi: " + ex.Message); }
            web.PairsChanged();
            return Result(await _engine.GenericMsgAsync("reload_pairs", ""));
        }

        /// <summary>Engine endeks tanımlarını (indices + indice_stocks) DB'den yeniden yükler (admin).</summary>
        public async Task<CommandResult> ReloadIndicesAsync() =>
            Result(await _engine.GenericMsgAsync("reload_indices", ""));

        /// <summary>Aracı kurum web servisine yeniden login.</summary>
        public CommandResult BrokerLogin(long accountId)
        {
            if (!AccountManager.Instance.TryGetAccount(accountId, out var account)) return CommandResult.Fail("Hesap bulunamadı.");
            account.StartSpotWeb();
            return CommandResult.Success();
        }

        /// <summary>Pozisyonları DB'den yeniden kurar.</summary>
        public CommandResult ReloadPositions(long accountId)
        {
            if (!AccountManager.Instance.TryGetAccount(accountId, out var account)) return CommandResult.Fail("Hesap bulunamadı.");
            account.Positions.Init(accountId);
            web.PositionsReloaded(accountId);
            return CommandResult.Success();
        }

        /// <summary>Sembol açık pozisyonlarını aracı kurum raporundan yeniden kurar.</summary>
        public CommandResult RebuildSymbolPositions(long accountId)
        {
            if (!AccountManager.Instance.TryGetAccount(accountId, out var account)) return CommandResult.Fail("Hesap bulunamadı.");
            string? error = account.Positions.RebuildSymbolOpenPositionsFromReport(account.AccountName, account.spot_web, account.viop_web);
            if (error != null) return CommandResult.Fail(error);
            web.PositionsReloaded(accountId);
            return CommandResult.Success();
        }

        /// <summary>Pair'in spot/vadeli sembolleri; aktif listede yoksa (vadesi geçmiş) DB'den.</summary>
        private static PairDef? FindPairDef(long pairId) =>
            PairStore.GetPairDef(pairId) ?? SpreadDB.Instance.GetPairDefAny(pairId);

        private static string[] PairSymbols(PairDef def) =>
            new[] { SymbolPositionBook.NormalizeSymbol(def.SpotSymbol), def.FutureSymbol ?? "" }
                .Where(s => s.Length > 0).Distinct().ToArray();

        /// <summary>Pair'in sembollerinde hiçbir pair'e bağlanmamış gerçekleşmeler. Pair yoksa null.</summary>
        public List<UnassignedExecutionDto>? GetUnassignedExecutions(long accountId, long pairId, int days)
        {
            var def = FindPairDef(pairId);
            if (def == null) return null;
            return SpreadDB.Instance.GetUnassignedExecutions(accountId, PairSymbols(def), DateTime.Today.AddDays(-days))
                .Select(UnassignedExecutionDto.From).ToList();
        }

        /// <summary>
        /// Seçilen gerçekleşmeleri spread pozisyonuna bağlar (ör. reddedilen spot bacağı ladder'dan
        /// tamamlandığında). DB'de pairid yazılır, pair pozisyonu ve ortalama spread güncellenir.
        /// </summary>
        public CommandResult AssignExecutionsToPair(AssignExecutionsCmd c, CommandUser user)
        {
            if (c.ExecutionIds is not { Length: > 0 }) return CommandResult.Fail("Gerçekleşme seçilmedi.");
            if (!AccountManager.Instance.TryGetAccount(c.AccountId, out var account)) return CommandResult.Fail("Hesap bulunamadı.");
            var def = FindPairDef(c.PairId);
            if (def == null) return CommandResult.Fail("Pair bulunamadı.");

            List<PairExecutionRow> rows;
            try
            {
                rows = SpreadDB.Instance.AssignExecutionsToPair(c.AccountId, c.PairId, c.ExecutionIds.Distinct().ToArray(), PairSymbols(def));
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"AssignExecutionsToPair: {ex.Message}");
                return CommandResult.Fail("Gerçekleşmeler bağlanamadı: " + ex.Message);
            }
            if (rows.Count == 0)
                return CommandResult.Fail("Seçilen gerçekleşmeler zaten bir pair'e bağlı ya da bu pair'in sembollerinden değil.");

            var pos = account.Positions.ApplyAssignedExecutions(c.PairId, rows);
            web.PairPositionUpdated(pos);
            AppLogger.Instance.Log("INFO",
                $"Gerceklesme pair'e baglandi: hesap {c.AccountId}, pair {c.PairId}, kullanici {user.UserName}, " +
                $"[{string.Join(", ", rows.Select(r => $"#{r.Id} {r.Symbol} {r.Side} {r.Qty}@{r.Price}"))}] -> " +
                $"vadeli {pos.Future_Quantity}, spot {pos.Spot_Quantity}, ort.spd {pos.AvgSpread}");
            return CommandResult.Success(rows.Count);
        }

        /// <summary>Aracı kurum (back office) pozisyonlarını çekip yayınlar.</summary>
        public CommandResult RequestBackOfficePositions(long accountId)
        {
            if (!AccountManager.Instance.TryGetAccount(accountId, out var account)) return CommandResult.Fail("Hesap bulunamadı.");
            try
            {
                if (account.viop_web != null)
                {
                    var v = account.viop_web.GetPositions().Select(p => new BackOfficePositionDto(
                        accountId, "V", p.Symbol, p.StartOfDayLong - p.StartOfDayShort, p.NetPosition)).ToList();
                    web.BackOfficePositions(accountId, "V", v);
                }
                if (account.spot_web != null)
                {
                    var s = account.spot_web.GetPortfolio().Select(p => new BackOfficePositionDto(
                        accountId, "S", p.Symbol, 0, p.Qty)).ToList();
                    web.BackOfficePositions(accountId, "S", s);
                }
                return CommandResult.Success();
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Back office pozisyonları alınamadı: {ex.Message}");
                return CommandResult.Fail("Aracı kurum pozisyonları alınamadı: " + ex.Message);
            }
        }

        /// <summary>
        /// Ladder aboneliği. Önbellekte varsa snapshot hemen döner; yoksa engine'e abone olunur ve
        /// snapshot geldiğinde gruba yayınlanır.
        /// </summary>
        public async Task<LadderSnapshotDto?> SubscribeLadderAsync(long orderbookId)
        {
            _ladderCache.Want(orderbookId);
            if (_ladderCache.TryGetBook(orderbookId, out var book))
                return LadderSnapshotDto.From(book, PriceMultiplier(orderbookId));

            await SendLadderSubscribeAsync(orderbookId);
            return null;
        }

        /// <summary>
        /// Engine bağlı değilse göndermez (bağlanınca <see cref="ResubscribeLaddersAsync"/> gönderir);
        /// gönderim başarısızsa işareti kaldırır ki sonraki istekte tekrar denensin.
        /// </summary>
        private async Task SendLadderSubscribeAsync(long orderbookId)
        {
            if (_engine is null || ds_client?.IsConnected != true) return;
            if (!_ladderCache.TryMarkSubscribed(orderbookId)) return;
            if (!await _engine.LadderSubscribeAsync(orderbookId))
            {
                _ladderCache.UnmarkSubscribed(orderbookId);
                AppLogger.Instance.Log("WARNING", $"Ladder aboneliği gönderilemedi: {orderbookId}");
            }
        }

        /// <summary>Engine'e (yeniden) bağlanınca web'den istenmiş tüm ladder'lara tekrar abone olur.</summary>
        private async Task ResubscribeLaddersAsync()
        {
            try
            {
                var ids = _ladderCache.Reset();
                foreach (var id in ids)
                    await SendLadderSubscribeAsync(id);
                if (ids.Length > 0)
                    AppLogger.Instance.Log("INFO", $"Ladder abonelikleri yenilendi: {ids.Length}");
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Ladder abonelikleri yenilenemedi: {ex.Message}");
            }
        }

        // =====================================================================
        //  Web için anlık durum (ilk yükleme / yeniden bağlanma)
        // =====================================================================

        public AccountSnapshot? GetAccountSnapshot(long accountId)
        {
            if (!AccountManager.Instance.TryGetAccount(accountId, out var acc)) return null;
            return new AccountSnapshot(
                acc.Tickets.GetTickets().Select(TicketDto.From).OrderByDescending(t => t.TimeStamp).ToList(),
                (SpreadDB.Instance.GetOrders() ?? []).Where(o => o.AccountID == accountId).Select(OrderDto.From)
                    .OrderByDescending(o => o.TimeStamp).ToList(),
                acc.Positions.GetAllPairPositions().Select(PairPositionDto.From).ToList(),
                acc.Positions.GetSymbolPositionSummary().Select(SymbolPositionDto.From).ToList(),
                _lastMargins.Values.Where(m => m.AccountID == accountId).ToList());
        }

        /// <summary>Pair/zaman dilimi için bellekteki açık bar (grafik geçmişine eklenir; DB yazımı kuyrukta gecikebilir).</summary>
        public OHLC? GetCurrentBar(long pairId, string frame) => ohlcManager.GetCurrentBar(pairId, frame);

        public IEnumerable<SymbolDto> GetSymbols() =>
            SymbolStore.Instance.GetAllSymbols().Select(s => new SymbolDto(
                s.OrderBookID, s.Code, s.ProductType, s.ContractSize, s.PriceMultiplier, s.ExpireDate, s.Bid, s.Ask));

        private static CommandResult Result(bool sent) => sent ? CommandResult.Success() : EngineDown();
        private static CommandResult EngineDown() => CommandResult.Fail("Spread Engine'e ulaşılamıyor.");

        // =====================================================================
        //  Yardımcılar
        // =====================================================================

        private static bool IsShortSellEnabled(BaseTicket ticket)
        {
            var exec_params = (ticket.ExecParams ?? "").Split(';');
            foreach (var p in exec_params)
            {
                var kv = p.Split(':');
                if (kv.Length == 2 && kv[0] == "ss" && kv[1] == "1")
                    return true;
            }
            return false;
        }

        private static long GetContractSize(BaseTicket ticket)
        {
            var exec_params = (ticket.ExecParams ?? "").Split(';');
            foreach (var p in exec_params)
            {
                var kv = p.Split(':');
                if (kv.Length == 2 && kv[0] == "cs" && long.TryParse(kv[1], out var cs))
                    return cs;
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
                        Reject(ticket, "Pair Not Found!");
                        return false;
                    }

                    var fut_contr = SymbolStore.Instance.GetSymbolByOrderBookID(pair.FutureOBookID);
                    if (fut_contr == null)
                    {
                        Reject(ticket, "Future Symbol Not Found!");
                        return false;
                    }

                    long contract_size = GetContractSize(ticket);
                    if (contract_size == 0)
                        contract_size = fut_contr.ContractSize;

                    long working_spot = account.Tickets.GetWorkingQty(ticket.PairID);
                    long tot_spot_need = (working_spot + ticket.Quantity) * contract_size;

                    //önce spot long pozisyonları kapatmalı. short sell için izinli olsa bile.
                    if (position.Spot_Quantity > 0 && IsShortSellEnabled(ticket))
                    {
                        Reject(ticket, "You should close your long spot position first!");
                        return false;
                    }

                    if (tot_spot_need > position.Spot_Quantity && !IsShortSellEnabled(ticket))
                    {
                        Reject(ticket, $"Not enough long spot position! (spot {position.Spot_Quantity}, gereken {tot_spot_need} = ({working_spot} bekleyen + {ticket.Quantity}) x {contract_size})");
                        return false;
                    }

                    AppLogger.Instance.Log("INFO", $"Future_Quantity: {position.Future_Quantity}, ticket.LeavesQty: {ticket.LeavesQty}");
                }
                return true;
            }
            else return false;
        }
    }
}
