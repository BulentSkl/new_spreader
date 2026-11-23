#pragma once
#define PERF_MEASURE
// Lightweight per-callsite cycle counter.
// Activate with -DPERF_MEASURE at compile time; zero overhead otherwise.
//
// Usage:
//   auto book = MEASURE("task.lock", orderBook_.lock());
//   SCOPED_TIMER("task.run.body");  // measures until end of scope

#ifdef PERF_MEASURE
#include <x86intrin.h>
#include <atomic>
#include <cstdint>
#include <climits>
#include <cstdio>
#include <unistd.h>

namespace perf {

struct Stats {
    const char*           name;
    uint64_t              report_interval;
    std::atomic<uint64_t> count{0};
    std::atomic<uint64_t> total{0};
    std::atomic<uint64_t> max_cyc{0};
    std::atomic<uint64_t> min_cyc{UINT64_MAX};

    explicit Stats(const char* n, uint64_t interval = 10'000) noexcept
        : name(n), report_interval(interval) {}

    void record(uint64_t cycles) noexcept {
        total.fetch_add(cycles, std::memory_order_relaxed);

        uint64_t prev = max_cyc.load(std::memory_order_relaxed);
        while (cycles > prev &&
               !max_cyc.compare_exchange_weak(prev, cycles, std::memory_order_relaxed)) {}

        prev = min_cyc.load(std::memory_order_relaxed);
        while (cycles < prev &&
               !min_cyc.compare_exchange_weak(prev, cycles, std::memory_order_relaxed)) {}

        uint64_t n = count.fetch_add(1, std::memory_order_relaxed) + 1;
        if (n % report_interval == 0) {
            // Rapor satiri tek bir write() ile gidiyor. Eskiden std::cerr'e
            // zincirlenmis << kullaniliyordu: her << ayri bir unbuffered yazim,
            // toplamda on binlerce cycle. Bu maliyet olculen bolgenin *disinda*
            // gorunuyor ama ic ice probe'larda disaridaki probe'un icine
            // dusuyordu, yani olcumleri kirletiyordu.
            char buf[192];
            int len = std::snprintf(buf, sizeof(buf),
                                    "[PERF] %s  n=%lu  avg=%lu cyc  min=%lu cyc  max=%lu cyc\n",
                                    name,
                                    static_cast<unsigned long>(n),
                                    static_cast<unsigned long>(total.load(std::memory_order_relaxed) / n),
                                    static_cast<unsigned long>(min_cyc.load(std::memory_order_relaxed)),
                                    static_cast<unsigned long>(max_cyc.load(std::memory_order_relaxed)));
            if (len > 0)
                (void)::write(2, buf, static_cast<size_t>(len));
        }
    }
};

struct ScopedTimer {
    Stats&   stats;
    uint64_t t0;
    explicit ScopedTimer(Stats& s) noexcept : stats(s), t0(__rdtsc()) {}
    ~ScopedTimer() noexcept { stats.record(__rdtsc() - t0); }
    ScopedTimer(const ScopedTimer&)            = delete;
    ScopedTimer& operator=(const ScopedTimer&) = delete;
};

} // namespace perf

// Bir ifadeyi ölçer ve değerini döndürür.
// Her call-site'da ayrı bir static Stats tutar.
//   auto book = MEASURE("task.lock", orderBook_.lock());
#define MEASURE(name, expr)                                    \
    ([&]() -> decltype(auto) {                                 \
        static ::perf::Stats    _pm_stats_(name);              \
        ::perf::ScopedTimer     _pm_timer_(_pm_stats_);        \
        return (expr);                                         \
    }())

// Scope sonuna kadar ölçer (void bloklar için).
//   { SCOPED_TIMER("task.run"); doSomething(); }
#define SCOPED_TIMER(name)                                     \
    static ::perf::Stats    _pm_stats_(name);                  \
    ::perf::ScopedTimer     _pm_timer_(_pm_stats_)

// Rapor aralığını özelleştirmek için:
//   MEASURE_N("hot.path", expr, 100'000)
#define MEASURE_N(name, expr, interval)                        \
    ([&]() -> decltype(auto) {                                 \
        static ::perf::Stats    _pm_stats_(name, interval);    \
        ::perf::ScopedTimer     _pm_timer_(_pm_stats_);        \
        return (expr);                                         \
    }())

#define SCOPED_TIMER_N(name, interval)                         \
    static ::perf::Stats    _pm_stats_(name, interval);        \
    ::perf::ScopedTimer     _pm_timer_(_pm_stats_)

// Dışarıdan cycle farkı verilir, istatistik biriktirilir.
//   uint64_t t0 = __rdtsc();
//   // ... ölçülecek kod ...
//   RECORD_CYCLES("my.op", __rdtsc() - t0, 50'000);
#define RECORD_CYCLES(name, cycles, interval)                  \
    do {                                                       \
        static ::perf::Stats _pm_stats_(name, interval);       \
        _pm_stats_.record(cycles);                             \
    } while (false)

#else // --------------------------------------------------------

#define MEASURE(name, expr)                        (expr)
#define SCOPED_TIMER(name)                         do {} while (false)
#define MEASURE_N(name, expr, interval)            (expr)
#define SCOPED_TIMER_N(name, interval)             do {} while (false)
#define RECORD_CYCLES(name, cycles, interval)      do {} while (false)

#endif // PERF_MEASURE
