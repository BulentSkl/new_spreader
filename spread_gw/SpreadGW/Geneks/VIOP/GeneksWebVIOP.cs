using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Net;
using System.Text;
using System.Threading.Tasks;

namespace SpreadGW.Geneks.VIOP
{
    public class GeneksWebVIOP
    {
        public ChannelStatus Status { get; set; }

        public string OTPNo { get; set; }


        public int ChannelID { get; set; }
        public string ChannelName { get; set; }
        public string AccountName { get; set; }
        public bool GenerateRefID { get; set; }
        public string URL { get; set; }
        public string UserName { get; set; }
        public string AccountNo { get; set; }
        public string Password { get; set; }
        public string VendorID { get; set; }
        public string VendorPass { get; set; }
        public string SessionID { get; set; }
        public string StaticOTP { get; set; }

        public SimpleLogger Logger { get; set; }

        public bool EnableLogging { get; set; }
        public AccountDetail accDetail = new AccountDetail();


        public List<Order> Orders { get; set; } = new List<Order>();
        public List<Trade> Trades { get; } = new List<Trade>();
        public List<Position> Positions { get; private set; } = new List<Position>();
        public MarginInfo Margin { get; } = new MarginInfo();
        public string SourceIP { get; internal set; }
        /// <summary>Şifre gönderim biçimi: 0 açık, 1 MD5, 2 SHA-256 (config: hashing_type).</summary>
        public int HashingType { get; set; } = PasswordHashing.Default;

        private List<VIOPEmir> _emirler = new List<VIOPEmir>();

        private object _ordersLocker = new object();
        //   private NewOrderRequest LastNewOrdRequest = null;


        public string RequestUrl(string paremeters, string method = "POST")
        {
            if (this.Logger != null)
                this.Logger.Log($"> Request :{DateTime.Now:HH:mm:ss} -- URL: {GeneksLogMask.Apply(paremeters)}");

            HttpWebRequest webRequest = WebRequest.Create(string.Format($"{URL}?{0}", paremeters)) as HttpWebRequest;
            byte[] requestData = Encoding.Default.GetBytes(paremeters);

            string resp = "";

            webRequest.Method = method;
            webRequest.ContentType = "application/x-www-form-urlencoded";
            webRequest.ContentLength = requestData.Length;

            webRequest.KeepAlive = true;
            webRequest.Timeout = 2000;
            webRequest.ReadWriteTimeout = 2000;

            Stream requestStream = webRequest.GetRequestStream();
            requestStream.Write(requestData, 0, requestData.Length);
            requestStream.Close();

            WebResponse response = webRequest.GetResponse();
            if (((HttpWebResponse)response).StatusCode != HttpStatusCode.OK)
                return "";

            Stream responseStream = response.GetResponseStream();
            StreamReader reader = new StreamReader(responseStream);
            resp = reader.ReadToEnd();

            if (this.Logger != null)
                   this.Logger.Log("< Response :" + resp);

            return resp;
        }

        public void SetSessionID(string sessionID) => this.accDetail.SessionID = sessionID;

        public void Init()
        {
            accDetail.KullaniciKodu = this.UserName;
            accDetail.HesapNo = this.AccountNo;
            accDetail.EncPassword = PasswordHashing.Encode(this.Password, HashingType);
            // accDetail.EncPassword = "d4a18ba1545e85667d49b51ef83ca1b460337a3bd2a35d4a621c3bf945bc4508";
            accDetail.VendorID = this.VendorID;
            accDetail.VendorPass = this.VendorPass;
            accDetail.ClientIP = SourceIP;
            //   Status = ChannelStatus.Unknown;
            //     HesapListesi();
            Status = ChannelStatus.LoggedOn;
        }

        private void HesapListesi()
        {
            this.Status = ChannelStatus.LoggedOn;
            string cmd = new HESAPLISTESI_REQ().GetCmd(this.accDetail);
            string str = "";
            try
            {
                /* if (this.Logger != null && this.EnableLogging)
                     this.Logger.WriteLog("** Hesap Listesi");*/
                str = this.RequestUrl(cmd);
            }
            catch (Exception ex)
            {
                /* if (this.Logger != null && this.EnableLogging)
                     this.Logger.WriteLog("< Exception :" + ex.Message);*/
                throw new Exception(ex.Message);
            }
        }
 
