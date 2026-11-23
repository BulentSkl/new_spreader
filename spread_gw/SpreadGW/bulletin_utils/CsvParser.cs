using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;

public class CsvRow
{
    private readonly Dictionary<string, string> _data;
    private readonly Dictionary<string, int> _columnIndices;

    public CsvRow(Dictionary<string, string> data, Dictionary<string, int> columnIndices)
    {
        _data = data;
        _columnIndices = columnIndices;
    }

    public string GetString(string columnName)
    {
        if (_data.TryGetValue(columnName, out string value))
        {
            return value?.Trim() ?? string.Empty;
        }
        throw new ArgumentException($"Column '{columnName}' not found");
    }

    public DateTime GetDate(string columnName)
    {
        string value = GetString(columnName);
        if (string.IsNullOrEmpty(value))
            throw new InvalidOperationException($"Column '{columnName}' is empty or null");

        // Türkiye tarih formatları için çeşitli formatları dene
        string[] dateFormats = { 
            "dd.MM.yyyy", 
            "dd/MM/yyyy", 
            "yyyy-MM-dd", 
            "dd.MM.yyyy HH:mm:ss",
            "dd/MM/yyyy HH:mm:ss"
        };

        foreach (string format in dateFormats)
        {
            if (DateTime.TryParseExact(value, format, CultureInfo.InvariantCulture, DateTimeStyles.None, out DateTime date))
            {
                return date;
            }
        }

        // Eğer standart formatlar çalışmazsa, genel parse'ı dene
        if (DateTime.TryParse(value, new CultureInfo("tr-TR"), DateTimeStyles.None, out DateTime parsedDate))
        {
            return parsedDate;
        }

        throw new FormatException($"Cannot parse date value '{value}' in column '{columnName}'");
    }

public double GetDouble(string columnName)
    {
        string value = GetString(columnName);
        if (string.IsNullOrEmpty(value))
            throw new InvalidOperationException($"Column '{columnName}' is empty or null");

        // Önce orijinal değeri farklı formatlarla dene
        
        // 1. Doğrudan parse etmeyi dene (15.75 gibi nokta ondalık ayraçlı)
        if (double.TryParse(value, NumberStyles.Float, CultureInfo.InvariantCulture, out double resultDirect))
        {
            return resultDirect;
        }
        
        // 2. Türkiye formatını dene (15,75 gibi virgül ondalık ayraçlı)
        if (double.TryParse(value, NumberStyles.Float, new CultureInfo("tr-TR"), out double resultTR))
        {
            return resultTR;
        }
        
        // 3. Binlik ayraçlı sayıları işle
        string processedValue = value;
        
        // Eğer hem nokta hem virgül varsa, son nokta/virgülden öncekiler binlik ayracıdır
        int lastDotIndex = value.LastIndexOf('.');
        int lastCommaIndex = value.LastIndexOf(',');
        
        if (lastDotIndex > -1 && lastCommaIndex > -1)
        {
            // Hem nokta hem virgül var - hangisi son geliyorsa o ondalık ayracı
            if (lastDotIndex > lastCommaIndex)
            {
                // Nokta ondalık ayracı (örn: 1.234.567,89 -> yanlış format olur)
                // Bu durumda virgülden önceki noktalar binlik ayracı
                processedValue = value.Substring(0, lastCommaIndex).Replace(".", "") + "." + value.Substring(lastCommaIndex + 1);
            }
            else
            {
                // Virgül ondalık ayracı (örn: 1,234,567.89 -> yanlış format olur) 
                // Bu durumda noktadan önceki virgüller binlik ayracı
                processedValue = value.Substring(0, lastDotIndex).Replace(",", "") + "." + value.Substring(lastDotIndex + 1);
            }
        }
        else if (lastCommaIndex > -1 && lastCommaIndex == value.IndexOf(','))
        {
            // Sadece bir virgül var - ondalık ayracı olarak kullan
            processedValue = value.Replace(",", ".");
        }
        else if (lastDotIndex > -1 && lastDotIndex != value.IndexOf('.'))
        {
            // Birden fazla nokta var - sonuncusu hariç binlik ayracı
            processedValue = value.Substring(0, lastDotIndex).Replace(".", "") + "." + value.Substring(lastDotIndex + 1);
        }
        // Tek nokta varsa zaten doğrudan parse edilecek
        
        // 4. İşlenmiş değeri parse etmeyi dene
        if (double.TryParse(processedValue, NumberStyles.Float, CultureInfo.InvariantCulture, out double resultProcessed))
        {
            return resultProcessed;
        }

        throw new FormatException($"Cannot parse double value '{value}' in column '{columnName}'. Processed as: '{processedValue}'");
    }

