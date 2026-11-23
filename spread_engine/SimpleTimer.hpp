#include <thread>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <utility>
#include <functional>

class SimpleTimer {
public:
    SimpleTimer() = default;
    ~SimpleTimer() { cancel(); }

    bool is_running() const noexcept {
        return running_.load(std::memory_order_acquire);
    }

    // Tek seferlik
    template<class Rep, class Period, class F>
    void once(std::chrono::duration<Rep,Period> delay, F&& cb) {
        cancel();
        running_.store(true, std::memory_order_release);
        stop_.store(false, std::memory_order_release);

        th_ = std::thread([this, delay, fn = std::function<void()>(std::forward<F>(cb))]() mutable {
            auto deadline = std::chrono::steady_clock::now() + delay;
            {
                std::unique_lock<std::mutex> lk(m_);
                if (cv_.wait_until(lk, deadline, [this]{ return stop_.load(std::memory_order_acquire); })) {
                    running_.store(false, std::memory_order_release);
                    return; // iptal edildi
                }
            }
            try { fn(); } catch (...) { /* logla/yut */ }
            running_.store(false, std::memory_order_release);
        });
    }

    // Periyodik
    template<class Rep, class Period, class F>
    void every(std::chrono::duration<Rep,Period> period, F&& cb) {
        cancel();
        running_.store(true, std::memory_order_release);
        stop_.store(false, std::memory_order_release);

        th_ = std::thread([this, period, fn = std::function<void()>(std::forward<F>(cb))]() mutable {
            auto next = std::chrono::steady_clock::now() + period;
            while (!stop_.load(std::memory_order_acquire)) {
                std::unique_lock<std::mutex> lk(m_);
                if (cv_.wait_until(lk, next, [this]{ return stop_.load(std::memory_order_acquire); })) break;
                lk.unlock();

                try { fn(); } catch (...) { /* logla/yut */ }
                next += period;
            }
            running_.store(false, std::memory_order_release);
        });
    }

    // Durdur
    void cancel() {
        stop_.store(true, std::memory_order_release);
        cv_.notify_all();
        if (th_.joinable()) {
            if (std::this_thread::get_id() == th_.get_id()) {
                th_.detach(); // callback içinden çağrılırsa deadlock olmasın
            } else {
                th_.join();
            }
        }
        stop_.store(false, std::memory_order_release);
        running_.store(false, std::memory_order_release);
    }

private:
    mutable std::mutex m_;
    std::condition_variable cv_;
    std::thread th_;
    std::atomic_bool running_{false};
    std::atomic_bool stop_{false};
};