        public void OTPLogin(string otp)
        {
            if (this.Status != ChannelStatus.WaitingOTP)
                return;
            string cmd = new OTPLOGIN_REQ().getCmd(this.accDetail, otp);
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
                this.Status = ChannelStatus.LoggedOn;
                this.CallExpSure();
            }
            else
            {
                this.Status = ChannelStatus.LoginFailed;
                throw new Exception("Login Failed! :" + otploginResp.Message);
            }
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
            if (string.IsNullOrEmpty(data) || !new EXPSURE_RESP(data).Success)
                ;
        }

        public MarginInfo GetMargin()
        {
            VIOP_TEMINAT_REQ req = new VIOP_TEMINAT_REQ();
            string cmd = req.GetCmd(accDetail);
            string httpResp = "";
            try
            {
                httpResp = RequestUrl(cmd);
              //  Console.WriteLine($"GetMargin VIOP Response: {httpResp}");

            }
            catch (Exception ex)
            {
                throw new Exception(ex.Message);
            }

            if (!string.IsNullOrEmpty(httpResp))
            {
                var tem_resp = VIOP_TEMINAT_RESP.Parse(httpResp);
                if (!tem_resp.Success)
                    throw new Exception(tem_resp.Hata);

                Margin.Cash = tem_resp.takasbank_nakit_teminat;
                Margin.Used = tem_resp.bulunmasi_gereken_teminat;
                Margin.Available = tem_resp.kullanilabilir_bakiye;
                Margin.StockDeliveryDeposit = tem_resp.fiziki_teslimat_teminati;
                Margin.WithdrawableCash = tem_resp.t_cekilebilir_teminat;

                Margin.UpdateTime = DateTime.Now;
                //OnMarginChanged?.Invoke(this, new MarginChangedEventArgs(this, Margin));
                return Margin;

            }
            return null;
        }

