using System.Net.Sockets;

namespace SpreadGW.ClientService.TCP
{
    public class ClientState
    {
        public Guid Id { get; set; }
        public TcpClient Client { get; set; }
        public DateTime LastHeartbeat { get; set; }
        public string RemoteIP { get; set; }
        public string UserName { get; set; }
        public DateTime ConnectionTime { get; set; }
        public bool LoggedIn { get; set; }
    }
}