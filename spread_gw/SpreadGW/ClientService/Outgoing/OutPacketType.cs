using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.ClientService
{
    public enum OutPacketType
    {
        PairData = 0,
        UpdateTicket = 1,
        BISTOrderUpdate = 2,
        BISTExecution = 3,
        ClientNotification = 4,
        ManualOrdResponse = 5,
        PairPosition = 6,
        SymPosSum = 7,
        MarginInfo = 8,
        GenericMsg = 9,
        BackOfficePos = 10,
        MarketTime = 11,
        AWL_Position = 12,
        AWL_Order = 13,
        BotJob = 14,
        StopOrderUpdate = 15,
        LadderSnapshot = 16,
        LadderDelta = 17,
        PairPositionList = 18,
    }
}

