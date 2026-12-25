using Google.Apis.Auth.OAuth2;
using System.Net.Http.Headers;
using System.Text;
using System.Text.Json;

public static class MobileNotificationService
{
    public static async Task<string> GetAccessTokenAsync()
    {
        GoogleCredential credential;

        using (var stream = new FileStream("service-account.json", FileMode.Open, FileAccess.Read))
        {
            credential = GoogleCredential.FromStream(stream)
                .CreateScoped("https://www.googleapis.com/auth/firebase.messaging");
        }

        return await credential.UnderlyingCredential
            .GetAccessTokenForRequestAsync();
    }

    public static async Task SendPushAsyncWithToken(string fcmToken, string message, string title)
    {
        var accessToken = await GetAccessTokenAsync();

        var payload = new
        {
            message = new
            {
                token = fcmToken,
                notification = new
                {
                    title = title,
                    body = message
                }
            }
        };

        var json = JsonSerializer.Serialize(payload);

        using var client = new HttpClient();
        client.DefaultRequestHeaders.Authorization =
            new AuthenticationHeaderValue("Bearer", accessToken);

        var response = await client.PostAsync(
            "https://fcm.googleapis.com/v1/projects/spread-mobile/messages:send",
            new StringContent(json, Encoding.UTF8, "application/json")
        );

        var result = await response.Content.ReadAsStringAsync();

        if (!response.IsSuccessStatusCode)
            throw new Exception(result);
    }


    public static async Task SendPushAsyncWithTopic(string topic, string message, string title)
    {
        var accessToken = await GetAccessTokenAsync();

        var payload = new
        {
            message = new
            {
                topic = topic,
                notification = new
                {
                    title = title,
                    body = message
                }
            }
        };

        var json = JsonSerializer.Serialize(payload);

        using var client = new HttpClient();
        client.DefaultRequestHeaders.Authorization =
            new AuthenticationHeaderValue("Bearer", accessToken);

        var response = await client.PostAsync(
            "https://fcm.googleapis.com/v1/projects/spread-mobile/messages:send",
            new StringContent(json, Encoding.UTF8, "application/json")
        );

        var result = await response.Content.ReadAsStringAsync();

        if (!response.IsSuccessStatusCode)
            throw new Exception(result);
    }

}