using Newtonsoft.Json;
using System.Text;

namespace SpreadGW
{
    public class AppLogger : IDisposable
    {
        /// <summary>Log klasörü; ilk kullanımdan önce config'den (paths:LogPath) atanır.</summary>
        public static string LogDirectory { get; set; } = "/etc/spreadgw/logs";

        private static readonly Lazy<AppLogger> _instance = new(() => new AppLogger());
        public static AppLogger Instance => _instance.Value;

        private readonly string _basePath;
        private static readonly object _lock = new object();
        private StreamWriter _writer;
  
        public AppLogger()
        {
            _basePath = LogDirectory;
            try
            {
                Directory.CreateDirectory(_basePath);
                OpenFile();
            }
            catch (Exception ex)
            {
                // Log dosyası açılamazsa uygulama durmasın; konsola yaz (systemd journal'a düşer)
                Console.Error.WriteLine($"AppLogger: '{_basePath}' açılamadı ({ex.Message}); loglar konsola yazılacak.");
                _writer = new StreamWriter(Console.OpenStandardOutput(), Encoding.UTF8) { AutoFlush = true };
            }
        }

        private void OpenFile()
        {
            var filePath = Path.Combine(_basePath, "SpreadGW_" + DateTime.Now.Date.ToString("yyyy-MM-dd")+".log");
                                  
            _writer = new StreamWriter(filePath, true, Encoding.UTF8)
            {
                AutoFlush = true
            };
        }

        public void Log(string message)
        {
            lock (_lock)
            {
                var now = DateTime.Now;
                try
                { 
                    _writer.WriteLine(message);
                }
                catch { }
            }
        }

        public void Log(string level, string message)
        {
            lock (_lock)
            {
                var now = DateTime.Now;
                try
                {                   
                    string formattedMessage = $"{now:yyyy-MM-dd HH:mm:ss} [{level}] {message}";
                    _writer.WriteLine(formattedMessage);
                }
                catch { }
            }
        }

        public void Log(object message)
        {
            string json = JsonConvert.SerializeObject(message);
            Log(json);
        }

        public void Dispose()
        {
            lock (_lock)
            {
                _writer?.Dispose();
            }
        }

    }
}
