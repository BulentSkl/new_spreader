using Google.FlatBuffers;
using Newtonsoft.Json;
using SpreadGW.ClientService.Incoming;
using SpreadGW.ClientService.TCP;
using SpreadGW.DB;
using System.Text;

namespace SpreadGW.ClientService
{
    public class ClientTCPService
    {
        public event EventHandler<ClientMsgReceivedEventArgs> OnClientMessageReceived;

        TCPServer tcp_server;

        /// <summary>WinForms client'larının bağlandığı eski TCP portu.</summary>
        public int LocalPort { get; set; } = 2727;

        public async Task StartAsync(string local_ip)
        {
            tcp_server = new TCPServer();
            tcp_server.LocalPort = LocalPort;
            //  tcp_server.LocalIpAddress = "127.0.0.1";
            /* tcp_server.LocalIpAddress = "10.46.69.198";
             if (!string.IsNullOrEmpty(local_ip))
                 tcp_server.LocalIpAddress = local_ip;*/
            tcp_server.OnClientPacketReceived += Tcp_server_OnClientPacketReceived;
            _ = tcp_server.StartAsync();
        }

        private void Tcp_server_OnClientPacketReceived(object? sender, byte[] data)
        {
            ClientState client = (ClientState)sender;

            InPacketType ptype = (InPacketType)data[3];

            if (client.LoggedIn == false && ptype != InPacketType.Login)
            {
                AppLogger.Instance.Log("WARNING", $"Client {client.RemoteIP} is not logged in, packet type: {ptype}");
                return;
            }

            int dataLen = data[2] * 256 + data[1];

            if (ptype == InPacketType.Login)
            {
                string strData = Encoding.ASCII.GetString(data.AsSpan().Slice(4, dataLen));
                CPGatewayLogin login = JsonConvert.DeserializeObject<CPGatewayLogin>(strData);

                var user_ok = SpreadDB.Instance.VerifyUser(login.UserName, login.SessionID);
                if (user_ok)
                {
                    client.LoggedIn = true;
                    client.UserName = login.UserName;

                    AppLogger.Instance.Log("INFO", $"Client {client.RemoteIP} logged in as {login.UserName}");
                    //sending cache data
                    foreach (var pair in SpreadCalculator.Instance.Pairs)
                    {
                        var pair_struct = pair.ToStruct();
                        var pdata = StructHelper.ToArray(pair_struct);
                        tcp_server.SendToClientAsync(pdata, 0, client);
                    }
                }
                else
                {
                    AppLogger.Instance.Log("WARNING", $"Client {client.RemoteIP} failed to log in with user {login.UserName}");
                    client.LoggedIn = false;
                }
                return;
            }

            if (ptype == InPacketType.Heartbeat)
            {
                //Console.WriteLine("Heartbeat received");
            }
            else if (ptype == InPacketType.UpdateTicket)
            {
                string strData = Encoding.ASCII.GetString(data.AsSpan().Slice(4, dataLen));
                CPTicketUpdate ntm = JsonConvert.DeserializeObject<CPTicketUpdate>(strData);
                OnClientMessageReceived?.Invoke(this, new ClientMsgReceivedEventArgs(ptype, ntm));
            }
            else if (ptype == InPacketType.CancelTicket)
            {
                string strData = Encoding.ASCII.GetString(data.AsSpan().Slice(4, dataLen));
                CPCancelTicket ctm = JsonConvert.DeserializeObject<CPCancelTicket>(strData);
                OnClientMessageReceived?.Invoke(this, new ClientMsgReceivedEventArgs(ptype, ctm));
            }
            else if (ptype == InPacketType.ReplaceTicket)
            {
                string strData = Encoding.ASCII.GetString(data.AsSpan().Slice(4, dataLen));
                CPReplaceTicket ctm = JsonConvert.DeserializeObject<CPReplaceTicket>(strData);
                OnClientMessageReceived?.Invoke(this, new ClientMsgReceivedEventArgs(ptype, ctm));
            }
            else if (ptype == InPacketType.EmergencyStop)
            {
                string strData = Encoding.ASCII.GetString(data.AsSpan().Slice(4, dataLen));
                CPEmergencyStop ctm = JsonConvert.DeserializeObject<CPEmergencyStop>(strData);
                OnClientMessageReceived?.Invoke(this, new ClientMsgReceivedEventArgs(ptype, ctm));
            }
            else if (ptype == InPacketType.ManualOrder)
            {
                string strData = Encoding.ASCII.GetString(data.AsSpan().Slice(4, dataLen));
                CPManualOrder ctm = JsonConvert.DeserializeObject<CPManualOrder>(strData);
                OnClientMessageReceived?.Invoke(this, new ClientMsgReceivedEventArgs(ptype, ctm));
            }
            else if (ptype == InPacketType.CancelBistOrder)
            {
                string strData = Encoding.ASCII.GetString(data.AsSpan().Slice(4, dataLen));
                CPCancelBistOrder ctm = JsonConvert.DeserializeObject<CPCancelBistOrder>(strData);
                OnClientMessageReceived?.Invoke(this, new ClientMsgReceivedEventArgs(ptype, ctm));
            }
            else if (ptype == InPacketType.ReplaceBistOrder)
            {
                string strData = Encoding.ASCII.GetString(data.AsSpan().Slice(4, dataLen));
                CPReplaceOrder ctm = JsonConvert.DeserializeObject<CPReplaceOrder>(strData);
                OnClientMessageReceived?.Invoke(this, new ClientMsgReceivedEventArgs(ptype, ctm));
            }
            else if (ptype == InPacketType.GenericReq)
            {
                string strData = Encoding.ASCII.GetString(data.AsSpan().Slice(4, dataLen));
                CPGenericReq ctm = JsonConvert.DeserializeObject<CPGenericReq>(strData);
                OnClientMessageReceived?.Invoke(this, new ClientMsgReceivedEventArgs(ptype, ctm));
            }
            else if (ptype == InPacketType.SMS_OTP)
            {
                string strData = Encoding.ASCII.GetString(data.AsSpan().Slice(4, dataLen));
                CPSmsOTP ctm = JsonConvert.DeserializeObject<CPSmsOTP>(strData);
                OnClientMessageReceived?.Invoke(this, new ClientMsgReceivedEventArgs(ptype, ctm));
            }
            else if (ptype == InPacketType.ManualExecution)
            {
                string strData = Encoding.ASCII.GetString(data.AsSpan().Slice(4, dataLen));
                CPAddManualExecution ctm = JsonConvert.DeserializeObject<CPAddManualExecution>(strData);
                OnClientMessageReceived?.Invoke(this, new ClientMsgReceivedEventArgs(ptype, ctm));
            }
            else if (ptype == InPacketType.AccountWebList)
            {
                string strData = Encoding.ASCII.GetString(data.AsSpan().Slice(4, dataLen));
                CPAccountWebList ctm = JsonConvert.DeserializeObject<CPAccountWebList>(strData);
                OnClientMessageReceived?.Invoke(this, new ClientMsgReceivedEventArgs(ptype, ctm));
            }
            else if (ptype == InPacketType.JobUpdate)
            {
                string strData = Encoding.ASCII.GetString(data.AsSpan().Slice(4, dataLen));
                CPJobUpdate ctm = JsonConvert.DeserializeObject<CPJobUpdate>(strData);
                OnClientMessageReceived?.Invoke(this, new ClientMsgReceivedEventArgs(ptype, ctm));
            }
            else if (ptype == InPacketType.StopOrder)
            {
                string strData = Encoding.ASCII.GetString(data.AsSpan().Slice(4, dataLen));
                TCPStopOrderUpdate ctm = JsonConvert.DeserializeObject<TCPStopOrderUpdate>(strData);
                OnClientMessageReceived?.Invoke(this, new ClientMsgReceivedEventArgs(ptype, ctm));
            }
            else if (ptype == InPacketType.CancelStopOrder)
            {
                string strData = Encoding.ASCII.GetString(data.AsSpan().Slice(4, dataLen));
                CPCancelStopOrder ctm = JsonConvert.DeserializeObject<CPCancelStopOrder>(strData);
                OnClientMessageReceived?.Invoke(this, new ClientMsgReceivedEventArgs(ptype, ctm));
            }
            else if (ptype == InPacketType.LadderSubscribe)
            {
                try
                {
                    string strData = Encoding.ASCII.GetString(data.AsSpan().Slice(4, dataLen));
                    CPLadderSubscribe req = JsonConvert.DeserializeObject<CPLadderSubscribe>(strData);
                    OnClientMessageReceived?.Invoke(this, new ClientMsgReceivedEventArgs(ptype, req));
                }
                catch (Exception ex)
                {
                    Console.WriteLine("LadderSubscribe parsing error: " + ex.Message);
                }
            }
            else if (ptype == InPacketType.UpdatePositions)
            {
                try
                {
                    string strData = Encoding.ASCII.GetString(data.AsSpan().Slice(4, dataLen));
                    CPUpdatePositions req = JsonConvert.DeserializeObject<CPUpdatePositions>(strData);
                    OnClientMessageReceived?.Invoke(this, new ClientMsgReceivedEventArgs(ptype, req));
                }
                catch (Exception ex)
                {
                    Console.WriteLine("UpdatePositions parsing error: " + ex.Message);
                }
            }
            else if (ptype == InPacketType.AutoUpdateSymOpenPos)
            {
                try
                {
                    string strData = Encoding.ASCII.GetString(data.AsSpan().Slice(4, dataLen));
                    CPAutoUpdateSymOpenPos req = JsonConvert.DeserializeObject<CPAutoUpdateSymOpenPos>(strData);
                    OnClientMessageReceived?.Invoke(this, new ClientMsgReceivedEventArgs(ptype, req));
                }
                catch (Exception ex)
                {
                    Console.WriteLine("AutoUpdateSymOpenPos parsing error: " + ex.Message);
                }
            }
            else
            {
                AppLogger.Instance.Log("WARNING", $"Unknown packet type {ptype} received from client {client.RemoteIP}");
            }

        }
        public void SendData(object objData, OutPacketType ptype)
        {
            string strData = JsonConvert.SerializeObject(objData);
            var bytes = Encoding.ASCII.GetBytes(strData);
            if (tcp_server != null)
                tcp_server.SendToClientsAsync(bytes, (byte)ptype);
            SpreadGW.Web.WebBridge.Instance?.Forward(ptype, strData);
        }

        public void SendData(string strData, OutPacketType ptype)
        {
            var bytes = Encoding.ASCII.GetBytes(strData);
            if (tcp_server != null)
                tcp_server.SendToClientsAsync(bytes, (byte)ptype);
            SpreadGW.Web.WebBridge.Instance?.Forward(ptype, strData);
        }

        public void SendData(byte[] data, OutPacketType ptype)
        {
            if (tcp_server != null)
                tcp_server.SendToClientsAsync(data, (byte)ptype);
        }

    }
}
