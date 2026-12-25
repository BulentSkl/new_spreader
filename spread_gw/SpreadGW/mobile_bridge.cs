using System;
using System.Collections.Concurrent;
using System.Net.Security;
using System.Net.Sockets;
using System.Security.Cryptography.X509Certificates;
using System.Security.Policy;
using System.Text;
using System.Text.Json;
using System.Threading;
using System.Threading.Tasks;
using SpreadGW.DB;
using SpreadGW.Geneks;

namespace SpreadGW
{
    public enum LogLevel { Trace, Debug, Info, Warn, Error }

    public class LogEventArgs : EventArgs
    {
        public LogLevel Level { get; }
        public string Message { get; }
        public Exception? Exception { get; }
        public LogEventArgs(LogLevel level, string message, Exception? ex = null)
        {
            Level = level; Message = message; Exception = ex;
        }
    }

    public class MBEnvelope
    {
        public string MsgType { get; set; } = string.Empty;
        public JsonElement? Payload { get; set; }
    }


    public class MBridgeClient : IDisposable
    {
        private readonly string _host;
        private readonly int _port;
        private readonly string _deviceKey;
        private readonly bool _acceptSelfSigned;

        private TcpClient? _tcpClient;
        private SslStream? _sslStream;
        private CancellationTokenSource? _cts;
        private Task? _receiveTask;

        private bool _isConnected;
        private bool _isAuthenticated;
        private bool _shouldReconnect = true;

        // SslStream aynı anda tek yazma kabul eder; fiyat, emir ve zamanlayıcı thread'leri burada sıraya girer.
        private readonly SemaphoreSlim _sendLock = new(1, 1);
        private int _pendingSends;
        // Hat yavaşlarsa fiyat mesajları bu eşikten sonra atlanır (yenisi nasılsa gelir); emir/pozisyon atlanmaz.
        private const int MaxPendingBeforeDroppingPrices = 500;
        private static readonly TimeSpan SendTimeout = TimeSpan.FromSeconds(10);

        // Event handler'lar
        public event EventHandler<LogEventArgs>? Logged;
        public event EventHandler? Connected;
        public event EventHandler? Disconnected;
        public event EventHandler? Authenticated;
        public event EventHandler<MessageReceivedEventArgs>? MessageReceived;

        public event EventHandler<MCNewTicket>? OnMobileNewTicket;


        public readonly ConcurrentDictionary<string, Func<JsonElement, Task>> Handlers = new();

        public bool IsConnected => _isConnected && _isAuthenticated;

        public MBridgeClient(string host, int port, string deviceKey, bool acceptSelfSigned = true)
        {
            _host = host;
            _port = port;
            _deviceKey = deviceKey;
            _acceptSelfSigned = acceptSelfSigned;
        }

        /// <summary>
        /// Bağlantıyı başlatır ve otomatik yeniden bağlanma döngüsünü çalıştırır
        /// </summary>
        public async Task ConnectAsync()
        {
            _shouldReconnect = true;
            _cts = new CancellationTokenSource();

            await ReconnectLoopAsync(_cts.Token);
        }

        /// <summary>
        /// Otomatik yeniden bağlanma döngüsü
        /// </summary>
        private async Task ReconnectLoopAsync(CancellationToken ct)
        {
            while (_shouldReconnect && !ct.IsCancellationRequested)
            {
                try
                {
                    await ConnectInternalAsync(ct);

                    // Bağlantı kesilene kadar bekle
                    if (_receiveTask != null)
                    {
                        await _receiveTask;
                    }
                }
                catch (OperationCanceledException)
                {
                    Log(LogLevel.Info, "Bağlantı iptal edildi");
                    break;
                }
                catch (Exception ex)
                {
                    Log(LogLevel.Error, $"Bağlantı hatası: {ex.Message}", ex);
                }
                finally
                {
                    CleanupConnection();
                    Disconnected?.Invoke(this, EventArgs.Empty);
                }

                if (_shouldReconnect && !ct.IsCancellationRequested)
                {
                    Log(LogLevel.Info, "5 saniye sonra yeniden bağlanılacak...");
                    await Task.Delay(5000, ct);
                }
            }
        }

