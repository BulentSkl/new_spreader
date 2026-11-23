#pragma once
#include <string>
#include <atomic>
#include <ctime>
#include <algorithm>
#include <cstring>
#include <stdexcept>

static std::atomic<int> order_id_counter{0};
const std::time_t MY_EPOCH = 1735689600; // 2025-01-01 00:00:00 UTC
const char BASE36_CHARS[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";

struct OrderTokenInfo
{
    char JobType;          // 'R' ya da 'S' yada  'B'
    char Market;           // 'S' ya da 'V'
    int64_t TicketID;      // 0–9999999 (normal) veya -1 (manual)
    uint32_t OrderNo;      // 0–9999 (normal order için)
    bool IsManual;         // Manuel order mı?
    int64_t PairID;        // Pair ID (manuel order için)
    std::string TokenPart; // 7 haneli Base36 token (manuel için)
};

inline std::string generate_base36_token()
{
    auto now = std::time(nullptr);
    auto minutes = static_cast<uint64_t>((now - MY_EPOCH) / 60);

    uint64_t counter = order_id_counter.fetch_add(1) % 1000;
    uint64_t value = minutes * 1000 + counter;

    std::string token;
    while (value > 0 && token.size() < 7)
    {
        token.push_back(BASE36_CHARS[value % 36]);
        value /= 36;
    }

    while (token.size() < 7)
        token.push_back('0');

    std::reverse(token.begin(), token.end());
    return token;
}
class OrderTokenManager
{
private:
    // value'yu width haneli, sifir dolgulu decimal olarak dest'e yazar.
    static void write_dec(char *dest, int width, uint64_t value)
    {
        for (int i = width - 1; i >= 0; --i)
        {
            dest[i] = static_cast<char>('0' + value % 10);
            value /= 10;
        }
    }

    // value'yu width haneli, sifir dolgulu kucuk harf hex olarak dest'e yazar
    // (std::hex varsayilani ile ayni).
    static void write_hex(char *dest, int width, uint64_t value)
    {
        static constexpr char kHex[] = "0123456789abcdef";
        for (int i = width - 1; i >= 0; --i)
        {
            dest[i] = kHex[value & 0xF];
            value >>= 4;
        }
    }

public:
    // Format (normal): "BW" + market(1) + ticket_id(7, sifir dolgulu) + order_no(4, sifir dolgulu decimal)
    // Format (manuel):  "M" + market(1) + pair_id(5, sifir dolgulu) + base36 token(7)
    // Her ikisi de 14 karakter. Eskiden std::ostringstream kullaniliyordu;
    // olculdu: emir basina ~4300 cycle. Elle basmak bunu ~100 cycle'a indiriyor.
    static std::string GenerateToken(char market, int64_t ticket_id, uint32_t order_no,
                                     bool isManual = false, int64_t pairid = 0)
    {
        char buf[14];

        if (isManual)
        {
            buf[0] = 'M';
            buf[1] = market;
            write_dec(buf + 2, 5, static_cast<uint64_t>(pairid % 100000));

            std::string token_part = generate_base36_token(); // her zaman 7 karakter
            std::memcpy(buf + 7, token_part.data(), 7);
        }
        else
        {
            buf[0] = 'B';
            buf[1] = 'W';
            buf[2] = market;
            write_dec(buf + 3, 7, static_cast<uint64_t>(ticket_id) % 10000000ULL);
            write_dec(buf + 10, 4, order_no % 10000);
        }

        return std::string(buf, 14);
    }

    // Format: jobtype(1) + "W" + direction(1) + bot_id(7, sifir dolgulu) + order_no(4, sifir dolgulu HEX)
    static std::string GenerateBotToken(char jobtype, char direction, long bot_id, uint32_t order_no)
    {
        char buf[14];
        buf[0] = jobtype;
        buf[1] = 'W';
        buf[2] = direction;
        write_dec(buf + 3, 7, static_cast<uint64_t>(bot_id) % 10000000ULL);
        write_hex(buf + 10, 4, order_no & 0xFFFF);
        return std::string(buf, 14);
    }

    static OrderTokenInfo ParseToken(const std::string &token)
    {
        if (token.size() < 14)
        {
            throw std::invalid_argument("Invalid token format - too short");
        }

        if (token[0] == 'M')
        {
            if (token.size() != 14)
            {
                throw std::invalid_argument("Invalid manual token format - should be 14 characters");
            }

            char market = token[1];
            int64_t pair_id = parse_dec(token.data() + 2, 5);
            std::string token_part(token.data() + 7, 7);

            return OrderTokenInfo{'M', market, -1, 0, true, pair_id, token_part};
        }
        else if (token.size() == 14 && token[1] == 'W')
        {
            char job_type = token[0]; // 'R', 'S', or 'B'
            char market = token[2];
            int64_t ticket_id = parse_dec(token.data() + 3, 7);
            uint32_t order_no = static_cast<uint32_t>(parse_hex(token.data() + 10, 4));

            return OrderTokenInfo{job_type, market, ticket_id, order_no, false, 0, ""};
        }
        else
        {
            throw std::invalid_argument("Invalid token format - should start with 'BW' or 'M'");
        }
    }

private:
    static uint64_t parse_dec(const char *src, int width)
    {
        uint64_t v = 0;
        for (int i = 0; i < width; ++i)
            v = v * 10 + static_cast<uint64_t>(src[i] - '0');
        return v;
    }

    static uint64_t parse_hex(const char *src, int width)
    {
        uint64_t v = 0;
        for (int i = 0; i < width; ++i)
        {
            char c = src[i];
            uint64_t d = (c >= '0' && c <= '9')   ? static_cast<uint64_t>(c - '0')
                         : (c >= 'a' && c <= 'f') ? static_cast<uint64_t>(c - 'a' + 10)
                         : (c >= 'A' && c <= 'F') ? static_cast<uint64_t>(c - 'A' + 10)
                                                  : 0;
            v = v * 16 + d;
        }
        return v;
    }

};
