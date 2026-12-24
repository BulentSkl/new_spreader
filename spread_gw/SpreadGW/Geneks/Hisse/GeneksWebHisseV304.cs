 
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Net;
using System.Text;

namespace SpreadGW.Geneks.Hisse
{
    public class GeneksWebHisseV304  
    {
        public event EventHandler<MarginInfo> OnMarginChanged;
        public string AccountName { get; set; }
        public string ChannelName { get; set; }
        public int ChannelID { get; set; }
        public bool GenerateRefID { get; set; }

        public string SessionID { get; set; }

        public string OTPNo { get; set; }
        public string VendorID { get; set; }
        public string VendorPass { get; set; }
        public string StaticOTP { get; set; }
        public string SourceIP { get; set; }
        /// <summary>true: LOGIN + OTPLOGIN yerine DEALERLOGIN ile giriş yapılır (config: dealer_login = 1).</summary>
        public bool UseDealerLogin { get; set; }
        /// <summary>Şifre gönderim biçimi: 0 açık, 1 MD5, 2 SHA-256 (config: hashing_type).</summary>
        public int HashingType { get; set; } = PasswordHashing.Default;
      
        public ChannelStatus Status { get; set; }
     
        private List<HisseEmir> _emirler = new List<HisseEmir>();

        public List<Order> Orders { get; set; } = new List<Order>();
        public List<Trade> Trades { get; } = new List<Trade>();
        public List<Position> Positions { get; } = new List<Position>();

        public AccountDetail accDetail = new AccountDetail();
        public SimpleLogger Logger { get; set; }
        public string URL { get; set; }
        public string UserName { get; set; }
        public string AccountNo { get; set; }
        public string Password { get; set; }

        public MarginInfo Margin { get; } = new MarginInfo();

        private int session_error_count = 0;
        

        public bool EnableLogging { get; set; }

        private object _ordersLocker = new object();
    //    private NewOrderRequest LastNewOrdRequest = null;

        public string RequestUrl(string paremeters, string method = "POST")
        {
            if (this.Logger != null )
               this.Logger.Log($"> Request :{DateTime.Now:HH:mm:ss} -- URL: {GeneksLogMask.Apply(paremeters)}");
            HttpWebRequest webRequest = WebRequest.Create(string.Format($"{URL}?{0}", paremeters)) as HttpWebRequest;
            byte[] requestData = Encoding.Default.GetBytes(paremeters);

            string resp = "";

            webRequest.Method = method;
            webRequest.ContentType = "application/x-www-form-urlencoded";
            webRequest.ContentLength = requestData.Length;

            webRequest.KeepAlive = true;
            webRequest.Timeout = 4000;
            webRequest.ReadWriteTimeout = 4000;

            Stream requestStream = webRequest.GetRequestStream();
            requestStream.Write(requestData, 0, requestData.Length);
            requestStream.Close();

            WebResponse response = webRequest.GetResponse();
            if (((HttpWebResponse)response).StatusCode != HttpStatusCode.OK)
                return "";

            Stream responseStream = response.GetResponseStream();
            StreamReader reader = new StreamReader(responseStream);
            resp = reader.ReadToEnd();

           if (Logger != null)
                 Logger.Log("< Response :" + resp);

            return resp;

        }

