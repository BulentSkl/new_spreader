namespace SpreadGW
{
    public static class BulletinManager
    {
        public static void DownloadTodayBulletins()
        {
            DownloadBulletins(DateTime.Now);
        }

        public static void DownloadPrevCloseBulletins()
        {
            DownloadBulletins(DateTime.Now);
        }

        public static void DownloadBulletins(DateTime bulletinDate)
        {
            ViopBulletin vb = new ViopBulletin();

            const int maxAttempts = 10;
            int attempt = 0;

            while (attempt < maxAttempts)
            {
                attempt++;
                try
                {
                    AppLogger.Instance.Log("INFO", $"Downloading Viop Bulletin for {bulletinDate:yyyy-MM-dd}...");
                    vb.ProcessBulletin(bulletinDate);
                    AppLogger.Instance.Log("INFO", $"Viop Bulletin processed successfully for {bulletinDate:yyyy-MM-dd}.");

                    break;
                }
                catch (Exception ex)
                {
                    AppLogger.Instance.Log("ERROR", $"ViopBulletin ProcessBulletin Error: {ex.Message}");
                    if (ex.Message.Contains("404"))
                    {
                        bulletinDate = bulletinDate.AddDays(-1);
                        continue;
                    }

                    if (attempt >= maxAttempts)
                    {
                        AppLogger.Instance.Log("ERROR", $"ViopBulletin ProcessBulletin giving up after {maxAttempts} attempts.");
                        break;
                    }

                    Thread.Sleep(TimeSpan.FromSeconds(30));
                }
            }

            try
            {
                AppLogger.Instance.Log("INFO", $"Downloading Pay Bulletin for {bulletinDate:yyyy-MM-dd}...");
                PayBulletin pb = new PayBulletin();
                pb.ProcessBulletin(bulletinDate);
                AppLogger.Instance.Log("INFO", $"Pay Bulletin processed successfully for {bulletinDate:yyyy-MM-dd}.");

            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"PayBulletin ProcessBulletin Error: {ex.Message}");
            }
        }
    }
}