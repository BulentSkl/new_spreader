
using Newtonsoft.Json;
using System.Diagnostics;
using System.Net;
using System.Net.Http.Headers;
using System.Net.Security;
using System.Security.Cryptography.X509Certificates;
using System.Text;

namespace SpreadGW.WS
{
    public static class WSClient
    {
        public static string BaseURL { get; set; }

        public static string getData(string url, string args)
        {
            using (var client = new HttpClient())
            {
                client.BaseAddress = new Uri(url);
                client.Timeout = TimeSpan.FromSeconds(10);
                ServicePointManager.ServerCertificateValidationCallback =
                static delegate (object sender, X509Certificate certificate, X509Chain chain, SslPolicyErrors sslPolicyErrors)
                {
                    return true;
                };
                client.DefaultRequestHeaders.Clear();
                client.DefaultRequestHeaders.Accept.Add(new MediaTypeWithQualityHeaderValue("application/json"));

                try
                {
                    HttpResponseMessage Res = client.GetAsync(args).Result;
                    if (Res.IsSuccessStatusCode)
                    {
                        var strResponse = Res.Content.ReadAsStringAsync().Result;
                        return strResponse;
                    }
                }
                catch (Exception ex)
                {
                    Debug.Print("Error on WS Call : " + ex.Message);
                    return "";
                }

            }

            return null;
        }

        public static async Task<string> getDataAsync(string url, string args)
        {
            using (var client = new HttpClient())
            {
                client.BaseAddress = new Uri(url);
                client.Timeout = TimeSpan.FromSeconds(10);
                ServicePointManager.ServerCertificateValidationCallback =
                static delegate (object sender, X509Certificate certificate, X509Chain chain, SslPolicyErrors sslPolicyErrors)
                {
                    return true;
                };
                client.DefaultRequestHeaders.Clear();
                client.DefaultRequestHeaders.Accept.Add(new MediaTypeWithQualityHeaderValue("application/json"));

                try
                {
                    HttpResponseMessage Res = await client.GetAsync(args);
                    if (Res.IsSuccessStatusCode)
                    {
                        var strResponse = await Res.Content.ReadAsStringAsync();
                        return strResponse;
                    }
                }
                catch (Exception ex)
                {
                    Debug.Print("Error on WS Call : " + ex.Message);
                    return "";
                }

            }

            return null;
        }

        public static string postData(string url, object data)
        {
            using (var client = new HttpClient())
            {

                client.BaseAddress = new Uri(url);

                ServicePointManager.ServerCertificateValidationCallback =
                    delegate (object sender, X509Certificate certificate, X509Chain chain, SslPolicyErrors sslPolicyErrors)
                    {
                        return true;
                    };

                client.DefaultRequestHeaders.Clear();
                client.DefaultRequestHeaders.Accept.Add(new MediaTypeWithQualityHeaderValue("application/json"));

                try
                {
                    string strData = JsonConvert.SerializeObject(data);
                    var content = new StringContent(strData, Encoding.UTF8, "application/json");

                    HttpResponseMessage Res = client.PostAsync(client.BaseAddress, content).Result;
                    if (Res.IsSuccessStatusCode)
                    {
                        var strResponse = Res.Content.ReadAsStringAsync().Result;
                        return strResponse;
                    }
                }
                catch
                {
                    return "";
                }

            }

            return null;
        }

        public static async Task<string> postDataAsync(string url, object data)
        {
            using (var client = new HttpClient())
            {
                client.BaseAddress = new Uri(url);
                ServicePointManager.ServerCertificateValidationCallback =
                    delegate (object sender, X509Certificate certificate, X509Chain chain, SslPolicyErrors sslPolicyErrors)
                    {
                        return true;
                    };
                ServicePointManager.SecurityProtocol = SecurityProtocolType.Tls | SecurityProtocolType.Tls11 | SecurityProtocolType.Tls12;
                client.DefaultRequestHeaders.Clear();
                client.DefaultRequestHeaders.Accept.Add(new MediaTypeWithQualityHeaderValue("application/json"));
                try
                {
                    string strData = JsonConvert.SerializeObject(data);
                    var content = new StringContent(strData, Encoding.UTF8, "application/json");
                    HttpResponseMessage Res = await client.PostAsync(client.BaseAddress, content);
                    if (Res.IsSuccessStatusCode)
                    {
                        var strResponse = await Res.Content.ReadAsStringAsync();
                        return strResponse;
                    }
                }
                catch (Exception ex)
                {
               /*     if (ex.InnerException != null)
                        MessageBox.Show(ex.InnerException.ToString());*/
                    return "";
                }
            }
            return null;
        }
    }
}
