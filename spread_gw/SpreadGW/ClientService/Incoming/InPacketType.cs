using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.ClientService
{
    public enum InPacketType
    {
        Login = 0,
        Heartbeat = 1,
        UpdateTicket = 2,
        CancelTicket = 3,
        ReplaceTicket = 4,
        ManualOrder = 5,
        CancelBistOrder = 6,
        ReplaceBistOrder = 7,
        EmergencyStop = 8,
        SMS_OTP = 9,
        GenericReq = 10,
        ManualExecution = 11,
        AccountWebList = 12,
        JobUpdate = 13,
        StopOrder = 14,
        CancelStopOrder = 15,
        LadderSubscribe = 16,
        UpdatePositions = 17,
        AutoUpdateSymOpenPos = 18,
    }
    
}
