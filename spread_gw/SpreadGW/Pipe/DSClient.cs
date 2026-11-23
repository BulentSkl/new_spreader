using System;
using System.Collections.Concurrent;
using System.IO;
using System.Net.Sockets;
using System.Threading;
using System.Threading.Tasks;
using Google.FlatBuffers;
using spreadgw;

namespace SpreadGW.Pipe
{
    public class DSClient
    {
        public event EventHandler<MarketData> OnMarketData;
        public event EventHandler<TicketChanged> OnTicketChanged;
        public event EventHandler<MarketTime> OnMarketTime;
        public event EventHandler<Exch_order> OnExchangeOrder;
        public event EventHandler<Exch_execution> OnExchangeExecution;
        public event EventHandler<Job> OnJobChanged;
        public event EventHandler<StopOrderUpdate> OnStopOrderChanged;
        public event EventHandler<LadderSnapshot> OnLadderSnapshot;
        public event EventHandler<LadderDelta> OnLadderDelta;


        private readonly string _socketPath;
        private Socket _socket;
        private NetworkStream _stream;

        // BlockingCollection - Built-in producer/consumer pattern!
        private readonly BlockingCollection<byte[]> _messageCollection = new(new ConcurrentQueue<byte[]>());
        private readonly CancellationTokenSource _cancellationTokenSource = new();

        private volatile bool _isReceiving = false;
        private volatile bool _isProcessing = false;

        public DSClient(string socketPath)
        {
            _socketPath = socketPath;
        }

        public async Task ConnectAsync()
        {
            _socket = new Socket(AddressFamily.Unix, SocketType.Stream, ProtocolType.Unspecified);

            // Buffer optimizasyonu
            _socket.ReceiveBufferSize = 128 * 1024;
            _socket.SendBufferSize = 64 * 1024;

            var endpoint = new UnixDomainSocketEndPoint(_socketPath);
            await _socket.ConnectAsync(endpoint);
            _stream = new NetworkStream(_socket);

            AppLogger.Instance.Log("INFO", "Connected to Spread Engine server.");

            // Her iki loop'u da başlat
            _ = Task.Run(() => ReceiveLoopAsync(_cancellationTokenSource.Token));
            _ = Task.Run(() => ProcessingLoopAsync(_cancellationTokenSource.Token));
        }

        public async Task ConnectWithRetryAsync()
        {
            while (!_cancellationTokenSource.Token.IsCancellationRequested)
            {
                try
                {
                    AppLogger.Instance.Log("INFO", "Trying to connect...");
                    await ConnectAsync();
                    break;
                }
                catch (Exception ex)
                {
                    AppLogger.Instance.Log("ERROR", $"Connection failed: {ex.Message}. Retrying in 2 seconds...");
                    await Task.Delay(2000, _cancellationTokenSource.Token);
                }
            }
        }

        public async Task SendAsync(byte[] payload)
        {
            if (_stream == null)
                throw new InvalidOperationException("Not connected");

            using var ms = new MemoryStream();
            var length = BitConverter.GetBytes(System.Net.IPAddress.HostToNetworkOrder(payload.Length));
            ms.Write(length);
            ms.Write(payload);

            await _stream.WriteAsync(ms.ToArray(), 0, (int)ms.Length);
        }

        // Producer: Network'ten oku, collection'a ekle
        private async Task ReceiveLoopAsync(CancellationToken cancellationToken)
        {
            if (_isReceiving) return;
            _isReceiving = true;

            try
            {
                var header = new byte[4];

                while (!cancellationToken.IsCancellationRequested)
                {
                    try
                    {
                        // Header oku (4 byte)
                        int read = await _stream.ReadAsync(header, 0, 4, cancellationToken);
                        if (read < 4)
                        {
                            AppLogger.Instance.Log("WARNING", "Connection closed by server");
                            break;
                        }

                        // Payload length
                        int len = System.Net.IPAddress.NetworkToHostOrder(BitConverter.ToInt32(header, 0));

                        if (len <= 0 || len > 10 * 1024 * 1024) // Max 10MB güvenlik kontrolü
                        {
                            AppLogger.Instance.Log("ERROR", $"Invalid payload length: {len}");
                            break;
                        }

                        // Payload oku
                        byte[] payload = new byte[len];
                        int offset = 0;

                        while (offset < len && !cancellationToken.IsCancellationRequested)
                        {
                            int r = await _stream.ReadAsync(payload, offset, len - offset, cancellationToken);
                            if (r <= 0)
                            {
                                AppLogger.Instance.Log("WARNING", "Connection closed while receiving payload");
                                return;
                            }
                            offset += r;
                        }

                        // BlockingCollection'a ekle - Thread-safe ve efficient
                        var copy = new byte[len];
                        Array.Copy(payload, copy, len);
                        _messageCollection.Add(copy, cancellationToken);
                    }
                    catch (OperationCanceledException)
                    {
                        break;
                    }
                    catch (InvalidOperationException)
                    {
                        // Collection closed
                        break;
                    }
                    catch (Exception ex)
                    {
                        AppLogger.Instance.Log("ERROR", $"Error in receive loop: {ex.Message}");
                        break;
                    }
                }
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Receive loop failed: {ex.Message}");
            }
            finally
            {
                _isReceiving = false;
                _messageCollection.CompleteAdding(); // Producer tamamlandığını belirt
            }

            // Bağlantı koptu, yeniden dene
            if (!cancellationToken.IsCancellationRequested)
            {
                _ = Task.Run(() => ConnectWithRetryAsync());
            }
        }