        /// <summary>
        /// Gerçek bağlantı mantığı
        /// </summary>
        private async Task ConnectInternalAsync(CancellationToken ct)
        {
            Log(LogLevel.Info, $"Sunucuya bağlanılıyor: {_host}:{_port}");

            _tcpClient = new TcpClient();
            await _tcpClient.ConnectAsync(_host, _port, ct);

            var networkStream = _tcpClient.GetStream();
            _sslStream = new SslStream(
                networkStream,
                leaveInnerStreamOpen: false,
                ValidateServerCertificate
            );

            Log(LogLevel.Debug, "SSL handshake başlatılıyor...");

            await _sslStream.AuthenticateAsClientAsync(
                _host,
                null,
                System.Security.Authentication.SslProtocols.Tls13 |
                System.Security.Authentication.SslProtocols.Tls12,
                checkCertificateRevocation: false
            );

            Log(LogLevel.Info, "SSL bağlantısı kuruldu");
            _isConnected = true;
            Connected?.Invoke(this, EventArgs.Empty);

            // Login mesajı gönder
            if (!await SendLoginAsync(ct))
            {
                throw new Exception("Login başarısız");
            }

            // Receive loop'u başlat
            _receiveTask = ReceiveLoopAsync(ct);
        }

        /// <summary>
        /// Self-signed sertifikaları kabul eden validator
        /// </summary>
        private bool ValidateServerCertificate(
            object sender,
            X509Certificate? certificate,
            X509Chain? chain,
            SslPolicyErrors sslPolicyErrors)
        {
            if (sslPolicyErrors == SslPolicyErrors.None)
                return true;

            if (_acceptSelfSigned)
            {
                // Self-signed sertifikaları kabul et
                if (sslPolicyErrors == SslPolicyErrors.RemoteCertificateChainErrors)
                {
                    Log(LogLevel.Warn, "Self-signed sertifika kabul edildi");
                    return true;
                }

                // Name mismatch'i de kabul et (localhost vs 127.0.0.1 gibi)
                if (sslPolicyErrors == SslPolicyErrors.RemoteCertificateNameMismatch)
                {
                    Log(LogLevel.Warn, "Sertifika isim uyuşmazlığı göz ardı edildi");
                    return true;
                }

                // Her ikisi de varsa
                if (sslPolicyErrors == (SslPolicyErrors.RemoteCertificateChainErrors |
                                       SslPolicyErrors.RemoteCertificateNameMismatch))
                {
                    Log(LogLevel.Warn, "Self-signed sertifika ve isim uyuşmazlığı kabul edildi");
                    return true;
                }
            }

            Log(LogLevel.Error, $"SSL sertifika hatası: {sslPolicyErrors}");
            return false;
        }

        /// <summary>
        /// Login mesajı gönderir ve yanıt bekler
        /// </summary>
        private async Task<bool> SendLoginAsync(CancellationToken ct)
        {
            Log(LogLevel.Info, $"Login mesajı gönderiliyor: {_deviceKey}");

            // Login mesajını gönder
            await SendAsync("L", new { device_key = _deviceKey }, ct);

            // Yanıt bekle (10 saniye timeout)
            using var timeoutCts = CancellationTokenSource.CreateLinkedTokenSource(ct);
            timeoutCts.CancelAfter(TimeSpan.FromSeconds(10));

            try
            {
                var envelope = await ReadEnvelopeAsync(_sslStream!, timeoutCts.Token);

                if (envelope == null)
                {
                    Log(LogLevel.Error, "Login yanıtı alınamadı");
                    return false;
                }

                if (envelope.MsgType != "A")
                {
                    Log(LogLevel.Error, $"Beklenmeyen mesaj tipi: {envelope.MsgType}");
                    return false;
                }

                // Payload'u kontrol et
                if (envelope.Payload == null)
                {
                    Log(LogLevel.Error, "Login yanıtı boş payload");
                    return false;
                }

                var payload = envelope.Payload.Value;
                if (payload.TryGetProperty("ok", out var okProp) && okProp.GetBoolean())
                {
                    Log(LogLevel.Info, "Login başarılı");
                    _isAuthenticated = true;
                    Authenticated?.Invoke(this, EventArgs.Empty);
                    return true;
                }

                // Hata mesajını oku
                string reason = "unknown";
                if (payload.TryGetProperty("reason", out var reasonProp))
                {
                    reason = reasonProp.GetString() ?? "unknown";
                }

                Log(LogLevel.Error, $"Login reddedildi: {reason}");
                return false;
            }
            catch (OperationCanceledException)
            {
                Log(LogLevel.Error, "Login timeout");
                return false;
            }
        }

