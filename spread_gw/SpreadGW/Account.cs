using Newtonsoft.Json;
using SpreadGW;
using SpreadGW.Positions;
using SpreadGW.Geneks;
using SpreadGW.Geneks.Hisse;
using SpreadGW.Geneks.VIOP;
using System.Collections.Specialized;
public class Account
{
    public long AccountID { get; set; }
    public string AccountName { get; set; }

    public PositionManager Positions { get; set; }
    public TicketStore Tickets { get; set; }

    public GeneksWebHisseV304 spot_web = null;
    public GeneksWebVIOP viop_web = null;
  
    public Account(long accountId)
    {
        AccountID = accountId;
        Positions = new PositionManager();
        Positions.Init(accountId);
        Tickets = new TicketStore();
        Tickets.Init(accountId);

        setup_spot_web();
        setup_viop_web();
    }

    private void setup_spot_web()
    {
        string fn = AppSettings.DataPath + $"acc_web_spot_{AccountID}.json";
        if (File.Exists(fn))
        {
            try
            {
                string json = File.ReadAllText(fn);
                var wconfig = JsonConvert.DeserializeObject<AccountWebConfig>(json);
                if (wconfig.enabled == 1)
                {
                    spot_web = new GeneksWebHisseV304();
                    spot_web.URL = wconfig.url;
                    spot_web.ChannelName = "SPOT";
                    spot_web.AccountName = AccountName;
                    spot_web.UserName = wconfig.user_name;
                    spot_web.Password = wconfig.password;
                    spot_web.AccountNo = wconfig.account_no;
                    spot_web.VendorID = wconfig.vendor_id;
                    spot_web.VendorPass = wconfig.vendor_pass;
                    spot_web.StaticOTP = wconfig.static_otp;
                    spot_web.SourceIP = wconfig.src_ip;
                    spot_web.UseDealerLogin = wconfig.dealer_login == 1;
                    spot_web.HashingType = wconfig.hashing_type ?? PasswordHashing.Default;
                   // spot_web.OnMarginChanged += on_spot_web_margin_changed;
                    spot_web.Logger = new SimpleLogger( AppSettings.TempPath, $"acc_web_spot_{AccountID}", TimeSpan.Zero);
                }
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Error loading spot web data for account {AccountID}: {ex.Message}");
            }
        }
        else
        {
            AppLogger.Instance.Log("ERROR", $"Spot web config file not found for account {AccountID}: {fn}");
        }
    }

 

    private void setup_viop_web()
    {
        string fn = AppSettings.DataPath + $"acc_web_viop_{AccountID}.json";
        if (File.Exists(fn))
        {
            try
            {
                string json = File.ReadAllText(fn);
                var wconfig = JsonConvert.DeserializeObject<AccountWebConfig>(json);
                if (wconfig.enabled == 1)
                {
                    viop_web = new GeneksWebVIOP();
                    viop_web.URL = wconfig.url;
                    viop_web.ChannelName = "VIOP";
                    viop_web.AccountName = AccountName;
                    viop_web.UserName = wconfig.user_name;
                    viop_web.Password = wconfig.password;
                    viop_web.AccountNo = wconfig.account_no;
                    viop_web.VendorID = wconfig.vendor_id;
                    viop_web.VendorPass = wconfig.vendor_pass;
                    viop_web.StaticOTP = wconfig.static_otp;      
                    viop_web.SourceIP = wconfig.src_ip;              
                    viop_web.HashingType = wconfig.hashing_type ?? PasswordHashing.Default;
                    viop_web.Logger = new SimpleLogger(AppSettings.TempPath, $"acc_web_viop_{AccountID}", TimeSpan.Zero);
                    viop_web.Init();
                }
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"Error loading viop web data for account {AccountID}: {ex.Message}");
            }
        }
        else
        {
            AppLogger.Instance.Log("ERROR", $"VIOP web config file not found for account {AccountID}: {fn}");
        }   
    }

    public void StartSpotWeb()
    {
        if (spot_web != null)
        {
            spot_web.Init();
        }
        else
        {
            AppLogger.Instance.Log("WARNING", "Spot web not configured for this account.");
        }
    }


}
