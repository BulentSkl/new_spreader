#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <ctime>

// Endeks arbitrajı hesapları (vadeli short + hisse sepeti long). Bot ve hesaplayıcı aynı formülleri kullanır.
//
//   1 vadeli kontrat = multiplier (10) × spot endeks (TL)
//   Endeks = Σ(fiyat × pay adedi) / divisor
//   ⇒ C kontratın karşılığı i hissesinden: q_i(C) = pay_i × multiplier × C / divisor   (fiyattan bağımsız)
namespace idxarb
{

// C kontrata karşılık gelen hisse adedi (en yakın tam sayıya yuvarlanır)
inline int64_t BasketQty(int64_t shares, int64_t contracts, double multiplier, double divisor)
{
    if (divisor <= 0 || shares <= 0 || contracts <= 0)
        return 0;
    return static_cast<int64_t>(std::llround(static_cast<double>(shares) * multiplier * static_cast<double>(contracts) / divisor));
}

// Açılış partisi: elde 'held' adet varken açık kontrat 'open_contracts'tan 'open_contracts + batch'e çıkıyor.
// Hedef, kümülatif yuvarlamanın farkı: partiler toplandığında tek seferde açılmış gibi aynı adede ulaşılır.
inline int64_t OpenTarget(int64_t held, int64_t shares, int64_t open_contracts, int64_t batch, double multiplier, double divisor)
{
    return held + BasketQty(shares, open_contracts + batch, multiplier, divisor) - BasketQty(shares, open_contracts, multiplier, divisor);
}

// Kapanış partisi: açık kontrat 'open_contracts'tan 'remaining'e iniyor; eldeki hisse aynı oranda azalır.
// remaining = 0 ise hepsi satılır; sonuç hiçbir zaman 'held'i aşmaz ve negatif olmaz.
inline int64_t CloseTarget(int64_t held, int64_t open_contracts, int64_t remaining)
{
    if (held <= 0 || remaining <= 0 || open_contracts <= 0)
        return 0;
    if (remaining >= open_contracts)
        return held;
    // round(held × remaining / open_contracts), tamsayıda
    const __int128 num = static_cast<__int128>(held) * remaining * 2 + open_contracts;
    return static_cast<int64_t>(num / (static_cast<__int128>(open_contracts) * 2));
}

// Tutar karşılığı kontrat sayısı (aşağı yuvarlanır): tutar / (endeks × multiplier)
inline int64_t ContractsForAmount(double amount_tl, double index_value, double multiplier)
{
    if (amount_tl <= 0 || index_value <= 0 || multiplier <= 0)
        return 0;
    return static_cast<int64_t>(std::floor(amount_tl / (index_value * multiplier)));
}

// YYYYMMDD → gün sayısı (1970-01-01'den); geçersizse -1
inline int64_t DaysFromYmd(uint32_t ymd)
{
    int y = static_cast<int>(ymd / 10000), m = static_cast<int>(ymd / 100 % 100), d = static_cast<int>(ymd % 100);
    if (y < 1970 || m < 1 || m > 12 || d < 1 || d > 31)
        return -1;
    // Howard Hinnant, days_from_civil
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return static_cast<int64_t>(era) * 146097 + static_cast<int64_t>(doe) - 719468;
}

// today'den (hariç) expiry'ye (dahil) kadar iş günü (Pzt–Cum; resmi tatiller hesaba katılmaz).
// Vade günü 0, bir önceki iş günü 1. Vade geçtiyse negatif; tarih geçersizse INT32_MIN.
inline int BusinessDaysUntil(uint32_t today_ymd, uint32_t expiry_ymd)
{
    const int64_t a = DaysFromYmd(today_ymd), b = DaysFromYmd(expiry_ymd);
    if (a < 0 || b < 0)
        return INT32_MIN;
    auto weekday = [](int64_t days) { return static_cast<int>((days + 3) % 7); }; // 0 = Pazartesi (1970-01-01 Perşembe)
    const int sign = b >= a ? 1 : -1;
    int64_t lo = std::min(a, b), hi = std::max(a, b), n = 0;
    for (int64_t d = lo + 1; d <= hi; ++d)
        if (weekday(d) < 5)
            ++n;
    return static_cast<int>(sign * n);
}

inline uint32_t TodayYmd()
{
    std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_r(&t, &tm);
    return static_cast<uint32_t>((tm.tm_year + 1900) * 10000 + (tm.tm_mon + 1) * 100 + tm.tm_mday);
}

} // namespace idxarb