        public void Init()
        {
            accDetail.KullaniciKodu = UserName;
            accDetail.HesapNo = AccountNo;
            accDetail.Password = Password;
            accDetail.EncPassword = PasswordHashing.Encode(Password, HashingType);
            accDetail.VendorID = VendorID;
            accDetail.VendorPass = VendorPass;
            accDetail.ClientIP = SourceIP;
            session_error_count = 0;
            if (UseDealerLogin)
                DealerLogin();
            else
                Login();
        }

 
      /*  public OrderResponse CancelOrder(CancelOrderRequest req)
        {

            var emir = _emirler.FirstOrDefault(e => e.ReferansNo == req.OrderID);
            if (emir == null)
                return new OrderResponse(false, "-1", "Emir Bulunamadı!");

            HISSEEMIRSIL_REQ hreq = new HISSEEMIRSIL_REQ();
            hreq.ReferansNo = emir.ReferansNo;
            hreq.Miktar = emir.Miktar;
            hreq.Fiyat = emir.Fiyat;
            hreq.Sure = emir.Sure;
            hreq.FiyatTipi = emir.FiyatTipi;

          //  long unixTime = ((DateTimeOffset)DateTime.Now).ToUnixTimeMilliseconds();


            string cmd = hreq.GetCmd(accDetail);
            string httpResp = "";
            try
            {
                httpResp = RequestUrl(cmd);
            }
            catch (Exception ex)
            {
                return new OrderResponse(false, "9999", ex.Message);
            }             

            if (string.IsNullOrEmpty(httpResp))
                return null;
            HISSEEMIRSIL_RESP hisseemirsilResp = new HISSEEMIRSIL_RESP(httpResp);
            return hisseemirsilResp.Success ? new OrderResponse(true, "0", "Gönderildi") : new OrderResponse(false, "0", hisseemirsilResp.Mesaj);

            
        }*/
        public MarginInfo GetMargin()
        {
            if (session_error_count > 2)
            {
                AppLogger.Instance.Log("ERROR", $"{AccountName} Session error limit exceeded");
                Status = ChannelStatus.LoginFailed;
                return null;
            }

            MarginInfo ret = new MarginInfo();

            var cmd = new HESAPBILGI_REQ().getCmd(accDetail);
            string httpResp = "";
            try
            {
                httpResp = RequestUrl(cmd);            
            }
            catch (Exception ex)
            {
                AppLogger.Instance.Log("ERROR", $"{AccountName} Error in GetMargin (SPOT): {ex.Message}");
                Status = ChannelStatus.LoginFailed;
                return null;
            }

            if (!string.IsNullOrEmpty(httpResp))
            {
                var hbr = new HESAPBILGI_RESP();
                hbr.Parse(httpResp);
                ret.ChannelName = ChannelName;

                if (hbr.Success)
                {
                    ret.Cash = hbr.CariBakiye;
                    ret.Available = hbr.Overall;
                    ret.T1Cash = hbr.T1;
                    ret.T2Cash = hbr.T2;
                    ret.CreditLimit = hbr.KrediLimiti;
                    ret.CreditAvailable = hbr.KrediBakiyesi;
                    ret.IntradayNet = hbr.ASN;
                    ret.Overall = hbr.Overall;
                    ret.UpdateTime = DateTime.Now;
                    session_error_count = 0;
                  //  OnMarginChanged?.Invoke(this, ret);
                }
                else if (hbr.Message.Contains("[1203]"))
                {
                   // Status = ChannelStatus.LoginFailed;
                    session_error_count++;
                }
            }
            return ret;
        }
        public List<Order> GetOrders()
        {
            List<Order> retList = new List<Order>();

            var cmd = new GUNLUKISLEM_REQ().GetCmd(accDetail);

            string httpResp = "";
            try
            {
                httpResp = RequestUrl(cmd);
            }
            catch (Exception ex)
            {
                throw new Exception(ex.Message);
            }

            // Hata boş listeyle karışmasın: çağıran, işlem yok ile liste alınamadı'yı ayırmak zorunda.
            if (string.IsNullOrEmpty(httpResp))
                throw new Exception("Aracı kurum boş cevap döndü.");
            else
            {
                var hgi_resp = GUNLUKISLEM_RESP.Parse(httpResp);

                if (!hgi_resp.Success)
                    throw new Exception(hgi_resp.Hata ?? "Aracı kurum cevabı anlaşılamadı.");

                if (hgi_resp.Emirler.Count > 0)
                {
                    lock (_ordersLocker)
                    {

                        _emirler.Clear();
                        _emirler.AddRange(hgi_resp.Emirler);

                        foreach (var hord in hgi_resp.Emirler)
                        {
                            EmirDurumKod durum = EmirDurumKodlari.GetDurumKod(int.Parse(hord.Durum));
                            retList.Add(new Order()
                            {
                                Side = GetOrderSide(hord.AlSat),
                                Symbol = hord.KisaKod,
                                Price = hord.Fiyat,
                                AvgPx = hord.OrtalamaGercFiyat,
                                Qty = hord.Miktar,
                                CumQty = hord.Miktar - hord.Kalan,
                                LeavesQty = hord.Kalan,
                                OrderID = hord.ReferansNo,
                                OrderTime = ParseDateTime(hord.EmirGirisTarihi),//DateTime.Parse(vord.EmirTarihi),
                                OrdStatus = durum.Status,
                                OrdType = hord.FiyatTipi == "1" ? OrderType.LIMIT : OrderType.MARKET,
                                Description = durum.Aciklama,
                                ChannelID = ChannelID,
                                TimeInForce = GetTimeInForce(hord)
                            });
                        }
                        Orders.Clear();
                        Orders.AddRange(retList);
                    }
                    //OnOrderListChanged?.Invoke(this, new OrderListChangedEventArgs(this, Orders.ToList()));
                }
            }
            return retList;
        }

