 
using System.Net.Sockets;
 
namespace bs_bridge
{
    class ClientConnection
    {
        public TcpClient TcpClient { get; }
        public Stream Stream { get; }
        public string RemoteEndPoint { get; }
        public string? DeviceKey { get; set; }

        public ClientConnection(TcpClient tcp, Stream stream, string remote)
        {
            TcpClient = tcp; Stream = stream; RemoteEndPoint = remote;
        }

        public async Task CloseAsync()
        {
            try
            {
                try { Stream.Dispose(); } catch { }
                try { TcpClient.Close(); } catch { }
            }
            catch { }
            await Task.CompletedTask;
        }
    }
}