using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Threading.Tasks;

namespace SpreadGW.SPAN
{
     
    public static class SpanDataLoader
    {
        private static Dictionary<string, double> scanRates = new Dictionary<string, double>();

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
                                scanRates[key] = fut.priceScan;
                            }
                        }
                    }
                }
            }
        }

        // Async versiyonu (büyük dosyalar için)
        public static async Task LoadFromFileAsync(string fileName)
        {
            if (File.Exists(fileName))
            {
                var lines = await File.ReadAllLinesAsync(fileName);
                var futPfs = SpanParser.Parse(lines);

                if (futPfs != null && futPfs.Count > 0)
                {
                    var estimatedCapacity = futPfs.Sum(fp => fp.futs?.Count ?? 0);
                    scanRates = new Dictionary<string, double>(estimatedCapacity);

                    foreach (var futPf in futPfs)
                    {
                        if (futPf.futs == null) continue;

                        foreach (var fut in futPf.futs)
                        {
                            if (fut.setlDate?.Length >= 6)
                            {
                                string key = CreateOptimizedKey(futPf.pfCode, fut.setlDate);
                                scanRates[key] = fut.priceScan;
                            }
                        }
                    }
                }
            }
        }

        // Memory efficient key creation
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

        public static Dictionary<string, double> GetScanRates() => scanRates;

        public static void ClearScanRates() => scanRates.Clear();
    }
}