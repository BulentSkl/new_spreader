//https://borsaistanbul.com/data/thb/2025/09/thb202509231.zip
using System.Net;
using SpreadGW.DB;

namespace SpreadGW
{
    public class PayBulletin
    {

        public bool ProcessBulletin(DateTime bulletinDate)
        {
            try
            {
                WebClient webClient = new WebClient();
                string csvFilename = $"thb{bulletinDate:yyyyMMdd}1.csv";
                string zipFilename = $"thb{bulletinDate:yyyyMMdd}1.zip";
                string zipFilePath = Path.Combine(AppSettings.DataPath, "bulletins", zipFilename);
                string csvFilePath = Path.Combine(AppSettings.DataPath, "bulletins", csvFilename);
                string ziplink = $"https://borsaistanbul.com/data/thb/{bulletinDate:yyyy}/{bulletinDate:MM}/{zipFilename}";
                Directory.CreateDirectory(Path.Combine(AppSettings.DataPath, "bulletins"));
                File.Delete(zipFilePath);
                File.Delete(csvFilePath);

                webClient.DownloadFile(ziplink, zipFilePath);
                System.IO.Compression.ZipFile.ExtractToDirectory(zipFilePath, Path.Combine(AppSettings.DataPath, "bulletins", ""));


                var parser = new CsvParser(csvFilePath);


                int count = 0;
                foreach (CsvRow item in parser)
                {
                    try
                    {
                        string sozlesmeKodu = item.GetString("ISLEM  KODU");
                        DateTime tarih = item.GetDate("TARIH");
                        double uzlasmaFiyati = item.GetDouble("KAPANIS FIYATI");
                        if (sozlesmeKodu.EndsWith(".E"))
                        {
                            sozlesmeKodu = sozlesmeKodu.Replace(".E", "");

                            SpreadDB.Instance.InsertBulletin(tarih, sozlesmeKodu, "PAY", uzlasmaFiyati);

                        }
                    }
                    catch (Exception ex)
                    {
                     //   Console.WriteLine($"Satır {count + 1} işlenirken hata: {ex.Message}");
                    }

                    count++;
                }
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"PayBulletin ProcessBulletin Error: {ex.Message}");
                return false;
            }
            return true;
        }
    }
}