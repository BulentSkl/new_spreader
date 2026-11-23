using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Threading.Tasks;

namespace SpreadGW.SPAN
{
    public static class SpanParser
    {
        public static List<futPf> Parse(string[] lines)
        {
            int totLine = lines.Length;
            // Tahmini kapasite - her 20 satırda bir futPf olduğunu varsayıyoruz
            List<futPf> futpfs = new List<futPf>(totLine / 20);

            int l = 0;
            List<string> futPfLines = new List<string>(100); // Ortalama futPf boyutu
            bool infutPf = false;

            while (l < totLine)
            {
                var currentLine = lines[l];

                if (infutPf)
                    futPfLines.Add(currentLine);

                if (currentLine.AsSpan().Contains("<futPf>".AsSpan(), StringComparison.Ordinal))
                {
                    futPfLines.Clear();
                    infutPf = true;
                }
                else if (currentLine.AsSpan().Contains("</futPf>".AsSpan(), StringComparison.Ordinal))
                {
                    var temp = ParseFutPf(futPfLines);
                    //if (string.Equals(temp.setlMeth, "DELIV", StringComparison.Ordinal))
                        futpfs.Add(temp);
                    infutPf = false;
                }

                l++;
            }

            return futpfs;
        }

        private static futPf ParseFutPf(List<string> lines)
        {
            List<string> futLines = new List<string>(50); // Ortalama fut boyutu

            futPf fp = new futPf();
            bool inFut = false;

            foreach (var line in lines)
            {
                if (inFut)
                    futLines.Add(line);

                var lineSpan = line.AsSpan();

                if (lineSpan.Contains("<pfCode>".AsSpan(), StringComparison.Ordinal))
                {
                    fp.pfCode = GetValueOptimized(line);
                }
                else if (lineSpan.Contains("<valueMeth>".AsSpan(), StringComparison.Ordinal))
                {
                    fp.valueMeth = GetValueOptimized(line);
                }
                else if (lineSpan.Contains("<priceMeth>".AsSpan(), StringComparison.Ordinal))
                {
                    fp.priceMeth = GetValueOptimized(line);
                }
                else if (lineSpan.Contains("<setlMeth>".AsSpan(), StringComparison.Ordinal))
                {
                    fp.setlMeth = GetValueOptimized(line);
                }
                else if (lineSpan.Contains("<fut>".AsSpan(), StringComparison.Ordinal))
                {
                    futLines.Clear();
                    inFut = true;
                }
                else if (lineSpan.Contains("</fut>".AsSpan(), StringComparison.Ordinal))
                {
                    fp.futs.Add(ParseFut(futLines));
                    inFut = false;
                }
            }
            return fp;
        }

        private static fut ParseFut(List<string> lines)
        {
            fut f = new fut();

            foreach (var line in lines)
            {
                var lineSpan = line.AsSpan();

                if (lineSpan.Contains("<setlDate>".AsSpan(), StringComparison.Ordinal))
                {
                    f.setlDate = GetValueOptimized(line);
                }
                else if (lineSpan.Contains("<priceScanPct>".AsSpan(), StringComparison.Ordinal))
                {
                    var valueStr = GetValueOptimized(line);
                    if (double.TryParse(valueStr, out double result))
                        f.priceScan = result;
                }
            }
            return f;
        }

        // Optimize edilmiş getValue metodu
        private static string GetValueOptimized(string line)
        {
            ReadOnlySpan<char> span = line.AsSpan();
            int startIndex = span.IndexOf('>') + 1;
            int endIndex = span.Slice(startIndex).IndexOf('<');

            if (endIndex == -1)
                return string.Empty;

            return span.Slice(startIndex, endIndex).ToString();
        }

        // Paralel işleme için alternatif metod (çok büyük dosyalar için)
        public static List<futPf> ParseParallel(string[] lines)
        {
            var futPfSections = ExtractFutPfSections(lines);

            var futpfs = futPfSections.AsParallel()
                .Select(section => ParseFutPf(section))
                //.Where(fp => string.Equals(fp.setlMeth, "DELIV", StringComparison.Ordinal))
                .ToList();

            return futpfs;
        }

        private static List<List<string>> ExtractFutPfSections(string[] lines)
        {
            var sections = new List<List<string>>();
            var currentSection = new List<string>();
            bool inSection = false;

            foreach (var line in lines)
            {
                if (line.AsSpan().Contains("<futPf>".AsSpan(), StringComparison.Ordinal))
                {
                    currentSection = new List<string>();
                    inSection = true;
                }

                if (inSection)
                    currentSection.Add(line);

                if (line.AsSpan().Contains("</futPf>".AsSpan(), StringComparison.Ordinal))
                {
                    sections.Add(currentSection);
                    inSection = false;
                }
            }

            return sections;
        }
    }
}