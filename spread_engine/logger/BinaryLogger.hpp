#pragma once
#include <fstream>
#include <thread>
#include <atomic>
#include <chrono>
#include <vector>
#include <string>
#include "moodycamel/concurrentqueue.h"
#include "logger/LogConfig.hpp"

enum class Direction : uint8_t
{
    IN = 0,
    OUT = 1
};

struct LogEntry
{
    uint64_t timestamp_ns;
    Direction direction;
    std::vector<uint8_t> data;
};

class BinaryLogger
{
public:
    explicit BinaryLogger(const std::string &filename);
    ~BinaryLogger();

    void log(Direction dir, const uint8_t *data, size_t length);

private:
    void writerLoop();

    std::ofstream outfile_;
    std::atomic<bool> stop_{false};
    std::thread writer_thread_;
    moodycamel::ConcurrentQueue<LogEntry> queue_{1024 * 64};

    std::string getDatedFilePath(const std::string &baseName)
    {
        auto now = std::chrono::system_clock::now();
        std::time_t now_time = std::chrono::system_clock::to_time_t(now);
        std::tm *tm_now = std::localtime(&now_time);

        char dateStr[16];
        std::strftime(dateStr, sizeof(dateStr), "%Y-%m-%d", tm_now);

        return "/etc/spread_engine/logs/" + baseName + "_" + std::string(dateStr) + ".bin";
    }

    void bind_to_core(int core_id)
    {
        cpu_set_t cpuset;
        CPU_ZERO(&cpuset);
        CPU_SET(core_id, &cpuset);
        pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &cpuset);
    }
};
