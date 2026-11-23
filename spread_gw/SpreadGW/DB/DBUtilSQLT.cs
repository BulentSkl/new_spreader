
using System;

namespace SpreadGW.DB
{
    public static class DBUtilSQLT
    {
        public static int ReadInt(object value) => value == DBNull.Value ? 0 : (int)value;

        public static long ReadLong(object value) => value is long num ? num : value == DBNull.Value ? 0L : (long)value;

        public static string ReadString(object value) => value == DBNull.Value ? null : value.ToString();

        public static char ReadChar(object value) => value == DBNull.Value ? ' ' : ((string)value).ToCharArray()[0];

        public static decimal ReadDecimal(object value) => value == DBNull.Value ? 0M : (decimal)value;

        public static bool ReadBool(object value) => value != DBNull.Value && (bool)value;

        public static double ReadDouble(object value) => value == DBNull.Value ? 0.0 : (double)value;

        public static DateTime ReadDate(object value)
        {
            if (value == DBNull.Value)
                return DateTime.MinValue;

            try
            {
                // Npgsql timestamptz'yi UTC döndürür (00:00+03 → önceki gün 21:00Z);
                // .Date ile gün kaymasın diye yerel saate çevrilir. date/timestamp kolonları Unspecified gelir.
                var dt = Convert.ToDateTime(value);
                return dt.Kind == DateTimeKind.Utc ? dt.ToLocalTime() : dt;
            }
            catch
            {
                return DateTime.MinValue;
            }
        }

        public static string GetString(string str) => !string.IsNullOrEmpty(str.Trim()) ? str : "";
    }
}