        // Consumer: Collection'dan al ve işle - ÇOK TEMİZ!
        private async Task ProcessingLoopAsync(CancellationToken cancellationToken)
        {
            if (_isProcessing) return;
            _isProcessing = true;

            try
            {
                // GetConsumingEnumerable - blocking iterator, çok verimli!
                foreach (var messageData in _messageCollection.GetConsumingEnumerable(cancellationToken))
                {
                    try
                    {
                        HandleIncomingEnvelope(messageData);
                    }
                    catch (Exception ex)
                    {
                        AppLogger.Instance.Log("ERROR", $"Error processing message: {ex.Message}");
                        // Bir mesaj hatası diğerlerini etkilemesin
                    }
                }
            }
            catch (OperationCanceledException)
            {
                // Normal shutdown
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Processing loop failed: {ex.Message}");
            }
            finally
            {
                _isProcessing = false;
            }
        }

        public void HandleIncomingEnvelope(byte[] data)
        {
            try
            {
                var byteBuffer = new ByteBuffer(data);
                var envelope = Envelope.GetRootAsEnvelope(byteBuffer);

                switch (envelope.ContentType)
                {
                    case MessageContent.MarketData:
                        {
                            var md = (MarketData)envelope.Content<MarketData>().Value;
                            OnMarketData?.Invoke(this, md);
                            break;
                        }
                    case MessageContent.MarketTime:
                        {
                            var mtime = (MarketTime)envelope.Content<MarketTime>().Value;
                            OnMarketTime?.Invoke(this, mtime);
                            break;
                        }
                    case MessageContent.Exch_order:
                        {
                            var order = (Exch_order)envelope.Content<Exch_order>().Value;
                            OnExchangeOrder?.Invoke(this, order);
                            break;
                        }
                    case MessageContent.Exch_execution:
                        {
                            var execution = envelope.Content<Exch_execution>().Value;
                            OnExchangeExecution?.Invoke(this, execution);
                            break;
                        }
                    case MessageContent.TicketChanged:
                        {
                            var ticket = envelope.Content<TicketChanged>().Value;
                            OnTicketChanged?.Invoke(this, ticket);
                            break;
                        }
                    case MessageContent.Job:
                        {
                            var bot_job = envelope.Content<Job>().Value;
                            OnJobChanged?.Invoke(this, bot_job);
                            break;
                        }
                    case MessageContent.StopOrderUpdate:
                        {
                            var stopOrder = envelope.Content<StopOrderUpdate>().Value;
                            OnStopOrderChanged?.Invoke(this, stopOrder);
                            break;
                        }
                    case MessageContent.LadderSnapshot:
                        {
                            var snap = envelope.Content<LadderSnapshot>().Value;
                            OnLadderSnapshot?.Invoke(this, snap);
                            break;
                        }
                    case MessageContent.LadderDelta:
                        {
                            var delta = envelope.Content<LadderDelta>().Value;
                            OnLadderDelta?.Invoke(this, delta);
                            break;
                        }
                    default:
                        AppLogger.Instance.Log("WARNING", $"Unknown content type: {envelope.ContentType}");
                        break;
                }
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Error handling envelope: {ex.Message}");
            }
        }

        public async Task SendLadderSubscribeAsync(long orderbookId)
        {
            var builder = new FlatBufferBuilder(128);
            var subOffset = LadderSubscribe.CreateLadderSubscribe(builder, orderbookId);

            Envelope.StartEnvelope(builder);
            Envelope.AddContentType(builder, MessageContent.LadderSubscribe);
            Envelope.AddContent(builder, subOffset.Value);
            var envOffset = Envelope.EndEnvelope(builder);
            builder.Finish(envOffset.Value);

            await SendAsync(builder.SizedByteArray());
        }

        // Monitoring properties
        public int QueueCount => _messageCollection.Count;
        public bool IsConnected => _socket?.Connected == true;
        public bool IsCompleted => _messageCollection.IsCompleted;

        // Graceful shutdown
        public void Dispose()
        {
            try
            {
                _cancellationTokenSource?.Cancel();

                // Producer'ı durdur
                _messageCollection?.CompleteAdding();

                // Network bağlantısını kapat
                _stream?.Close();
                _socket?.Close();

                // Resources'ları temizle
                _messageCollection?.Dispose();
                _cancellationTokenSource?.Dispose();
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Error during disposal: {ex.Message}");
            }
        }


    }
}