        public List<Position> GetPositions()
        {
            //   return GetPositionsTest();
            List<Position> retList = new List<Position>();

            VIOP_POZ_REQ req = new VIOP_POZ_REQ();
            string cmd = req.GetCmd(accDetail);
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
                var pos_resp = VIOP_POZ_RESP.Parse(httpResp);

                if (!pos_resp.Success)
                    throw new Exception(pos_resp.Hata);

                if (pos_resp.Pozisyonlar.Count > 0)
                {   
                    bool isFirst = true;
                    foreach (var poz in pos_resp.Pozisyonlar)
                    {
                        retList.Add(new Position()
                        {
                            Symbol = poz.SozlesmeKodu,
                            NetPosition = poz.NetPozisyon,
                            Cost = poz.FifoMaliyet,
                            StartOfDayLong = poz.GunBasiUzun,
                            StartOfDayShort = poz.GunBasiKisa,
                            StartOfDayCost = poz.GunBasiFifoMaliyet,
                            StartOfList = isFirst
                        });
                        isFirst = false;
                    }
                    //  Positions.Clear();
                    // Positions = new List<Position>(retList);
                    //Positions.AddRange(retList);
                    // OnOrderListChanged?.Invoke(this, new OrderListChangedEventArgs(this));
                    //OnPosListChanged?.Invoke(this, new PosListChangedEventArgs(this, retList.ToList()));
                    return retList;
                }
            }
            return new List<Position>();
        }

        private List<Position> GetPositionsTest()
        {
            List<Position> retList = new List<Position>();
            StringBuilder httpResp = new StringBuilder();
            httpResp.AppendLine("OK");
            httpResp.AppendLine("MSG: Success");
            httpResp.AppendLine("musteri_no|sozlesme_kodu|net_pozisyonu|gunbasi_uzun_takas|gunbasi_kisa_takas|gunbasi_fifo_maliyet|fifo_maliyet");
            httpResp.AppendLine("11599|F_PETKM0622|0|||10,66|0");
            httpResp.AppendLine("11599|F_XU0300622|0|0|16|2965,6719|0");
            httpResp.AppendLine("11599|F_YKBNK0622|0||||0");

            var pos_resp = VIOP_POZ_RESP.Parse(httpResp.ToString());

            if (pos_resp.Success && pos_resp.Pozisyonlar.Count > 0)
            {

                foreach (var poz in pos_resp.Pozisyonlar)
                {
                    retList.Add(new Position()
                    {
                        Symbol = poz.SozlesmeKodu,
                        NetPosition = poz.NetPozisyon,
                        Cost = poz.FifoMaliyet,
                        StartOfDayLong = poz.GunBasiUzun,
                        StartOfDayShort = poz.GunBasiKisa,
                        StartOfDayCost = poz.GunBasiFifoMaliyet
                    });
                }
                Positions.Clear();
                Positions.AddRange(retList);
                //OnPosListChanged?.Invoke(this, new PosListChangedEventArgs(this, retList.ToList()));
            }
            return retList;
        }

        private List<Trade> GetTradesTest()
        {
            List<Trade> retList = new List<Trade>();
            StringBuilder httpResp = new StringBuilder();
            httpResp.AppendLine("OK");
            httpResp.AppendLine("MSG:Success");
            httpResp.AppendLine("musteri_no|menkul_kodu|alis_satis|emir_numarasi|miktar|fiyat|aciklama|uye|temsilci|karsi_uye|karsi_temsilci|karsi_hesap_numarasi|referans_no|tip|seans_no|tarih|saat|emir_numarasi2");
            httpResp.AppendLine("11599|F_XU0300622|SATIS|692BF2C204B1FE31|1|2991,25|||||||5353591|T|0|03/06/2022|17:44:59|");
            httpResp.AppendLine("11599|F_XU0300622|SATIS|692BF2C204B1FE31|2|2991,25|||||||5353591|T|0|03/06/2022|17:44:59|");
            httpResp.AppendLine("11599|F_YKBNK0622|ALIS|692BF2C2021FB7BE|2|4,98|||||||5349723|T|0|03/06/2022|12:43:32|");
            httpResp.AppendLine("11599|F_YKBNK0622|SATIS|692BF2C204AFF4BF|4|5|||||||5353575|T|0|03/06/2022|17:44:22|");
            httpResp.AppendLine("11599|F_XU0300622|SATIS|692BF2C204B1FE31|1|2991,25|||||||5353591|T|0|03/06/2022|17:44:59|");
            httpResp.AppendLine("11599|F_XU0300622|ALIS|692BF2C204DC98CE|20|2982,5|||||||5353789|T|0|03/06/2022|17:56:47|");
            httpResp.AppendLine("11599|F_YKBNK0622|ALIS|692BF2C201A519CA|2|5,01|||||||5348849|T|0|03/06/2022|11:22:40|");

            var ger_resp = VIOP_GER_RESP.Parse(httpResp.ToString());
            if (ger_resp.Success && ger_resp.Islemler.Count > 0)
            {
                foreach (var ger in ger_resp.Islemler)
                {
                    retList.Add(new Trade()
                    {
                        Symbol = ger.Sozlesme,
                        Price = ger.Fiyat,
                        Qty = ger.Miktar,
                        OrderID = ger.EmirNo,
                        Side = ger.AlisSatis == "ALIS" ? OrderSide.Buy : ger.AlisSatis == "SATIS" ? OrderSide.Sell : OrderSide.Unknown,
                        TradeTime = ger.Tarih
                    });
                }

                Trades.Clear();
                Trades.AddRange(retList);
                //OnTradeListChanged?.Invoke(this, new TradeListChangedEventArgs(this, retList.ToList()));
            }
            return retList;
        }

        /*  public OrderResponse CancelOrder(CancelOrderRequest req)
          {
              /*
              komut = VIOP_ISL 
              parameter1 = ***
              parameter2 = 11599
              parameter3 = *****
              parameter4 = 5174339
              parameter5 = NULL
              parameter6 = F_AS
              parameter7 = F_ASELS0422
              parameter8 = D 
              parameter9 = 27.310000
              parameter10 = 1
              parameter11 = KPY
              parameter12 = 0
              parameter13 = LMT
              parameter15 = GUN
              parameter19 = INT
              parameter20 = 1650635321669
              parameter21 = FRX
              parameter22 = NULL
              parameter18 = 
              parameter38 = 192.168.1.220:63197
              parameter39 = 
              parameter40 = 272d34049d17fe0ceaee4036ecd2ba79 
              parameter41 = 76aba7e7 - c65c - 4f53 - 8b63 - bc4e099cc328 & p0 = FRX & p1 = 190707 &
              * /
              var emir = _emirler.FirstOrDefault(e => e.record_no == req.OrderID);
              if (emir == null)
                  return new OrderResponse(false, "-1", "Emir Bulunamadı!");

              VIOP_ISL_REQ vreq = new VIOP_ISL_REQ();
              vreq.Sozlesme = emir.SozlesmeKodu;
              vreq.IslemMiktari = emir.Miktar;
              vreq.Fiyat = emir.Fiyat;
              vreq.SureTipi = emir.Sure;
              vreq.EmirNumarasi = req.OrderID;
              vreq.EmirTipi = emir.EmirTipi;
              vreq.FiyatTipi = emir.FiyatTipi;
              vreq.AlisSatis = "D";
              long unixTime = ((DateTimeOffset)DateTime.Now).ToUnixTimeMilliseconds();
              vreq.UniqueID = unixTime.ToString();
              vreq.Kanal = "FRX";
              vreq.BorsaEmirNumarasi = "NULL";
              vreq.TemsilciReferans = "INT";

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

              if (string.IsNullOrEmpty(httpResp))
                  return null;

              VIOP_ISL_RESP viopIslResp = new VIOP_ISL_RESP(httpResp);
              return viopIslResp.Success ? new OrderResponse(true, "0", "Gönderildi") : new OrderResponse(false, "0", viopIslResp.Hata);
          }*/

        public List<Order> GetOrders()
        {
            List<Order> retList = new List<Order>();

            var cmd = new VIOP_IZL_REQ().GetCmd(accDetail);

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
                var izl_resp = VIOP_IZL_RESP.Parse(httpResp);

                if (!izl_resp.Success)
                    throw new Exception(izl_resp.Hata);

                if (izl_resp.Emirler.Count > 0)
                {
                    lock (_ordersLocker)
                    {
                        _emirler.Clear();
                        _emirler.AddRange(izl_resp.Emirler);

                        foreach (var vord in izl_resp.Emirler)
                        {
                            EmirDurumKod durum = EmirDurumKodlari.GetDurumKod(int.Parse(vord.Durum));
                            retList.Add(new Order()
                            {
                                Side = GetOrderSide(vord.AlisSatis),
                                RefNo = vord.record_no,
                                Symbol = vord.SozlesmeKodu,
                                Price = vord.Fiyat,
                                Qty = vord.Miktar,
                                CumQty = vord.Miktar - vord.KalanMiktar,
                                LeavesQty = vord.KalanMiktar,
                                OrderID = vord.record_no,
                                OrderTime = ParseDateTime(vord.EmirTarihi),//DateTime.Parse(vord.EmirTarihi),
                                OrdStatus = durum.Status,
                                Description = durum.Aciklama,
                                ChannelID = ChannelID,
                                TimeInForce = GetTimeInForce(vord)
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

        private OrderTimeInForce GetTimeInForce(VIOPEmir vord)
        {
            if (vord.EmirTipi == "GIE")
                return OrderTimeInForce.FILL_OR_KILL;

            if (vord.EmirTipi == "KIE")
                return OrderTimeInForce.IMMEDIATE_OR_CANCEL;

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
            if (alisSatis == "ALIS")
                return OrderSide.Buy;
            if (alisSatis == "SATIS")
                return OrderSide.Sell;
            return OrderSide.Unknown;
        }

        public List<Trade> GetTrades()
        {
            //     return GetTradesTest();

            List<Trade> retList = new List<Trade>();

            VIOP_GER_REQ req = new VIOP_GER_REQ();
            string cmd = req.GetCmd(accDetail);
            string httpResp = "";
            try
            {
                httpResp = RequestUrl(cmd);
            }
            catch (Exception ex)
            {
                return new List<Trade>();
            }

            if (!string.IsNullOrEmpty(httpResp))
            {
                var ger_resp = VIOP_GER_RESP.Parse(httpResp);
                if (ger_resp.Success && ger_resp.Islemler.Count > 0)
                {
                    foreach (var ger in ger_resp.Islemler)
                    {
                        // Aynı emrin (EmirNo) birden çok kısmi gerçekleşmesi ayrı satır olarak geliyor;
                        // pozisyon hesaplarında tek emir olarak (miktar ağırlıklı ortalama fiyatla) kullanmak için topluyoruz.
                        Trade trade1 = retList.FirstOrDefault(_ => _.OrderID == ger.EmirNo);
                        if (trade1 == null)
                        {
                            retList.Add(new Trade()
                            {
                                Symbol = ger.Sozlesme,
                                OrderID = ger.EmirNo,
                                RefNo = ger.Referans,
                                MatchID = ger.Hash,
                                Price = ger.Fiyat,
                                Qty = ger.Miktar,
                                Side = ger.AlisSatis == "ALIS" ? OrderSide.Buy : ger.AlisSatis == "SATIS" ? OrderSide.Sell : OrderSide.Unknown,
                                TradeTime = ger.Tarih
                            });
                        }
                        else
                        {
                            decimal totalQty = trade1.Qty + ger.Miktar;
                            if (totalQty != 0)
                                trade1.Price = (trade1.Price * trade1.Qty + ger.Fiyat * ger.Miktar) / totalQty;
                            trade1.Qty = totalQty;
                            if (ger.Tarih > trade1.TradeTime)
                                trade1.TradeTime = ger.Tarih;
                        }
                    }
                    Trades.Clear();
                    Trades.AddRange(retList);
                    //OnTradeListChanged?.Invoke(this, new TradeListChangedEventArgs(this, retList));
                }
                else if (ger_resp.Success)
                {
                    //OnTradeListChanged?.Invoke(this, new TradeListChangedEventArgs(this, retList));
                }
            }
            return retList;
        }

        /*  public OrderResponse ReplaceOrder(ReplaceOrderRequest req)
          {
              var emir = _emirler.FirstOrDefault(e => e.record_no == req.OrderID);
              if (emir == null)
                  return new OrderResponse(false, "-1", "Emir Bulunamadı!");

              VIOP_ISL_REQ vreq = new VIOP_ISL_REQ();
              vreq.Sozlesme = emir.SozlesmeKodu;
              vreq.IslemMiktari = (int)req.Qty;
              vreq.Fiyat = req.Price;
              vreq.SureTipi = "GUN";
              vreq.EmirNumarasi = req.OrderID;

              if (req.TimeInForce == OrderTimeInForce.FILL_OR_KILL)
                  vreq.EmirTipi = "GIE";
              else if (req.TimeInForce == OrderTimeInForce.IMMEDIATE_OR_CANCEL)
                  vreq.EmirTipi = "KIE";
              else vreq.EmirTipi = "KPY";

              vreq.FiyatTipi = emir.FiyatTipi;

              if (emir.AlisSatis == "ALIS")
                  vreq.AlisSatis = "A";
              else if (emir.AlisSatis == "SATIS")
                  vreq.AlisSatis = "S";

              long unixTime = ((DateTimeOffset)DateTime.Now).ToUnixTimeMilliseconds();

              vreq.UniqueID = unixTime.ToString();

              vreq.Kanal = "FRX";
              vreq.BorsaEmirNumarasi = "NULL";
              vreq.TemsilciReferans = "INT";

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
                  var isl_resp = new VIOP_ISL_RESP(httpResp);
                  if (isl_resp.Success)
                      return new OrderResponse(true, "0", "Gönderildi", isl_resp.RefNo);
                  return new OrderResponse(false, "0", isl_resp.Hata);
              }
              return null;
          }*/

        /*  public OrderResponse SendOrder(NewOrderRequest req)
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

              VIOP_ISL_REQ vreq = new VIOP_ISL_REQ();
              vreq.Sozlesme = req.Symbol;
              vreq.IslemMiktari = (int)req.Qty;
              vreq.Fiyat = req.Price;
              vreq.SureTipi = "GUN";

              if (req.TimeInForece == OrderTimeInForce.FILL_OR_KILL)
                  vreq.EmirTipi = "GIE";
              else if (req.TimeInForece == OrderTimeInForce.IMMEDIATE_OR_CANCEL)
                  vreq.EmirTipi = "KIE";
              else vreq.EmirTipi = "KPY";

              if (req.OrdType == OrderType.LIMIT)
                  vreq.FiyatTipi = "LMT";
              else if (req.OrdType == OrderType.MARKET)
                  vreq.FiyatTipi = "PYS";
              if (req.Side == OrderSide.Buy)
                  vreq.AlisSatis = "A";
              else if (req.Side == OrderSide.Sell)
                  vreq.AlisSatis = "S";

              long unixTime = ((DateTimeOffset)DateTime.Now).ToUnixTimeMilliseconds();

              vreq.UniqueID = unixTime.ToString();

              vreq.Kanal = "FRX";
              vreq.BorsaEmirNumarasi = "NULL";
              vreq.TemsilciReferans = "INT";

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
                  var isl_resp = new VIOP_ISL_RESP(httpResp);
                  if (isl_resp.Success)
                      return new OrderResponse(true, "0", "Gönderildi", isl_resp.RefNo);
                  return new OrderResponse(false, "0", isl_resp.Hata);
              }
              return null;
          }
          */
        public List<Portfolio> GetPortfolio()
        {
            return null;
        }
    }
}