        private OrderTimeInForce GetTimeInForce(HisseEmir vord)
        {
            if (vord.Sure == "0")
                return OrderTimeInForce.DAY;

            if (vord.Sure == "1")
                return OrderTimeInForce.GOOD_TILL_CANCEL;

            if (vord.Sure == "3")
                return OrderTimeInForce.IMMEDIATE_OR_CANCEL;

            if (vord.Sure == "4")
                return OrderTimeInForce.FILL_OR_KILL;

            if (vord.Sure == "6")
                return OrderTimeInForce.GOOD_TILL_DATE;

            return OrderTimeInForce.DAY;
        }

        private DateTime ParseDateTime(string tarih)
        {
            //29/04/2022 14:39:31

            int day = int.Parse(tarih.Substring(0, 2));
            int month = int.Parse(tarih.Substring(3, 2));
            int year = int.Parse(tarih.Substring(6, 4));
            int hh = int.Parse(tarih.Substring(11, 2));
            int mm = int.Parse(tarih.Substring(14, 2));
            int ss = int.Parse(tarih.Substring(17, 2));

            return new DateTime(year, month, day, hh, mm, ss);
        }

        private OrderSide GetOrderSide(string alisSatis)
        {
            if (alisSatis == "AL")
                return OrderSide.Buy;
            if (alisSatis == "SAT")
                return OrderSide.Sell;
            return OrderSide.Unknown;
        }
        public List<Position> GetPositions()
        {
            return null;
        }

        public List<Trade> GetTrades()
        {
            return null;
        }

