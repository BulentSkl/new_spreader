using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.DB
{
    public static class TimeFrameHelper
    {
        public static DateTime GetTimeFrameStart(DateTime timestamp, string timeFrame)
        {
            switch (timeFrame)
            {
                case "m1": // 1 Dakika
                    return new DateTime(timestamp.Year, timestamp.Month, timestamp.Day, timestamp.Hour, timestamp.Minute, 0);

                case "m5": // 5 Dakika
                    var fiveMinutes = (timestamp.Minute / 5) * 5;
                    return new DateTime(timestamp.Year, timestamp.Month, timestamp.Day, timestamp.Hour, fiveMinutes, 0);

                case "m15": // 15 Dakika
                    var quarterHour = (timestamp.Minute / 15) * 15;
                    return new DateTime(timestamp.Year, timestamp.Month, timestamp.Day, timestamp.Hour, quarterHour, 0);

                case "m30": // 30 Dakika
                    var halfHour = (timestamp.Minute / 30) * 30;
                    return new DateTime(timestamp.Year, timestamp.Month, timestamp.Day, timestamp.Hour, halfHour, 0);

                case "h1": // 1 Saat
                    return new DateTime(timestamp.Year, timestamp.Month, timestamp.Day, timestamp.Hour, 0, 0);

                case "d1": // 1 Gün
                    return new DateTime(timestamp.Year, timestamp.Month, timestamp.Day, 0, 0, 0);

                default:
                    throw new ArgumentException($"Unsupported time frame: {timeFrame}");
            }
        }
    }

}