        /// <summary>
        /// Mesaj alma döngüsü
        /// </summary>
        private async Task ReceiveLoopAsync(CancellationToken ct)
        {
            try
            {
                while (!ct.IsCancellationRequested && _sslStream != null)
                {
                    var envelope = await ReadEnvelopeAsync(_sslStream, ct);

                    if (envelope == null)
                    {
                        Log(LogLevel.Warn, "Bağlantı kesildi veya geçersiz paket");
                        break;
                    }

                    Log(LogLevel.Debug, $"Mesaj alındı: {envelope.MsgType}");

                    // Event fırlat
                    MessageReceived?.Invoke(this, new MessageReceivedEventArgs(envelope));

                    // Handler varsa çalıştır
                    if (Handlers.TryGetValue(envelope.MsgType, out var handler))
                    {
                        try
                        {
                            if (envelope.Payload != null)
                            {
                                await handler(envelope.Payload.Value);
                            }
                        }
                        catch (Exception ex)
                        {
                            Log(LogLevel.Error, $"Handler hatası ({envelope.MsgType}): {ex.Message}", ex);
                        }
                    }
                }
            }
            catch (OperationCanceledException)
            {
                Log(LogLevel.Info, "Receive loop iptal edildi");
            }
            catch (Exception ex)
            {
                Log(LogLevel.Error, $"Receive loop hatası: {ex.Message}", ex);
            }
        }

        /// <summary>
        /// Mesaj gönderir
        /// </summary>
        public async Task SendAsync(string msgType, object payload, CancellationToken ct = default)
        {
            var stream = _sslStream;
            // Login ilk mesaj olmak zorunda: cevap gelmeden başka mesaj giderse köprü bağlantıyı kapatır.
            if (stream == null || !_isConnected || (!_isAuthenticated && msgType != "L"))
            {
                throw new InvalidOperationException("Bağlantı yok");
            }
            if (msgType is "M" or "BP" && Volatile.Read(ref _pendingSends) > MaxPendingBeforeDroppingPrices)
                return;

            var envelope = new
            {
                msg_type = msgType,
                payload = payload
            };

            var json = JsonSerializer.Serialize(envelope);
            var jsonBytes = Encoding.UTF8.GetBytes(json);

            // Length prefix (big-endian)
            var lengthBytes = BitConverter.GetBytes(jsonBytes.Length);
            if (BitConverter.IsLittleEndian)
                Array.Reverse(lengthBytes);

            var frame = new byte[4 + jsonBytes.Length];
            lengthBytes.CopyTo(frame, 0);
            jsonBytes.CopyTo(frame, 4);

            Interlocked.Increment(ref _pendingSends);
            try
            {
                await _sendLock.WaitAsync(ct);
                try
                {
                    // Sıra beklerken bağlantı yenilenmiş olabilir
                    if (!ReferenceEquals(stream, _sslStream))
                        throw new InvalidOperationException("Bağlantı yok");

                    using var timeout = CancellationTokenSource.CreateLinkedTokenSource(ct);
                    timeout.CancelAfter(SendTimeout);
                    try
                    {
                        await stream.WriteAsync(frame, timeout.Token);
                        await stream.FlushAsync(timeout.Token);
                    }
                    catch
                    {
                        // Çerçeve yarım kalmış olabilir: bu bağlantı artık kullanılamaz. Kapatınca okuma
                        // döngüsü biter ve yeniden bağlanılır.
                        _isConnected = false;
                        try { stream.Dispose(); } catch { }
                        throw;
                    }
                }
                finally { _sendLock.Release(); }
            }
            finally { Interlocked.Decrement(ref _pendingSends); }

            Log(LogLevel.Trace, $"Mesaj gönderildi: {msgType} ({jsonBytes.Length} bytes)");
        }

