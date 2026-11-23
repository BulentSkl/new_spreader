using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.ClientService.Incoming
{
    internal interface IIncomingPacket
    {
        internal InPacketType PType { get; set; }
    }
}
