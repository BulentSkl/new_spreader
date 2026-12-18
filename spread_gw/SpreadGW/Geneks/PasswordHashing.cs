using System.Security.Cryptography;
using System.Text;

namespace SpreadGW.Geneks
{
    /// <summary>
    /// Geneks isteklerinde şifrenin gönderim biçimi (config: hashing_type).
    /// Tüm komutlar (LOGIN, DEALERLOGIN, OTPLOGIN, emir, rapor...) aynı değeri kullanır.
    /// </summary>
    public static class PasswordHashing
    {
        public const int ClearText = 0;
        public const int MD5 = 1;
        public const int SHA256 = 2;

        /// <summary>Config'de belirtilmemişse: önceki davranış (SHA-256).</summary>
        public const int Default = SHA256;

        public static string Encode(string password, int hashingType)
        {
            password ??= "";
            return hashingType switch
            {
                // Açık şifre form gövdesine/URL'ye ham eklendiği için &, +, = gibi karakterler kodlanır
                ClearText => Uri.EscapeDataString(password),
                MD5 => Hex(System.Security.Cryptography.MD5.HashData(Encoding.UTF8.GetBytes(password))),
                SHA256 => Hex(System.Security.Cryptography.SHA256.HashData(Encoding.UTF8.GetBytes(password))),
                _ => throw new ArgumentOutOfRangeException(nameof(hashingType), hashingType, "hashing_type 0 (açık), 1 (MD5) veya 2 (SHA-256) olmalı"),
            };
        }

        private static string Hex(byte[] bytes) => Convert.ToHexString(bytes).ToLowerInvariant();
    }
}
