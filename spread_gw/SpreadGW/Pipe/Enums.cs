using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Pipe
{
    public enum PipeInPacketType
    {
        PairData = 0,   
        TicketUpdate = 1,
        OrderUpdate = 2,
        Execution = 3,
        ClientNotification = 4,
        ManualOrderResponse = 5,
        PairPosition = 6,
        SymPosSum = 7,
    }

    public enum PipeOutPacketType
    {
        NewTicket = 0,
        CancelTicket = 1,
        ReplaceTicket = 2,
        ManualOrder = 3,
        CancelBistOrder = 4,
        ReplaceBistOrder = 5
    }

   
}
