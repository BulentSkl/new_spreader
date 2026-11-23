using System.Security.Claims;
using System.Security.Cryptography;
using System.Text;

namespace SpreadGW.Web;

public static class Roles
{
    public const string Admin = "admin";
    public const string Trader = "trader";

    /// <summary>users.authority kolonu: 'admin' ise admin, diğer her durumda trader.</summary>
    public static string FromAuthority(string? authority) =>
        string.Equals(authority?.Trim(), Admin, StringComparison.OrdinalIgnoreCase) ? Admin : Trader;
}

public static class ClaimsExtensions
{
    public const string ShortCodeClaim = "short_code";

    public static long GetUserId(this ClaimsPrincipal user) =>
        long.Parse(user.FindFirstValue(ClaimTypes.NameIdentifier)
                   ?? throw new InvalidOperationException("Kullanıcı kimliği yok"));
}

/// <summary>
/// SpreadWS ile aynı şifre doğrulaması (salt:hash, HMACSHA512).
/// Mevcut kullanıcı kayıtlarıyla uyumlu kalması için anahtar değiştirilmemelidir.
/// </summary>
public static class PasswordHelper
{
    private const string EncryptionKey = "Z81cz7Iqi25n";

    public static string HashPassword(string password, string salt)
    {
        using var hmac = new HMACSHA512(Encoding.UTF8.GetBytes(EncryptionKey));
        var hash = hmac.ComputeHash(Encoding.UTF8.GetBytes(salt + password));
        return Convert.ToHexStringLower(hash);
    }

    public static bool VerifyPassword(string stored, string password)
    {
        var parts = stored.Split(':');
        if (parts.Length != 2) return false;
        var expected = Encoding.ASCII.GetBytes(parts[1].ToLowerInvariant());
        var actual = Encoding.ASCII.GetBytes(HashPassword(password, parts[0]));
        return CryptographicOperations.FixedTimeEquals(expected, actual);
    }
}
