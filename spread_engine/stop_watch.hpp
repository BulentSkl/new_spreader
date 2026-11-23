#include <iostream>
#include <chrono>
#include <thread>

class Stopwatch {
private:
    std::chrono::time_point<std::chrono::high_resolution_clock> m_startTime;
    std::chrono::time_point<std::chrono::high_resolution_clock> m_endTime;
    bool m_isRunning;
    std::chrono::nanoseconds m_elapsedTime;

public:
    Stopwatch() : m_isRunning(false), m_elapsedTime(std::chrono::nanoseconds::zero()) {}

    void Start() {
        if (!m_isRunning) {
            m_startTime = std::chrono::high_resolution_clock::now();
            m_isRunning = true;
        }
    }

    void Stop() {
        if (m_isRunning) {
            m_endTime = std::chrono::high_resolution_clock::now();
            m_elapsedTime += m_endTime - m_startTime;
            m_isRunning = false;
        }
    }

    void Reset() {
        m_isRunning = false;
        m_elapsedTime = std::chrono::nanoseconds::zero();
    }

    void Restart() {
        Reset();
        Start();
    }

    bool IsRunning() const {
        return m_isRunning;
    }

    long long ElapsedNanoseconds() const {
        if (m_isRunning) {
            auto currentTime = std::chrono::high_resolution_clock::now();
            return (m_elapsedTime + (currentTime - m_startTime)).count();
        }
        return m_elapsedTime.count();
    }

    long long ElapsedMicroseconds() const {
        return std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::nanoseconds(ElapsedNanoseconds())
        ).count();
    }

    long long ElapsedMilliseconds() const {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::nanoseconds(ElapsedNanoseconds())
        ).count();
    }

    double ElapsedSeconds() const {
        return ElapsedNanoseconds() / 1e9;
    }
};