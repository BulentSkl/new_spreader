using Newtonsoft.Json;
using System.Text;

namespace SpreadGW
{
    public class AppLogger : IDisposable
    {
        public static AppLogger Instance { get; } = new AppLogger();

        private readonly string _basePath;
        private static readonly object _lock = new object();
        private StreamWriter _writer;
  
        public AppLogger()
        {
            _basePath = "/etc/spreadgw/logs";          
           

            OpenFile();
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