        /// <summary>
        /// Envelope okur (server'daki ile aynı protokol)
        /// </summary>
        private static async Task<MBEnvelope?> ReadEnvelopeAsync(Stream stream, CancellationToken ct)
        {
            var lenBuf = new byte[4];
            int r = await ReadExactAsync(stream, lenBuf, 0, 4, ct);
            if (r != 4) return null;

            if (BitConverter.IsLittleEndian)
                Array.Reverse(lenBuf);

            int len = BitConverter.ToInt32(lenBuf, 0);

            if (len <= 0 || len > 10_000_000) return null;

            var buf = new byte[len];
            r = await ReadExactAsync(stream, buf, 0, len, ct);
            if (r != len) return null;

            try
            {
                var doc = JsonDocument.Parse(buf);
                var root = doc.RootElement;

                if (!root.TryGetProperty("msg_type", out var mt) || mt.ValueKind != JsonValueKind.String)
                    return null;

                var env = new MBEnvelope { MsgType = mt.GetString() ?? string.Empty };

                if (root.TryGetProperty("payload", out var payload))
                    env.Payload = payload;

                return env;
            }
            catch
            {
                return null;
            }
        }

        private static async Task<int> ReadExactAsync(Stream stream, byte[] buf, int off, int count, CancellationToken ct)
        {
            int total = 0;
            while (total < count)
            {
                int r = await stream.ReadAsync(buf, off + total, count - total, ct);
                if (r == 0) return total; // closed
                total += r;
            }
            return total;
        }

        /// <summary>
        /// Bağlantıyı temizler
        /// </summary>
        private void CleanupConnection()
        {
            _isConnected = false;
            _isAuthenticated = false;

            try { _sslStream?.Dispose(); } catch { }
            try { _tcpClient?.Dispose(); } catch { }

            _sslStream = null;
            _tcpClient = null;
        }

        /// <summary>
        /// Bağlantıyı kapatır ve yeniden bağlanmayı durdurur
        /// </summary>
        public async Task DisconnectAsync()
        {
            Log(LogLevel.Info, "Bağlantı kapatılıyor...");

            _shouldReconnect = false;
            _cts?.Cancel();

            CleanupConnection();

            if (_receiveTask != null)
            {
                try { await _receiveTask; } catch { }
            }

            Log(LogLevel.Info, "Bağlantı kapatıldı");
        }

        private void Log(LogLevel level, string message, Exception? ex = null)
        {
            Logged?.Invoke(this, new LogEventArgs(level, message, ex));
        }

        public void Dispose()
        {
            _shouldReconnect = false;
            _cts?.Cancel();
            CleanupConnection();
            _cts?.Dispose();
        }

        internal void SendMarketData(SpreadPair data)
        {
            if (IsConnected && data.PairType == 0)
            {
                string filter_code = data.FutureSymbol.ExpireDate.Month.ToString("00");

                var mdata = new
                {
                    pair_id = data.PairID,
                    ticker = $"{data.SpotTicker} {data.FutureSymbol.ExpireDate.Month:00}",
                    bid_spread = data.BidSpread_LM,
                    fcode = filter_code,
                    bid_yield = data.BidYield_LM,
                    ask_spread = data.AskSpread_LM,
                    ask_yield = data.AskYield_LM,
                    f_book_id = data.FutureSymbol?.OrderBookID ?? 0,
                    s_book_id = data.SpotSymbol?.OrderBookID ?? 0,
                    f_bid = (double)data.FutureBid,
                    f_ask = (double)data.FutureAsk,
                    s_bid = (double)data.SpotBid,
                    s_ask = (double)data.SpotAsk,
                };
                SendAsync("M", mdata);
            }
        }

