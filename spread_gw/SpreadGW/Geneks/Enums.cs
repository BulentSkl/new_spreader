using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks
{
    public enum ChannelStatus
    {
        Unknown,
        LoggedOn,
        LoginFailed,
        WaitingOTP,
    }
    public enum OrderStatus
    {
        PENDING_CANCELREPLACE = '6',
        REPLACED = '5',
        PENDING_REPLACE = 'E',
        ACCEPTED_FOR_BIDDING = 'D',
        EXPIRED = 'C',
        CALCULATED = 'B',
        PENDING_NEW = 'A',
        SUSPENDED = '9',
        STOPPED = '7',
        PENDING_CANCEL = '6',
        CANCELED = '4',
        DONE_FOR_DAY = '3',
        FILLED = '2',
        PARTIALLY_FILLED = '1',
        NEW = '0',
        REJECTED = '8',
        UNKNOWN = 'X'
    }

    public enum OrderSide
    {
        Unknown = '0',
        Buy = '1',
        Sell = '2'
    }

    public enum OrderType
    {
        FOREX = 'C',
        MARKET_WITH_LEFTOVER_AS_LIMIT = 'K',
        COUNTER_ORDER_SELECTION = 'Q',
        PEGGED = 'P',
        NEXT_FUND_VALUATION_POINT = 'M',
        PREVIOUS_FUND_VALUATION_POINT = 'L',
        MARKET_WITH_LEFT_OVER_AS_LIMIT = 'K',
        MARKET_IF_TOUCHED = 'J',
        FUNARI = 'I',
        FOREX_PREVIOUSLY_QUOTED = 'H',
        FOREX_SWAP = 'G',
        FOREX_LIMIT = 'F',
        PREVIOUSLY_INDICATED = 'E',
        FOREX_MARKET = 'C',
        LIMIT_ON_CLOSE = 'B',
        ON_CLOSE = 'A',
        ON_BASIS = '9',
        LIMIT_WITH_OR_WITHOUT = '8',
        LIMIT_OR_BETTER = '7',
        WITH_OR_WITHOUT = '6',
        MARKET_ON_CLOSE = '5',
        STOP_LIMIT = '4',
        STOP = '3',
        LIMIT = '2',
        MARKET = '1',
        PREVIOUSLY_QUOTED = 'D'
    }

    public enum OrderTimeInForce
    {
        DAY = '0',
        GOOD_TILL_CANCEL = '1',
        AT_THE_OPENING = '2',
        IMMEDIATE_OR_CANCEL = '3', //KIE
        FILL_OR_KILL = '4', //GIE
        GOOD_TILL_CROSSING = '5',
        GOOD_TILL_DATE = '6',
        AT_THE_CLOSE = '7',
        GOOD_THROUGH_CROSSING = '8',
        AT_CROSSING = '9'
    }
}