    /*    public OrderResponse ReplaceOrder(ReplaceOrderRequest req)
        {
            var emir = _emirler.FirstOrDefault(e => e.ReferansNo == req.OrderID);
            if (emir == null)
                return new OrderResponse(false, "-1", "Emir Bulunamadı!");

            HISSEIYILESTIR_REQ vreq = new HISSEIYILESTIR_REQ();
            vreq.ReferansNo = req.OrderID;
            vreq.Miktar = (int)req.Qty;
            vreq.Fiyat = req.Price;
            vreq.Sure = emir.Sure;
            vreq.FiyatTipi = emir.FiyatTipi;

            string cmd = vreq.GetCmd(accDetail);
            string httpResp = "";
            try
            {
                httpResp = RequestUrl(cmd);
            }
            catch (Exception ex)
            {
                return new OrderResponse(false, "9999", ex.Message);
            }


            if (!string.IsNullOrEmpty(httpResp))
            {
                var isl_resp = new HISSEIYILESTIR_RESP(httpResp);
                if (isl_resp.Success)
                    return new OrderResponse(true, "0", "Gönderildi");

                if (isl_resp.Mesaj.Contains("[1203]"))
                    Status = ChannelStatus.LoginFailed;
                return new OrderResponse(false, "0", isl_resp.Mesaj);
            }
            return null;
        }

        public OrderResponse SendOrder(NewOrderRequest req)
        {
            req.RequestTime = DateTime.Now;
            if (LastNewOrdRequest != null
                && (LastNewOrdRequest.Symbol == req.Symbol && LastNewOrdRequest.Side == req.Side
                && LastNewOrdRequest.Price == req.Price
                && LastNewOrdRequest.Qty == req.Qty))
            {
                if (req.RequestTime.Subtract(LastNewOrdRequest.RequestTime).TotalMilliseconds < 500)
                {
                    LastNewOrdRequest = req;
                    return new OrderResponse(false, "9998", "Too many request");
                }
            }
            LastNewOrdRequest = req;

            HISSEALSAT_REQ vreq = new HISSEALSAT_REQ();
            vreq.Hisse = req.Symbol;
            vreq.Miktar = (int)req.Qty;
            vreq.Fiyat = req.Price;
            vreq.Sure = "0";
            if (req.TimeInForece == OrderTimeInForce.FILL_OR_KILL)
                vreq.Sure = "4";
            else if (req.TimeInForece == OrderTimeInForce.IMMEDIATE_OR_CANCEL)
                vreq.Sure = "3";
            else vreq.Sure = "0";

            if (req.OrdType == OrderType.LIMIT)
                vreq.FiyatTipi = "2";
            else if (req.OrdType == OrderType.MARKET)
                vreq.FiyatTipi = "1";

            if (req.Side == OrderSide.Buy)
                vreq.AlSat = "AL";
            else if (req.Side == OrderSide.Sell)
                vreq.AlSat = "SAT";

            long unixTime = ((DateTimeOffset)DateTime.Now).ToUnixTimeMilliseconds();

            string cmd = vreq.GetCmd(accDetail);
            string httpResp = "";
            try
            {
                httpResp = RequestUrl(cmd);
            }
            catch (Exception ex)
            {
                return new OrderResponse(false, "9999", ex.Message);
            }

            if (!string.IsNullOrEmpty(httpResp))
            {
                var isl_resp = new HISSEALSAT_RESP(httpResp);
                if (isl_resp.Success)
                    return new OrderResponse(true, "0", "Gönderildi");

                if (isl_resp.Mesaj.Contains("[1203]"))
                    this.Status = ChannelStatus.LoginFailed;
                return new OrderResponse(false, "0", isl_resp.Mesaj);
            }
            return null;
        }
        */
        public List<Portfolio> GetPortfolio()
        {
            var cmd = new HESAPPORTFOYG_REQ().GetCmd(accDetail);

            string httpResp = "";
            try
            {
                httpResp = RequestUrl(cmd);
            }
            catch (Exception ex)
            {
                throw new Exception(ex.Message);
            }

            if (!string.IsNullOrEmpty(httpResp))
            {
                var portf_resp = HESAPPORTFOYG_RESP.Parse(httpResp);

                if (!portf_resp.Success)
                {
                    if (portf_resp.Message.Contains("[1203]"))
                        Status = ChannelStatus.LoginFailed;

                   // throw new Exception(portf_resp.Message);
                }

                if (portf_resp.Portfoy.Count > 0)
                {
                    //OnPortfolioChanged?.Invoke(this, new PortfolioChangedEventArgs(this, portf_resp.Portfoy));
                    return portf_resp.Portfoy;
                }
            }
            return null;
        }

