using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW
{
    public enum SpreadCalcType
    {
        Front = 0,
        Rear = 1,
        Calendar = 2,
    }

    public enum ExecutionType
    {
        MM = 0,
        LM = 1
    }
    public enum MonthType
    {
        FrontMonth,
        RearMonth,
        Calendar
    }
}
