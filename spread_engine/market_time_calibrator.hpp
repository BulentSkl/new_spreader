#pragma once
#include <cstdint>
#include <limits>
#include <ctime>
#include <iostream>
#include <iomanip>

class ClockSynchronizer
{
public:
    void TrySync(uint32_t borsa_seconds, const timespec &local_ts)
    {
        // Borsa saatini nanosecond'a çevir
        uint64_t borsa_ns = static_cast<uint64_t>(borsa_seconds) * 1'000'000'000ULL;

        // Sistem saatini nanosecond olarak al
        uint64_t local_ns = static_cast<uint64_t>(local_ts.tv_sec) * 1'000'000'000ULL + local_ts.tv_nsec;

        int64_t delta = static_cast<int64_t>(local_ns - borsa_ns); // fark

        if (std::abs(delta) < std::abs(best_offset_ns_))
        {
            best_offset_ns_ = delta;
            std::cout << "[SYNC] Saat güncellendi → Δ = "
                      << delta << " ns (" << delta / 1000 << " µs)" << std::endl;
        }
    }

    uint64_t GetCalibratedNowNs() const
    {
        timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        uint64_t local_now_ns = static_cast<uint64_t>(ts.tv_sec) * 1'000'000'000ULL + ts.tv_nsec;
        return local_now_ns - best_offset_ns_;
    }

    void print_calibrated_time(uint64_t calibrated_ns)
    {
        time_t seconds = calibrated_ns / 1'000'000'000ULL;
        uint64_t frac_ns = calibrated_ns % 1'000'000'000ULL; // fractional part

        std::tm tm;
        localtime_r(&seconds, &tm);

        std::cout << "Calibrated Time → "
                  << std::put_time(&tm, "%H:%M:%S") << "."
                  << std::setw(5) << std::setfill('0') << (frac_ns / 1000 / 10) // 5 digit = fffff (100 µs resolution)
                  << std::endl;
    }

private:
    int64_t best_offset_ns_ = std::numeric_limits<int64_t>::max();
    
};