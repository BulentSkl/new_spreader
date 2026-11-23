using System;
using System.Globalization;

namespace SpreadGW.Geneks.Hisse
{
    public static class Helper
    {
        public static double ParseDouble(string value)
        {
            if (string.IsNullOrEmpty(value)) return 0;

            string uiSep = CultureInfo.CurrentUICulture.NumberFormat.NumberDecimalSeparator;
            return double.Parse(value.Replace(",", uiSep));
        }

        public static decimal ParseDecimal(string value)
        {
            if (string.IsNullOrEmpty(value)) return 0;

            string uiSep = CultureInfo.CurrentUICulture.NumberFormat.NumberDecimalSeparator;
            return decimal.Parse(value.Replace(",", uiSep));
        }

        internal static int ParseInt(string value)
        {
            if (!string.IsNullOrEmpty(value))
                return int.Parse(value);
            else return 0;
        }

        internal static DateTime ParseDateTime(string date, string time)
        {
            string dateSeparator = CultureInfo.CurrentUICulture.DateTimeFormat.DateSeparator;
            try
            {
                if (string.IsNullOrEmpty(date))
                    return DateTime.MinValue;
                date = date.Replace("/", dateSeparator);
                date = date.Replace(".", dateSeparator);
                return DateTime.Parse(date + " " + time);
            }
            catch
            {
                throw new Exception("DateTime Format Exception. Value:" + date + " " + time + " DateSep:" + dateSeparator);
            }
        }
    }
}
