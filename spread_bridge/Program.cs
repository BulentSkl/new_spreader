using System;
using System.Data.SqlTypes;
using System.Text.Json;
using System.Threading.Tasks;

namespace bs_bridge
{
    class Program
    {

        static string GetUserName(string srv_name, string deviceKey)
        {
            string file_name = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, srv_name + ".users");
            Console.WriteLine("Looking for " + file_name);
            if (File.Exists(file_name))
            {
                var lines = File.ReadAllLines(file_name);
                foreach (var line in lines)
                {
                    var parts = line.Split(':');
                    if (parts.Length == 2)
                    {
                        if (parts[0].Trim() == deviceKey)
                        {
                            return parts[1].Trim();
                        }
                    }
                }
            }

            return "";
        }

        static async Task Main()
        {
            CancellationToken ct = new CancellationTokenSource().Token;
            DataStore dataStore = new DataStore();
            BridgeConfig config = BridgeConfig.Load();
            var srv_mobile = new TcpSslServer(config.MobilePort, config.CertFullPath, "mobile", config.CertPassword);
            var srv_gw = new TcpSslServer(config.GatewayPort, config.CertFullPath, "gateway", config.CertPassword);
            HashSet<long> subscribed_symbols = new HashSet<long>();
            object subs_lock = new object();
            // Logları göster
            srv_mobile.Logged += (s, e) => Console.WriteLine($"[MOBILE] {e.Level}: {e.Message}");
            srv_gw.Logged += (s, e) => Console.WriteLine($"[GW] {e.Level}: {e.Message}");

            // Device key validation için event handler (async)
            srv_mobile.ValidateDeviceKeyRequested += async (sender, args) =>
            {
                var user_name = GetUserName(srv_mobile.ServerName, args.DeviceKey);
                if (user_name != "")
                {
                    args.IsValid = true;
                    args.UserName = user_name;
                }
            };

            srv_gw.ValidateDeviceKeyRequested += async (sender, args) =>
                      {
                          await Task.Delay(50);
                          if (args.DeviceKey == config.GatewayDeviceKey) args.IsValid = true;
                      };


            /*********** Mobile Client Handlers **********************/

            srv_mobile.Handlers["R"] = async (payload, ctx) =>
              {
                  //refresh all data
                  await ctx.SendAsync("R", new
                  {
                      tickets = dataStore.GetTickets(),
                      accounts = dataStore.GetAccounts(),
                      market_data = dataStore.GetMarketDatas(),
                      account_summaries = dataStore.GetAccountSummaries(),
                      symbols = dataStore.GetSymbols(),
                      orders = dataStore.GetOrders(),
                      pair_positions = dataStore.GetPairPositions(),
                      symbol_positions = dataStore.GetSymbolPositions()
                  });
              };

            srv_mobile.Handlers["NT"] = async (payload, ctx) =>
            {
                MCNewTicket new_ticket = JsonSerializer.Deserialize<MCNewTicket>(payload.GetRawText());
                if (new_ticket != null)
                {
                    new_ticket.owner = ctx.UserName;
                    srv_gw.BroadcastData("NT", new_ticket);
                }
            };


            //Cancel Ticket
            srv_mobile.Handlers["CT"] = async (payload, ctx) =>
              {
                  MCCancelTicket cancelTicket = JsonSerializer.Deserialize<MCCancelTicket>(payload.GetRawText());
                  if (cancelTicket != null)
                  {
                      srv_gw.BroadcastData("CT", cancelTicket);
                  }
              };

            //Update Ticket
            srv_mobile.Handlers["UT"] = async (payload, ctx) =>
              {
                  MCUpdateTicket updateTicket = JsonSerializer.Deserialize<MCUpdateTicket>(payload.GetRawText());
                  if (updateTicket != null)
                  {
                      srv_gw.BroadcastData("UT", updateTicket);
                  }
              };

            //Manual order
            srv_mobile.Handlers["NO"] = async (payload, ctx) =>
              {
                  MCManualOrder manualOrder = JsonSerializer.Deserialize<MCManualOrder>(payload.GetRawText());
                  if (manualOrder != null)
                  {
                      manualOrder.user_name = ctx.UserName;
                      srv_gw.BroadcastData("NO", manualOrder);
                  }
              };

            //Cancel order
            srv_mobile.Handlers["CO"] = async (payload, ctx) =>
                  {
                      MCCancelOrder can_ord = JsonSerializer.Deserialize<MCCancelOrder>(payload.GetRawText());
                      if (can_ord != null)
                      {
                          can_ord.user_name = ctx.UserName;
                          // Emir duzeltildiyse borsadaki token degismistir
                          can_ord.order_token = dataStore.GetOrderByToken(can_ord.order_token ?? "")?.LiveToken ?? can_ord.order_token;
                          srv_gw.BroadcastData("CO", can_ord);
                      }
                  };

            //Update order price
            srv_mobile.Handlers["UO"] = async (payload, ctx) =>
                  {
                      MCUpdateOrder upd_ord = JsonSerializer.Deserialize<MCUpdateOrder>(payload.GetRawText());
                      if (upd_ord == null || string.IsNullOrEmpty(upd_ord.order_token))
                          return;

                      // Mobil sadece order_token + price gonderiyor; kalan alanlari
                      // store'daki emirden tamamliyoruz (GW replace icin hepsini istiyor).
                      Order existing = dataStore.GetOrderByToken(upd_ord.order_token);
                      if (existing == null)
                      {
                          Console.WriteLine("UO: unknown order token " + upd_ord.order_token);
                          return;
                      }

                      srv_gw.BroadcastData("UO", new
                      {
                          order_token = existing.LiveToken,
                          account_id = existing.AccountID,
                          orderbook_id = existing.OrderBookID,
                          channel = existing.Channel,
                          // add_order "B"/"S" -> "BUY"/"SELL" cevirdigi icin geri mapliyoruz
                          side = existing.Side == "BUY" ? "B" : "S",
                          price = upd_ord.price,
                          quantity = existing.Quantity,
                          user_name = ctx.UserName
                      });
                  };

            //Subscirbe/unsubscribe symbol price
            srv_mobile.Handlers["SOP"] = async (payload, ctx) =>
                  {
                      MCSubscribeBookPrice subscr = JsonSerializer.Deserialize<MCSubscribeBookPrice>(payload.GetRawText());
                      if (subscr == null || subscr.orderbook_id == 0)
                          return;

                      if (subscr.action == "subscribe")
                      {
                          lock (subs_lock)
                              subscribed_symbols.Add(subscr.orderbook_id);

                          Console.WriteLine("Subscribed to orderbook " + subscr.orderbook_id);

                          // Elimizdeki son fiyati hemen yolla. Once orderbook bazli
                          // BP store'u, yoksa pair market data'sina dus.
                          BookPrice bp = dataStore.GetBookPrice(subscr.orderbook_id);
                          if (bp != null)
                          {
                              srv_mobile.BroadcastData("OP", bp);
                          }
                          else
                          {
                              MarketData mdata = dataStore.GetMarketDataByBookID(subscr.orderbook_id);
                              if (mdata != null)
                              {
                                  if (mdata.f_book_id == subscr.orderbook_id)
                                      srv_mobile.BroadcastData("OP", new { orderbook_id = mdata.f_book_id, bid = mdata.f_bid, ask = mdata.f_ask });
                                  else if (mdata.s_book_id == subscr.orderbook_id)
                                      srv_mobile.BroadcastData("OP", new { orderbook_id = mdata.s_book_id, bid = mdata.s_bid, ask = mdata.s_ask });
                              }
                          }
                      }
                      else if (subscr.action == "unsubscribe")
                      {
                          lock (subs_lock)
                              subscribed_symbols.Remove(subscr.orderbook_id);

                          Console.WriteLine("Unsubscribed from orderbook " + subscr.orderbook_id);
                      }

                      // GW sadece abone olunan orderbook'lar icin BP gonderiyor,
                      // bu yuzden abonelik degisikligini yukari iletmek zorundayiz.
                      srv_gw.BroadcastData("SOP", new
                      {
                          orderbook_id = subscr.orderbook_id,
                          action = subscr.action
                      });
                  };



            /*********** Gateway Handlers **********************/

            srv_gw.Handlers["A"] = async (payload, ctx) =>
                           {
                               Account acc = JsonSerializer.Deserialize<Account>(payload.GetRawText());
                               if (acc != null)
                               {
                                   //Console.WriteLine($"Account received: {acc.account_id} - {acc.account_name}");
                                   dataStore.AddAccount(acc);
                               }
                           };

            srv_gw.Handlers["M"] = async (payload, ctx) =>
                           {
                               MarketData mdata = JsonSerializer.Deserialize<MarketData>(payload.GetRawText());
                               if (mdata == null)
                                   return;

                               dataStore.update_market_data(mdata);
                               srv_mobile.BroadcastData("MD", mdata);

                               // OP artik "BP" handler'inin isi; burada tekrar yayinlamiyoruz.
                             //  Console.WriteLine($"Market Data received: {mdata.ticker} - {mdata.f_bid}/{mdata.f_ask} - {mdata.s_bid}/{mdata.s_ask}");
                           };


            // Pair tanimi olmayan semboller de dahil, tek orderbook fiyati
            srv_gw.Handlers["BP"] = async (payload, ctx) =>
                           {
                               BookPrice bp = JsonSerializer.Deserialize<BookPrice>(payload.GetRawText());
                               if (bp == null)
                                   return;

                               dataStore.update_book_price(bp);

                               bool subscribed;
                               lock (subs_lock)
                                   subscribed = subscribed_symbols.Contains(bp.orderbook_id);

                               if (subscribed)
                                   srv_mobile.BroadcastData("OP", bp);
                           };

            // Spread (pair) pozisyonlari - hesap bazinda tam snapshot
            srv_gw.Handlers["PPL"] = async (payload, ctx) =>
                           {
                               PairPositionList ppl = JsonSerializer.Deserialize<PairPositionList>(payload.GetRawText());
                               if (ppl == null)
                                   return;

                               dataStore.update_pair_positions(ppl);
                               srv_mobile.BroadcastData("PPL", ppl);
                           };

            // Sembol acik pozisyonlari - hesap bazinda tam snapshot
            srv_gw.Handlers["SPL"] = async (payload, ctx) =>
                           {
                               SymbolPositionList spl = JsonSerializer.Deserialize<SymbolPositionList>(payload.GetRawText());
                              
                               if (spl == null)
                                   return;

                               dataStore.update_symbol_positions(spl);
                               srv_mobile.BroadcastData("SPL", spl);
                           };

            srv_gw.Handlers["T"] = async (payload, ctx) =>
                           {
                               Ticket tdata = JsonSerializer.Deserialize<Ticket>(payload.GetRawText());
                               if (tdata != null)
                               {
                                   // Console.WriteLine($"Ticket received: {tdata.id} - {tdata.ticker} - {tdata.status}");
                                   dataStore.update_ticket(tdata);
                                   srv_mobile.BroadcastData("T", tdata);
                               }
                           };

            srv_gw.Handlers["MI"] = async (payload, ctx) =>
            {
                MarginInfo mdata = JsonSerializer.Deserialize<MarginInfo>(payload.GetRawText());
                if (mdata != null)
                {
                    var acc_sum = dataStore.update_account_summary(mdata);
                    //   Console.WriteLine("Margin Info received for account " + acc_sum.account_name);
                    srv_mobile.BroadcastData("AS", acc_sum);
                }
            };

            srv_gw.Handlers["SL"] = async (payload, ctx) =>
            {
                List<Symbol> sym_list = JsonSerializer.Deserialize<List<Symbol>>(payload.GetRawText());
                if (sym_list != null)
                {
                    dataStore.update_symbols(sym_list);
                    //   srv_mobile.BroadcastData("SL", sym_list);
                }
            };

            srv_gw.Handlers["OL"] = async (payload, ctx) =>
            {
                List<Order> order_list = JsonSerializer.Deserialize<List<Order>>(payload.GetRawText());
                if (order_list != null)
                {
                    foreach (var order in order_list)
                    {
                        dataStore.add_order(order);
                    }
                }
            };

            srv_gw.Handlers["OU"] = async (payload, ctx) =>
            {
                // Console.WriteLine(payload.GetRawText());
                Order order = JsonSerializer.Deserialize<Order>(payload.GetRawText());
                if (order != null)
                {
                    dataStore.add_order(order);
                    srv_mobile.BroadcastData("OU", order);
                }
            };

            srv_mobile.Start();
            srv_gw.Start();

            //  saat 23:55'de kapanacak
            var now = DateTime.Now;
            var targetTime = now.Date.AddHours(23).AddMinutes(55);

            // 23:55'i geçtiyse yarına bak
            if (now >= targetTime)
            {
                targetTime = targetTime.AddDays(1);
            }

            var delay = targetTime - now;

            await Task.Delay(delay, ct).ConfigureAwait(false);

            await srv_mobile.StopAsync();

        }
    }
}
