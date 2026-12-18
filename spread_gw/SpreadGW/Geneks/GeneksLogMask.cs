using System.Text.RegularExpressions;

namespace SpreadGW.Geneks
{
    /// <summary>Geneks istek loglarında gizli alanları maskeler (gönderilen istek değişmez).</summary>
    public static partial class GeneksLogMask
    {
        private const string Mask = "*****";

        // parameter3: şifre (açık/MD5/SHA-256), parameter39: SMS şifresi, p1: vendor şifresi
        [GeneratedRegex(@"(^|&)(parameter3|parameter39|p1)=[^&]*")]
        private static partial Regex SecretParams();

        // OTPLOGIN'de parameter4 OTP kodudur (diğer komutlarda hisse kodu, maskelenmez)
        [GeneratedRegex(@"(^|&)(parameter4)=[^&]*")]
        private static partial Regex OtpParam();

        public static string Apply(string query)
        {
            if (string.IsNullOrEmpty(query)) return query;
            string masked = SecretParams().Replace(query, m => $"{m.Groups[1].Value}{m.Groups[2].Value}={Mask}");
            if (query.StartsWith("komut=OTPLOGIN&", StringComparison.Ordinal))
                masked = OtpParam().Replace(masked, m => $"{m.Groups[1].Value}{m.Groups[2].Value}={Mask}");
            return masked;
        }
    }
}
