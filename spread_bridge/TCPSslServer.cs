using System;
using System.Buffers;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Net.Security;
using System.Security.Cryptography.X509Certificates;
using System.Text;
using System.Text.Json;
using System.Threading;
using System.Threading.Tasks;

namespace bs_bridge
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

    /// <summary>
    /// Event args for device key validation. Handler sets IsValid = true when accepted.
    /// </summary>
    public class ValidateDeviceKeyEventArgs : EventArgs
    {
        public string DeviceKey { get; }
        public bool IsValid { get; set; }
        public string UserName { get; set; } = string.Empty;
        public ValidateDeviceKeyEventArgs(string deviceKey) => DeviceKey = deviceKey;
    }

    public class InitialDataEventArgs : EventArgs
    {
        public List<Ticket> tickets { get; set; }

        public bool handled { get; set; } = false;
    }

    /// <summary>
    /// Envelope JSON shape
    /// { "msg_type": "L", "payload": { ... } }
    /// </summary>
    public class Envelope
    {
        public string MsgType { get; set; } = string.Empty;
        public JsonElement? Payload { get; set; }
    }

    public class TcpSslServer : IDisposable
    {
        readonly int _port;
        readonly X509Certificate2 _certificate;
        readonly TcpListener _listener;
        readonly CancellationTokenSource _cts = new();
        readonly ConcurrentDictionary<string, ClientContext> _clients = new();

        // Handlers: msg_type -> handler(payloadJsonElement, clientContext)
        public readonly ConcurrentDictionary<string, Func<JsonElement, ClientContext, Task>> Handlers = new();

        // Events
        public event Func<object?, ValidateDeviceKeyEventArgs, Task>? ValidateDeviceKeyRequested;
        public event Func<object?, InitialDataEventArgs, Task>? OnInitialDataRequired;

        public event EventHandler<LogEventArgs>? Logged;

        // Optional fallback validator if no event subscribers
        public Func<string, Task<bool>>? FallbackDeviceKeyValidator;
        public string ServerName { get; set; }
        public TcpSslServer(int port, string pfxPath, string srv_name, string? pfxPassword = null)
        {
            ServerName = srv_name;
            _port = port;
            if (!File.Exists(pfxPath)) throw new FileNotFoundException("Sertifika bulunamadı", pfxPath);
            _certificate = string.IsNullOrEmpty(pfxPassword)
                ? new X509Certificate2(pfxPath, (string?)null, X509KeyStorageFlags.MachineKeySet)
                : new X509Certificate2(pfxPath, pfxPassword, X509KeyStorageFlags.MachineKeySet);
            _listener = new TcpListener(IPAddress.Any, _port);
        }

        public void Start()
        {
            _listener.Start();
            Log(LogLevel.Info, $"Server started on port {_port}");
            _ = AcceptLoopAsync(_cts.Token);
        }

        public async Task StopAsync()
        {
            Log(LogLevel.Info, "Stop requested");
            _cts.Cancel();
            _listener.Stop();
            var clients = _clients.Values;
            foreach (var c in clients)
            {
                try { await c.CloseAsync(); } catch { }
            }
            Log(LogLevel.Info, "Stopped");
        }

        async Task AcceptLoopAsync(CancellationToken ct)
        {
            try
            {
                while (!ct.IsCancellationRequested)
                {
                    var tcp = await _listener.AcceptTcpClientAsync(ct);
                    _ = HandleClientAsync(tcp, ct);
                }
            }
            catch (OperationCanceledException) { }
            catch (Exception ex) { Log(LogLevel.Error, "Accept loop error", ex); }
        }

        async Task HandleClientAsync(TcpClient tcpClient, CancellationToken ct)
        {
            var remote = tcpClient.Client.RemoteEndPoint?.ToString() ?? "unknown";
            Log(LogLevel.Info, $"New connection {remote}");

            using (tcpClient)
            using (var network = tcpClient.GetStream())
            using (var ssl = new SslStream(network, leaveInnerStreamOpen: false))
            {
                try
                {
                    await ssl.AuthenticateAsServerAsync(_certificate, clientCertificateRequired: false,
                        enabledSslProtocols: System.Security.Authentication.SslProtocols.Tls13, checkCertificateRevocation: false);
                }
                catch (Exception ex)
                {
                    Log(LogLevel.Warn, $"TLS handshake failed for {remote}: {ex.Message}", ex);
                    return;
                }

                var context = new ClientContext(ssl, remote);

                // First message must be login (msg_type == "L") within timeout
                using var loginTimeout = CancellationTokenSource.CreateLinkedTokenSource(ct);
                loginTimeout.CancelAfter(TimeSpan.FromSeconds(10));
                try
                {
                    var env = await ReadEnvelopeAsync(ssl, loginTimeout.Token);
                    if (env == null)
                    {
                        Log(LogLevel.Warn, $"{remote}: Login not received or framing error -> disconnect");
                        return;
                    }

                    if (env.MsgType != "L" || env.Payload == null)
                    {
                        Log(LogLevel.Warn, $"{remote}: First message not login -> disconnect");
                        return;
                    }

                    // Expect payload to have { "device_key": "..." } or just string
                    string deviceKey = ExtractDeviceKey(env.Payload.Value);
                    string fCMToken = ExtractFCMToken(env.Payload.Value);

                    if (string.IsNullOrEmpty(deviceKey))
                    {
                        Log(LogLevel.Warn, $"{remote}: Login payload missing device_key -> disconnect");
                        await context.SendAsync("A", new { ok = false, reason = "bad_login" }, ct);
                        return;
                    }

                    bool valid = await ValidateDeviceKeyAsync(deviceKey, context);
                    if (!valid)
                    {
                        Log(LogLevel.Info, $"{remote}: Invalid deviceKey {deviceKey}");
                        await context.SendAsync("A", new { ok = false, reason = "invalid_key" }, ct);
                        return;
                    }

                    var initial_data = new InitialDataEventArgs();
                    OnInitialDataRequired?.Invoke(this, initial_data);
                    if (initial_data.handled)
                    {

                        var client_data = new { tickets = initial_data.tickets };
                        await context.SendAsync("TL", client_data, ct);
                    }


                    // If same device connected, replace
                    if (_clients.TryGetValue(deviceKey, out var old))
                    {
                        Log(LogLevel.Info, $"DeviceKey {deviceKey} already connected, closing previous.");
                        await old.CloseAsync();
                        _clients.TryRemove(deviceKey, out _);
                    }

                    context.DeviceKey = deviceKey;
                    context.FCMToken = fCMToken;
                    _clients[deviceKey] = context;
                    Log(LogLevel.Info, $"Login success: {context.UserName} ({remote})");
                     await context.SendAsync("A", new { ok = true }, ct);

                    // Main receive loop
                    while (!ct.IsCancellationRequested)
                    {
                        var rEnv = await ReadEnvelopeAsync(ssl, ct);
                        if (rEnv == null)
                        {
                            Log(LogLevel.Warn, $"{deviceKey}: Invalid/unfinished packet or closed -> cleaning.");
                            break;
                        }

                        // Route: find handler for msg_type
                        if (!Handlers.TryGetValue(rEnv.MsgType, out var handler))
                        {
                            Log(LogLevel.Warn, $"{deviceKey}: No handler for msg_type '{rEnv.MsgType}' -> disconnecting.");
                            break; // close connection on unknown msg type
                        }

                        try
                        {
                            // Fire handler
                            await handler(rEnv.Payload!.Value, context);
                        }
                        catch (Exception ex)
                        {
                            Log(LogLevel.Error, $"{deviceKey}: Handler threw for {rEnv.MsgType}: {ex.Message}", ex);
                            break;
                        }
                    }
                }
                catch (OperationCanceledException)
                {
                    Log(LogLevel.Warn, $"{remote}: Login timeout or operation canceled.");
                }
                catch (Exception ex)
                {
                    Log(LogLevel.Error, $"{remote}: Unexpected error: {ex.Message}", ex);
                }
                finally
                {
                    // Yalnizca kendi kaydini sil: ayni anahtarla yeniden baglanildiysa kayit artik yeni baglantinindir
                    if (context.DeviceKey != null)
                        _clients.TryRemove(new KeyValuePair<string, ClientContext>(context.DeviceKey, context));
                    try { await context.CloseAsync(); } catch { }
                    Log(LogLevel.Info, $"Connection ended: {remote}");
                }
            }
        }

        static string ExtractDeviceKey(JsonElement payload)
        {
            // Accept either { "device_key": "x" } or plain string
            if (payload.ValueKind == JsonValueKind.String)
                return payload.GetString() ?? string.Empty;

            if (payload.ValueKind == JsonValueKind.Object && payload.TryGetProperty("device_key", out var p) && p.ValueKind == JsonValueKind.String)
                return p.GetString() ?? string.Empty;

            return string.Empty;
        }

        static string ExtractFCMToken(JsonElement payload)
        {
            // Accept either { "fcm_token": "x" } or plain string
            if (payload.ValueKind == JsonValueKind.String)
                return payload.GetString() ?? string.Empty;

            if (payload.ValueKind == JsonValueKind.Object && payload.TryGetProperty("fcm_token", out var p) && p.ValueKind == JsonValueKind.String)
                return p.GetString() ?? string.Empty;

            return string.Empty;
        }

        public void BroadcastData(string msgType, object payload)
        {
            foreach (var ctx in _clients)
                ctx.Value.SendAsync(msgType, payload);
        }

        async Task<bool> ValidateDeviceKeyAsync(string deviceKey, ClientContext? context = null)
        {
            if (ValidateDeviceKeyRequested == null)
            {
                if (FallbackDeviceKeyValidator != null) return await FallbackDeviceKeyValidator(deviceKey);
                Log(LogLevel.Debug, "No validator assigned; rejecting " + deviceKey);
                return false;
            }

            var handlers = ValidateDeviceKeyRequested.GetInvocationList();
            var args = new ValidateDeviceKeyEventArgs(deviceKey);
            foreach (Func<object?, ValidateDeviceKeyEventArgs, Task> handler in handlers!)
            {
                try
                {
                    await handler(this, args);
                    if (args.IsValid)
                    {
                        context!.UserName = args.UserName;
                        return true;
                    }
                }
                catch (Exception ex)
                {
                    Log(LogLevel.Error, "Validator handler threw: " + ex.Message, ex);
                }
            }
            return args.IsValid;
        }

        #region Framing + JSON
        static async Task<Envelope?> ReadEnvelopeAsync(Stream stream, CancellationToken ct)
        {
            var lenBuf = new byte[4];
            int r = await ReadExactAsync(stream, lenBuf, 0, 4, ct);
            if (r != 4) return null;
            if (BitConverter.IsLittleEndian) Array.Reverse(lenBuf);
            int len = BitConverter.ToInt32(lenBuf, 0);

            if (len <= 0 || len > 10_000_000) return null; // invalid -> close

            var buf = new byte[len];
            r = await ReadExactAsync(stream, buf, 0, len, ct);
            if (r != len) return null;

            try
            {
                var doc = JsonDocument.Parse(buf);
                var root = doc.RootElement;
                if (!root.TryGetProperty("msg_type", out var mt) || mt.ValueKind != JsonValueKind.String) return null;
                var env = new Envelope { MsgType = mt.GetString() ?? string.Empty };
                if (root.TryGetProperty("payload", out var payload))
                    env.Payload = payload;
                return env;
            }
            catch
            {
                return null; // parse error -> close
            }
        }

        static async Task<int> ReadExactAsync(Stream stream, byte[] buf, int off, int count, CancellationToken ct)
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
        #endregion

        void Log(LogLevel level, string message, Exception? ex = null)
        {
            Logged?.Invoke(this, new LogEventArgs(level, message, ex));
        }

        public void Dispose()
        {
            _cts.Cancel();
            try { _listener.Stop(); } catch { }
            _certificate.Dispose();
        }
    }
}