        public List<Trade> GetIslemDetay(Order ord)
        {
            List<Trade> islemDetay = new List<Trade>();
            string cmd = new ISLEMDETAY_REQ(ord.OrderID).GetCmd(this.accDetail);
            string data;
            try
            {
                data = this.RequestUrl(cmd);
            }
            catch (Exception ex)
            {
                throw new Exception(ex.Message);
            }
            if (!string.IsNullOrEmpty(data))
            {
                ISLEMDETAY_RESP islemdetayResp = ISLEMDETAY_RESP.Parse(data);
                if (!islemdetayResp.Success)
                    throw new Exception(islemdetayResp.Hata);
                if (islemdetayResp.Islemler.Count > 0)
                {
                    lock (this._ordersLocker)
                    {
                        foreach (HisseIslem hisseIslem in islemdetayResp.Islemler)
                            islemDetay.Add(new Trade()
                            {
                                Side = ord.Side,
                                Symbol = ord.Symbol,
                                Price = hisseIslem.Fiyat,
                                Qty = hisseIslem.Miktar,
                                MatchID = string.Format("{0}-{1}", (object)ord.OrderID, (object)hisseIslem.SatirNo),
                                OrderID = ord.OrderID,
                                TradeTime = hisseIslem.Tarih,
                                ChannelID = this.ChannelID,
                                RefNo = hisseIslem.Referans
                            });
                    }
                }
            }
            return islemDetay;
        }
        public void Login(bool force = false)
        {
            if (this.Status == ChannelStatus.WaitingOTP && !force)
                return;

            string cmd = new LOGIN_REQ().getCmd(this.accDetail);
            string data;
            try
            {
                data = this.RequestUrl(cmd);
               // Console.WriteLine($"Hisse Login Response: {data}");
            }
            catch (Exception ex)
            {
                throw new Exception(ex.Message);
            }
            
            if (string.IsNullOrEmpty(data))
                return;

            LOGIN_RESP loginResp = new LOGIN_RESP(data);
            if (loginResp.Success)
            {
                SessionID = loginResp.SID;
                accDetail.SessionID = loginResp.SID;
                OTPNo = loginResp.OTPNO;
                Status = ChannelStatus.WaitingOTP;
                AppLogger.Instance.Log("INFO", $"{AccountName} SPOT Login successful, sending OTP Login...");
                Thread.Sleep(500);
                OTPLogin(StaticOTP, SessionID);
            }
            else
            {
                this.Status = ChannelStatus.LoginFailed;
               AppLogger.Instance.Log("ERROR", $"{AccountName} Login Failed! :" + loginResp.Message);
            }
        }

        /// <summary>
        /// Dealer girişi: DEALERLOGIN yanıtındaki SID ile oturum doğrudan açılır, OTPLOGIN çağrılmaz.
        /// </summary>
        public void DealerLogin()
        {
            string cmd = new DEALERLOGIN_REQ().getCmd(this.accDetail);
            string data;
            try
            {
                data = this.RequestUrl(cmd);
            }
            catch (Exception ex)
            {
                throw new Exception(ex.Message);
            }

            if (string.IsNullOrEmpty(data))
                return;

            LOGIN_RESP loginResp = new LOGIN_RESP(data);
            if (loginResp.Success)
            {
                SessionID = loginResp.SID;
                accDetail.SessionID = loginResp.SID;
                AppLogger.Instance.Log("INFO", $"{AccountName} SPOT Dealer Login successful, setting status to LoggedOn...");
                this.Status = ChannelStatus.LoggedOn;
                Thread.Sleep(500);
                this.CallExpSure();
            }
            else
            {
                this.Status = ChannelStatus.LoginFailed;
                AppLogger.Instance.Log("ERROR", $"{AccountName} Dealer Login Failed! :" + loginResp.Message);
            }
        }

        public void OTPLogin(string otp, string sid = "")
        {
            if (this.Status != ChannelStatus.WaitingOTP)
                return;
            string cmd = new OTPLOGIN_REQ().getCmd(this.accDetail, otp, sid);
            string data;
            try
            {
                data = this.RequestUrl(cmd);
            }
            catch (Exception ex)
            {
                throw new Exception(ex.Message);
            }
            if (string.IsNullOrEmpty(data))
                return;
            OTPLOGIN_RESP otploginResp = new OTPLOGIN_RESP(data);
            if (otploginResp.Success)
            {

                AppLogger.Instance.Log("INFO", $"{AccountName} OTP Login successful, setting status to LoggedOn...");
                this.Status = ChannelStatus.LoggedOn;
                Thread.Sleep(500);
                this.CallExpSure();
            }
            else if (otploginResp.Message.Contains("[1204]"))
            {
                this.Login(true);
            }
            else
            {
                this.Status = ChannelStatus.LoginFailed;
                AppLogger.Instance.Log("WARNING", $"{AccountName} OTP Login failed: " + otploginResp.Message);
                //throw new Exception("Login Failed! :" + otploginResp.Message);
            }
        }

        public void SetSessionID(string sessionID)
        {
        }

        private void CallExpSure()
        {
            string cmd = new EXPSURE_REQ().GetCmd(this.accDetail);
            string data;
            try
            {
                data = this.RequestUrl(cmd);
            }
            catch (Exception ex)
            {
                throw new Exception(ex.Message);
            }
            if (string.IsNullOrEmpty(data) || !new EXPSURE_RESP(data).Success) ;
        }
    }
}
