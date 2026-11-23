using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Net;
using System.Text;
using System.Threading.Tasks;
using SpreadGW.DB;

namespace SpreadGW.SPAN
{
    public static class SpanUtil
    {
        private static Dictionary<string, double> scanRates = new Dictionary<string, double>();

        public static double GetPriceScan(string symbol)
        {
            if (scanRates.TryGetValue(symbol, out double value))
                return value;

            return 0;
        }
        /*public static void LoadFromFile(string fileName)
        {
            if (File.Exists(fileName))
            {
                var lines = File.ReadAllLines(fileName);
                var futPfs = SpanParser.Parse(lines);
                if (futPfs != null && futPfs.Count > 0)
                {
                    foreach (var futPf in futPfs)
                    {
                        foreach (var fut in futPf.futs)
                        {
                            string key = $"F_{futPf.pfCode}{fut.setlDate.Substring(4, 2)}{fut.setlDate.Substring(2, 2)}";
                            scanRates.Add(key, fut.priceScan);
                        }
                    }
                }
            }
        }*/

        private static string CreateOptimizedKey(string pfCode, string setlDate)
        {
            if (string.IsNullOrEmpty(pfCode) || string.IsNullOrEmpty(setlDate))
                return string.Empty;

            var keyLength = 2 + pfCode.Length + 4; // "F_" + pfCode + MMYY

            return string.Create(keyLength, (pfCode, setlDate), (span, state) =>
            {
                "F_".AsSpan().CopyTo(span);
                var offset = 2;

                state.pfCode.AsSpan().CopyTo(span.Slice(offset));
                offset += state.pfCode.Length;

                // MMYY formatında tarih
                if (state.setlDate.Length >= 6)
                {
                    state.setlDate.AsSpan(4, 2).CopyTo(span.Slice(offset)); // MM
                    state.setlDate.AsSpan(2, 2).CopyTo(span.Slice(offset + 2)); // YY
                }
            });
        }


        public static void LoadFromFile(string fileName)
        {
            if (File.Exists(fileName))
            {
                var lines = File.ReadAllLines(fileName);
                var futPfs = SpanParser.Parse(lines);

                if (futPfs != null && futPfs.Count > 0)
                {
                    // Dictionary kapasitesini önceden hesapla
                    var estimatedCapacity = futPfs.Sum(fp => fp.futs?.Count ?? 0);
                    scanRates = new Dictionary<string, double>(estimatedCapacity);

                    foreach (var futPf in futPfs)
                    {
                        if (futPf.futs == null) continue;

                        foreach (var fut in futPf.futs)
                        {
                            if (fut.setlDate?.Length >= 6)
                            {

                                // Optimize edilmiş key oluşturma
                                string key = CreateOptimizedKey(futPf.pfCode, fut.setlDate);
                                SpreadDB.Instance.SaveScanRate(new Tuple<string, double>(key, fut.priceScan));
                                //scanRates[key] = fut.priceScan;
                            }
                        }
                    }
                }
            }
        }

      

        public static void LoadFromWeb()//string url)
        {
            string dayCode = DateTime.Now.ToString("yyMMdd");
            string zipFilename = $"TAKASINT_-CCP__-BI-_____-{dayCode}-001.zip";
            string xmlFilename = $"TAKASINT_-CCP__-BI-_____-{dayCode}-001.xml";
            string url = $"https://wwwdata.takasbank.com.tr/pardosya/Prod/{dayCode}/{zipFilename}";

            WebClient webClient = new WebClient();
            webClient.DownloadFile(url, Path.Combine(AppSettings.DataPath, "span", zipFilename));
            File.Delete(Path.Combine(AppSettings.DataPath, "span", xmlFilename));
            System.IO.Compression.ZipFile.ExtractToDirectory(Path.Combine(AppSettings.DataPath, "span", zipFilename), Path.Combine(AppSettings.DataPath, "span", ""));
            LoadFromFile(Path.Combine(AppSettings.DataPath, "span", xmlFilename));
        }
    }
}