    public int GetInt(string columnName)
    {
        string value = GetString(columnName);
        if (string.IsNullOrEmpty(value))
            throw new InvalidOperationException($"Column '{columnName}' is empty or null");

        // Binlik ayracı noktalarını kaldır
        value = value.Replace(".", "");
        
        if (int.TryParse(value, NumberStyles.Integer, CultureInfo.InvariantCulture, out int result))
        {
            return result;
        }

        throw new FormatException($"Cannot parse integer value '{value}' in column '{columnName}'");
    }

    public long GetLong(string columnName)
    {
        string value = GetString(columnName);
        if (string.IsNullOrEmpty(value))
            throw new InvalidOperationException($"Column '{columnName}' is empty or null");

        // Binlik ayracı noktalarını kaldır
        value = value.Replace(".", "");
        
        if (long.TryParse(value, NumberStyles.Integer, CultureInfo.InvariantCulture, out long result))
        {
            return result;
        }

        throw new FormatException($"Cannot parse long value '{value}' in column '{columnName}'");
    }

    public bool HasColumn(string columnName)
    {
        return _data.ContainsKey(columnName);
    }

    public IEnumerable<string> GetColumnNames()
    {
        return _columnIndices.Keys;
    }
}

public class CsvParser : IEnumerable<CsvRow>
{
    private readonly List<CsvRow> _rows;
    private readonly Dictionary<string, int> _columnIndices;

    public CsvParser(string filePath)
    {
        _rows = new List<CsvRow>();
        _columnIndices = new Dictionary<string, int>();
        ParseFile(filePath);
    }

    public CsvParser(Stream stream)
    {
        _rows = new List<CsvRow>();
        _columnIndices = new Dictionary<string, int>();
        ParseStream(stream);
    }

    private void ParseFile(string filePath)
    {
        using var fileStream = new FileStream(filePath, FileMode.Open, FileAccess.Read);
        ParseStream(fileStream);
    }

    private void ParseStream(Stream stream)
    {
        using var reader = new StreamReader(stream, System.Text.Encoding.UTF8);
        
        string headerLine = reader.ReadLine();
        if (string.IsNullOrEmpty(headerLine))
            throw new InvalidDataException("CSV file is empty or header is missing");

        // Header'ı parse et (noktalı virgülle ayrılmış)
        string[] headers = headerLine.Split(';');
        
        for (int i = 0; i < headers.Length; i++)
        {
            string columnName = headers[i].Trim();
            if (!string.IsNullOrEmpty(columnName))
            {
                _columnIndices[columnName] = i;
            }
        }

        // Data satırlarını parse et
        string line;
        int lineNumber = 2; // Header'dan sonra başlıyoruz

        while ((line = reader.ReadLine()) != null)
        {
            if (string.IsNullOrWhiteSpace(line))
            {
                lineNumber++;
                continue;
            }

            try
            {
                string[] values = line.Split(';');
                var rowData = new Dictionary<string, string>();

                foreach (var kvp in _columnIndices)
                {
                    string columnName = kvp.Key;
                    int columnIndex = kvp.Value;
                    
                    if (columnIndex < values.Length)
                    {
                        rowData[columnName] = values[columnIndex]?.Trim();
                    }
                    else
                    {
                        rowData[columnName] = string.Empty;
                    }
                }

                _rows.Add(new CsvRow(rowData, _columnIndices));
            }
            catch (Exception ex)
            {
                throw new InvalidDataException($"Error parsing line {lineNumber}: {ex.Message}", ex);
            }

            lineNumber++;
        }
    }

    public int Count => _rows.Count;
    
    public CsvRow this[int index] => _rows[index];

    public IEnumerable<string> GetColumnNames()
    {
        return _columnIndices.Keys;
    }

    public System.Collections.IEnumerator GetEnumerator()
    {
        return _rows.GetEnumerator();
    }

    IEnumerator<CsvRow> IEnumerable<CsvRow>.GetEnumerator()
    {
        return _rows.GetEnumerator();
    }
}