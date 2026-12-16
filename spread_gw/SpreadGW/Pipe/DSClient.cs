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
        /// <summary>Endeks değeri; ikinci değer envelope zaman damgası (ms).</summary>
        public event EventHandler<(IndexValue Value, long Timestamp)> OnIndexValue;
        /// <summary>Engine bağlantısı kuruldu (ilk bağlantı ve her yeniden bağlantı).</summary>
        public event EventHandler OnConnected;
        /// <summary>Engine bağlantısı koptu; engine bu bağlantıya ait ladder aboneliklerini sıfırlar.</summary>
        public event EventHandler OnDisconnected;


        private readonly string _socketPath;
        private Socket _socket;
        private NetworkStream _stream;

        // BlockingCollection - Built-in producer/consumer pattern!
        private BlockingCollection<byte[]> _messageCollection = new(new ConcurrentQueue<byte[]>());
        private readonly object _connLock = new();
        private readonly CancellationTokenSource _cancellationTokenSource = new();


        public DSClient(string socketPath)
        {
            _socketPath = socketPath;
        }

        /// <summary>
        /// Her bağlantı kendi soketi, stream'i ve mesaj kuyruğuyla çalışır. Eskiden kuyruk tek ve
        /// readonly'di: ilk kopuşta CompleteAdding edilince yeniden bağlantıdan sonra hiçbir mesaj
        /// işlenmiyordu; eski soket de kapatılmadığı için engine yeni bağlantıyı kabul etmiyordu.
        /// </summary>
        public async Task ConnectAsync()
        {
            CloseConnection();

            var socket = new Socket(AddressFamily.Unix, SocketType.Stream, ProtocolType.Unspecified);
            socket.ReceiveBufferSize = 1024 * 1024;
            socket.SendBufferSize = 64 * 1024;
            try
            {
                await socket.ConnectAsync(new UnixDomainSocketEndPoint(_socketPath));
            }
            catch
            {
                socket.Dispose();
                throw;
            }

            var stream = new NetworkStream(socket, ownsSocket: true);
            var queue = new BlockingCollection<byte[]>(new ConcurrentQueue<byte[]>());
            lock (_connLock)
            {
                _socket = socket;
                _stream = stream;
                _messageCollection = queue;
            }

            AppLogger.Instance.Log("INFO", "Connected to Spread Engine server.");

            var token = _cancellationTokenSource.Token;
            _ = Task.Run(() => ReceiveLoopAsync(stream, queue, token));
            _ = Task.Run(() => ProcessingLoop(queue, token));

            try { OnConnected?.Invoke(this, EventArgs.Empty); }
            catch (Exception ex) { AppLogger.Instance.Log("ERROR", $"OnConnected handler: {ex.Message}"); }
        }

        private void CloseConnection()
        {
            lock (_connLock)
            {
                try { _stream?.Dispose(); } catch { }
                try { _socket?.Dispose(); } catch { }
                _stream = null;
                _socket = null;
            }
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
                    try { await Task.Delay(2000, _cancellationTokenSource.Token); }
                    catch (OperationCanceledException) { break; }
                }
            }
        }

        private readonly SemaphoreSlim _sendLock = new(1, 1);

        public async Task SendAsync(byte[] payload)
        {
            var stream = _stream ?? throw new InvalidOperationException("Not connected");

            var frame = new byte[4 + payload.Length];
            BitConverter.GetBytes(System.Net.IPAddress.HostToNetworkOrder(payload.Length)).CopyTo(frame, 0);
            payload.CopyTo(frame, 4);

            // Eşzamanlı komutların çerçeveleri birbirine karışmasın
            await _sendLock.WaitAsync();
            try { await stream.WriteAsync(frame); }
            finally { _sendLock.Release(); }
        }

        // Producer: soketten çerçeve oku, bu bağlantının kuyruğuna ekle
        private async Task ReceiveLoopAsync(NetworkStream stream, BlockingCollection<byte[]> queue, CancellationToken cancellationToken)
        {
            var header = new byte[4];
            try
            {
                while (!cancellationToken.IsCancellationRequested)
                {
                    // ReadAsync istenenden az byte dönebilir: başlık da gövde de tam okunmalı
                    if (!await ReadExactAsync(stream, header, 4, cancellationToken))
                    {
                        AppLogger.Instance.Log("WARNING", "Connection closed by server");
                        break;
                    }

                    int len = System.Net.IPAddress.NetworkToHostOrder(BitConverter.ToInt32(header, 0));
                    if (len <= 0 || len > 10 * 1024 * 1024)
                    {
                        AppLogger.Instance.Log("ERROR", $"Invalid payload length: {len}");
                        break;
                    }

                    var payload = new byte[len];
                    if (!await ReadExactAsync(stream, payload, len, cancellationToken))
                    {
                        AppLogger.Instance.Log("WARNING", "Connection closed while receiving payload");
                        break;
                    }
                    queue.Add(payload, cancellationToken);
                }
            }
            catch (OperationCanceledException) { }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Error in receive loop: {ex.Message}");
            }
            finally
            {
                queue.CompleteAdding();
            }

            // Bağlantı koptu: soketi kapat ve yeniden bağlan
            if (!cancellationToken.IsCancellationRequested)
            {
                lock (_connLock)
                    if (ReferenceEquals(_stream, stream)) { _stream = null; _socket = null; }
                try { stream.Dispose(); } catch { }
                try { OnDisconnected?.Invoke(this, EventArgs.Empty); }
                catch (Exception ex) { AppLogger.Instance.Log("ERROR", $"OnDisconnected handler: {ex.Message}"); }
                _ = Task.Run(() => ConnectWithRetryAsync());
            }
        }

        private static async Task<bool> ReadExactAsync(NetworkStream stream, byte[] buffer, int count, CancellationToken ct)
        {
            int offset = 0;
            while (offset < count)
            {
                int r = await stream.ReadAsync(buffer.AsMemory(offset, count - offset), ct);
                if (r <= 0) return false;
                offset += r;
            }
            return true;
        }

        // Consumer: bu bağlantının kuyruğunu sırayla işle
        private void ProcessingLoop(BlockingCollection<byte[]> queue, CancellationToken cancellationToken)
        {
            try
            {
                foreach (var messageData in queue.GetConsumingEnumerable(cancellationToken))
                {
                    try
                    {
                        HandleIncomingEnvelope(messageData);
                    }
                    catch (Exception ex)
                    {
                        AppLogger.Instance.Log("ERROR", $"Error processing message: {ex.Message}");
                    }
                }
            }
            catch (OperationCanceledException) { }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Processing loop failed: {ex.Message}");
            }
            finally
            {
                queue.Dispose();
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
                    case MessageContent.IndexValue:
                        {
                            var iv = envelope.Content<IndexValue>().Value;
                            OnIndexValue?.Invoke(this, (iv, envelope.Timestamp));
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
        public int QueueCount { get { try { return _messageCollection.Count; } catch (ObjectDisposedException) { return 0; } } }
        public bool IsConnected => _socket?.Connected == true;

        public void Dispose()
        {
            try
            {
                _cancellationTokenSource.Cancel();
                CloseConnection(); // okuma döngüsü biter, kuyruk CompleteAdding + işleme döngüsünde Dispose edilir
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Error during disposal: {ex.Message}");
            }
        }
    }
}