using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks.VIOP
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
            string dateSep = CultureInfo.CurrentUICulture.DateTimeFormat.DateSeparator;
            try
            {

                if (!string.IsNullOrEmpty(date))
                {
                 
                    date = date.Replace("/", dateSep);
                    date = date.Replace(".", dateSep);
                    return DateTime.Parse(date + " " + time);
                }
                else return DateTime.MinValue;
            }
            catch
            {
                Debug.Print($"DateTime Format Exception. Value:{date} {time} DateSep:{dateSep}");
                throw new Exception($"DateTime Format Exception. Value:{date} {time} DateSep:{dateSep}");
            }
        }
    }
}
