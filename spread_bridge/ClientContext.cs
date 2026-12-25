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
    public class ClientContext
    {
        internal readonly Stream _stream;
        internal readonly SemaphoreSlim _writeLock = new(1, 1);

        public string? DeviceKey { get; internal set; }
        public string? UserName { get; set;}
        public string RemoteEndPoint { get; }
        public string FCMToken { get; internal set; } = "";
        
        public ClientContext(Stream stream, string remote)
        {
            _stream = stream; RemoteEndPoint = remote;
        }

        /// <summary>
        /// Send an envelope (length-prefixed) to the client.
        /// </summary>
        public async Task SendAsync(string msgType, object payload, CancellationToken ct = default)
        {
            var env = new { msg_type = msgType, payload = payload };
            var json = JsonSerializer.Serialize(env);
            var payloadBytes = Encoding.UTF8.GetBytes(json);
            var len = payloadBytes.Length;
            var lenBuf = BitConverter.GetBytes(len);
            if (BitConverter.IsLittleEndian) Array.Reverse(lenBuf); // big-endian

            await _writeLock.WaitAsync(ct);
            try
            {
                await _stream.WriteAsync(lenBuf, 0, 4, ct);
                await _stream.WriteAsync(payloadBytes, 0, payloadBytes.Length, ct);
                await _stream.FlushAsync(ct);
            }
            finally { _writeLock.Release(); }
        }

        internal async Task CloseAsync()
        {
            try { _stream.Dispose(); } catch { }
            await Task.CompletedTask;
        }
    }
}