        /// <summary>
        /// Pair tanimindan bagimsiz, tek bir orderbook'un anlik bid/ask'i.
        /// Sadece mobil tarafta abonelik olan semboller icin cagrilir.
        /// </summary>
        internal void SendBookPrice(long orderbook_id, decimal bid, decimal ask)
        {
            if (!IsConnected)
                return;

            _ = SendAsync("BP", new
            {
                orderbook_id = orderbook_id,
                bid = (double)bid,
                ask = (double)ask,
            });
        }

        internal async Task SendTicketUpdate(BaseTicket ticket)
        {
            var tdata = new
            {
                id = ticket.TicketID,
                ticker = ticket.Ticker,
                side = ticket.Side,
                qty = ticket.Quantity,
                cum_qty = ticket.CumQty,
                px = ticket.Spread,
                avg_px = ticket.AvgSpread,
                curr_spread = 0,
                status = ticket.Status,
                account = ticket.AccountID,
            };
            await SendAsync("T", tdata);
        }

        /// <summary>
        /// Bir hesabin TUM spread (pair) pozisyonlari. Alici taraf o hesabin
        /// kaydini komple degistirir; listede olmayan pair = pozisyon yok.
        /// </summary>
        internal async Task SendPairPositions(long account_id, List<object> positions)
        {
            await SendAsync("PPL", new
            {
                account_id = account_id,
                positions = positions,
            });
        }

        /// <summary>
        /// Bir hesabin TUM sembol acik pozisyonlari. Yine tam snapshot semantigi.
        /// </summary>
        internal async Task SendSymbolPositions(long account_id, List<object> positions)
        {
            await SendAsync("SPL", new
            {
                account_id = account_id,
                positions = positions,
            });
        }

        internal async Task SendAccount(Account acc)
        {
            await SendAsync("A", new
            {
                account_id = acc.AccountID,
                account_name = acc.AccountName,
            });
        }

        internal async Task SendMarginInfo(MarginInfo margin)
        {
            await SendAsync("MI", margin);
        }

        internal async Task SendSymbolList(List<Symbol> symbols)
        {
            List<object> symbolsList = new List<object>();
            foreach (var sym in symbols)
            {
                if (sym.ProductType == 3 || sym.ProductType == 1)
                {
                    if (sym.ExpireDate < DateTime.Now.Date)
                        continue; // Expired future symbols are not sent to mobile clients
                    if (sym.Code.StartsWith("F_P_") || sym.Code.StartsWith("TM_F_"))
                        continue;
                }


                symbolsList.Add(new
                {
                    code = sym.Code,
                    orderbook_id = sym.OrderBookID,
                    product = sym.ProductType,
                    price_mult = (int)sym.PriceMultiplier,
                });
            }
            await SendAsync("SL", symbolsList);
        }

        internal async Task SendOrderUpdate(BIST_Order order)
        {
            if (order.OrderToken.StartsWith("M"))
                await SendAsync("OU", order);
        }

        internal async Task SendOrders(List<BIST_Order> bIST_Orders)
        {
            List<BIST_Order> manual_orders = bIST_Orders.Where(o => o.OrderToken.StartsWith("M")).ToList();
            await SendAsync("OL", manual_orders);
        }
    }

    /// <summary>
    /// Mesaj alındığında fırlatılan event args
    /// </summary>
    public class MessageReceivedEventArgs : EventArgs
    {
        public MBEnvelope Envelope { get; }
        public MessageReceivedEventArgs(MBEnvelope envelope) => Envelope = envelope;
    }
}