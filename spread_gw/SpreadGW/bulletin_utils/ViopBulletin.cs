using System.Net;
using SpreadGW.DB;

namespace SpreadGW
{
    public class ViopBulletin
    {

        public bool ProcessBulletin(DateTime bulletinDate)
        {
            /*try
            {*/
                WebClient webClient = new WebClient();
                string csvFilename = $"viop_{bulletinDate:yyyyMMdd}.csv";
                string csvFilePath = Path.Combine(AppSettings.DataPath, "bulletins", csvFilename);
                string csvlink = $"https://borsaistanbul.com/data/vadeli/{csvFilename}";
                Directory.CreateDirectory(Path.Combine(AppSettings.DataPath, "bulletins"));
                File.Delete(csvFilePath);
                webClient.DownloadFile(csvlink, csvFilePath);

                var parser = new CsvParser(csvFilePath);
                int count = 0;
                foreach (CsvRow item in parser)
                {
                    try
                    {
                        string sozlesmeKodu = item.GetString("SOZLESME KODU");
                        DateTime tarih = item.GetDate("TARIH");
                        double uzlasmaFiyati = item.GetDouble("UZLASMA FIYATI");
                        if (sozlesmeKodu.StartsWith("F_"))
                            SpreadDB.Instance.InsertBulletin(tarih, sozlesmeKodu, "VIOP", uzlasmaFiyati);
                    }
                    catch (Exception ex)
                    {
                        // Console.WriteLine($"Satır {count + 1} işlenirken hata: {ex.Message}");
                    }

                    count++;
                }
           /* }
            catch (Exception ex)
            {
                Console.WriteLine(ex.Message);
                AppLogger.Instance.Log("ERROR", $"ViopBulletin ProcessBulletin Error: {ex.Message}");
                return false;
            }*/
            return true;
        }
    }
}