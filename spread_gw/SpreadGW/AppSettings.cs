using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW
{
    internal static class AppSettings
    {
        public static string SpreadDBPath { get; set; }
        public static string ChartDBPath { get; set; }
        public static string DataPath { get; set; }
        public static string TempPath { get; set; }
        public static string MBridgeIP { get; set; }
        public static int MBridgePort { get; set; }

    }
}
