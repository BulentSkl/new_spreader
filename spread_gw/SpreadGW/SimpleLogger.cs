using Newtonsoft.Json;
using System.Text;

namespace SpreadGW
{
    public class SimpleLogger : IDisposable
    {
        private readonly string _basePath;
        private static readonly object _lock = new object();
        private StreamWriter _writer;
        private string _loggerName;
        private DateTime _currentDate;
        private DateTime FileReCreateTime = DateTime.MinValue;
        private TimeSpan _file_duration = TimeSpan.Zero;

        public SimpleLogger(string basePath, string logger_name, TimeSpan duration_of_file)
        {
            _basePath = basePath;
            _loggerName = logger_name;
            _currentDate = DateTime.Now.Date;

            _file_duration = duration_of_file;

            OpenFile();
        }

        private void OpenFile()
        {
            var folderPath = Path.Combine(_basePath, DateTime.Now.Date.ToString("yyyy-MM-dd"));
            var filePath = Path.Combine(folderPath, _loggerName + ".log");

            if (_file_duration != TimeSpan.Zero)
            {
                FileReCreateTime = DateTime.Now.AddMilliseconds(_file_duration.TotalMilliseconds);
                for (int i = 0; i < 100; i++)
                {
                    filePath = Path.Combine(folderPath, $"{_loggerName}_{i}.log");
                    if (!File.Exists(filePath))
                        break;
                }
            }

            Directory.CreateDirectory(folderPath);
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

                    if (now.Date != _currentDate || (FileReCreateTime != DateTime.MinValue && now > FileReCreateTime))
                    {
                        // Yeni gün, yeni dosya
                        _writer.Dispose();
                        _currentDate = now.Date;
                        OpenFile();
                    }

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

                    if (now.Date != _currentDate || (FileReCreateTime != DateTime.MinValue && now > FileReCreateTime))
                    {
                        // Yeni gün, yeni dosya
                        _writer.Dispose();
                        _currentDate = now.Date;
                        OpenFile();
                    }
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
