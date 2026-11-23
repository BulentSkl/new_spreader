using System;
using System.Buffers;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Diagnostics;
using System.Linq;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.ClientService.TCP
{
    public class TCPServer
    {
        public event EventHandler<ClientState> OnClientDropped;
        public event EventHandler<ClientState> OnClientConnected;
        public event EventHandler<byte[]> OnClientPacketReceived;

        private TcpListener listener;
        private ConcurrentDictionary<Guid, ClientState> tcpClients = new ConcurrentDictionary<Guid, ClientState>();

        public string LocalIpAddress { get; set; }
        public int LocalPort { get; set; }

        public async Task StartAsync()
        {
           // IPAddress ip = IPAddress.Any(LocalIpAddress);
            listener = new TcpListener(IPAddress.Any, LocalPort);
            listener.Start();

            while (true)
            {
                TcpClient client = await listener.AcceptTcpClientAsync().ConfigureAwait(false);
                _ = HandleClientAsync(client);
            }
        }

        private async Task HandleClientAsync(TcpClient client)
        {
            client.NoDelay = true;
            var state = new ClientState
            {
                Id = Guid.NewGuid(),
                Client = client,
                LastHeartbeat = DateTime.Now,
                RemoteIP = ((IPEndPoint)client.Client.RemoteEndPoint).Address.ToString(),
                ConnectionTime = DateTime.Now,
            };
            AppLogger.Instance.Log("INFO", "TCP Client Connected");
         //   state.Unlocked = true; //TODO: daha sonra bunu kaldır..,
            tcpClients[state.Id] = state;

            try
            {
                using var stream = client.GetStream();
                var buffer = ArrayPool<byte>.Shared.Rent(1024);
                try
                {
                    while (true)
                    {
                        int bytesRead = await stream.ReadAsync(buffer, 0, buffer.Length).ConfigureAwait(false);
                        if (bytesRead == 0) break;
                        await ProcessBufferAsync(state, buffer, bytesRead).ConfigureAwait(false);
                    }
                }
                finally
                {
                    ArrayPool<byte>.Shared.Return(buffer);
                }
            }
            catch (Exception)
            {
                // Handle exception
            }
            finally
            {
                tcpClients.TryRemove(state.Id, out _);
                OnClientDropped?.Invoke(this, state);
                client.Dispose();
            }
        }

        private async Task ProcessBufferAsync(ClientState state, byte[] buffer, int bytesRead)
        {
            if (bytesRead == 0) return;
            if (buffer[0] == 0x02 && buffer[bytesRead - 1] == 0x03) //regular packet
            {
                byte[] data = new byte[bytesRead];
                Array.Copy(buffer, 0, data, 0, bytesRead); 
                OnClientPacketReceived?.Invoke(state, data);
            }
        }

        public async Task SendToClientsAsync(byte[] data, byte ptype)
        {
            var tasks = tcpClients.Values
                .Where(cl => cl.LoggedIn)
                .Select(cl => SendToClientAsync(data, ptype, cl));

            await Task.WhenAll(tasks).ConfigureAwait(false);
        }

        public async Task SendToClientAsync(byte[] data, byte ptype, ClientState client)
        {
            byte[] pack = MakePacket(data, ptype);
            try
            {
                if (client.Client?.Connected == true)
                {
                    await client.Client.GetStream().WriteAsync(pack, 0, pack.Length).ConfigureAwait(false);
                }
            }
            catch (Exception)
            {
                // Handle exception, possibly remove client
                tcpClients.TryRemove(client.Id, out _);
                OnClientDropped?.Invoke(this, client);
            }
        }

        private byte[] MakePacket(byte[] data, byte ptype)
        {
            ushort dataLen = (ushort)data.Length;
            byte[] pack = new byte[dataLen + 5];
            BitConverter.GetBytes(dataLen).CopyTo(pack, 1);
            pack[0] = 0x02;
            pack[3] = ptype;

            Buffer.BlockCopy(data, 0, pack, 4, data.Length);
            pack[pack.Length - 1] = 0x03;

            return pack;
        }

        public void ClearDisconnectedClients()
        {
            var disconnectedClients = tcpClients.Values
                .Where(cl => DateTime.Now.Subtract(cl.ConnectionTime).TotalMilliseconds > 2000 && !cl.LoggedIn)
                .ToList();

            foreach (var cl in disconnectedClients)
            {
                tcpClients.TryRemove(cl.Id, out _);
                cl.Client?.Dispose();
                if (cl.LoggedIn)
                    OnClientDropped?.Invoke(this, cl);
            }
        }
    }
}
