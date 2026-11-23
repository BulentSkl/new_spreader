using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.ClientService
{
    public class ClientMsgReceivedEventArgs
    {
        public InPacketType PacketType;
        public object Packet;

        public ClientMsgReceivedEventArgs(InPacketType packetType, object packet)
        {
            PacketType = packetType;
            Packet = packet;
        }   
    }
}
