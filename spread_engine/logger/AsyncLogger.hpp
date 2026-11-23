// AsyncLogger.hpp - Optimized version
#pragma once
#define FMT_HEADER_ONLY
#include "fmt-lib/format.h"
#include <string>
#include <fstream>
#include <thread>
#include <atomic>
#include <queue>
#include <stdio.h>
#include <cstring>
#include <iostream>
#include <iomanip>
#include <sstream>
#include <ctime>
#include <mutex>
#include <condition_variable>
#include <chrono>
#include <memory>
#include <vector>
#include "moodycamel/concurrentqueue.h"
#include "logger/LogConfig.hpp"

enum class LogLevel
{
    TRACE,
    DEBUG,
    INFO,
    WARN,
    ERROR,
    FATAL
};

struct LogMessage
{
    LogLevel level;
    std::string content;
    std::chrono::system_clock::time_point time;

    LogMessage(LogLevel lvl, std::string msg)
        : level(lvl), content(std::move(msg)), time(std::chrono::system_clock::now()) {}
};

class AsyncLogger
{
public:
    AsyncLogger(const std::string &baseName, bool console, LogLevel level)
        : consoleOutput(console), minimumLevel(level)
    {
        logFilePath = getDatedFilePath(baseName);
        logFile.open(logFilePath, std::ios::app);
        
        // Pre-allocate batch buffer
        batch_buffer_.reserve(BATCH_SIZE);
        
         loggerThread = std::thread(&AsyncLogger::processLogs, this);
    }

    ~AsyncLogger();

    void log(LogLevel level, const std::string &message);
    void setLogLevel(LogLevel level);
    void setConsoleOutput(bool enable);

private:
    static constexpr size_t BATCH_SIZE = 32;
    static constexpr auto BATCH_TIMEOUT = std::chrono::milliseconds(10);
    
    void processLogs();
    void writeLogToFile(const LogMessage &msg);
 
 

    std::string getDatedFilePath(const std::string &baseName)
    {
        auto now = std::chrono::system_clock::now();
        std::time_t now_time = std::chrono::system_clock::to_time_t(now);
        std::tm *tm_now = std::localtime(&now_time);

        char dateStr[16];
        std::strftime(dateStr, sizeof(dateStr), "%Y-%m-%d", tm_now);

        return "/etc/spread_engine/logs/" + baseName + "_" + std::string(dateStr) + ".log";
    }

    void bind_to_core(int core_id)
    {
        cpu_set_t cpuset;
        CPU_ZERO(&cpuset);
        CPU_SET(core_id, &cpuset);
        pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &cpuset);
    }
    
    std::string formatLogMessage(const LogMessage &msg);

    moodycamel::ConcurrentQueue<LogMessage> messageQueue;
    std::ofstream logFile;
    std::thread loggerThread;
    std::atomic<bool> running{true};
    std::mutex fileMutex;
    
    // CV optimization
    std::condition_variable cv_;
    std::mutex cv_mutex_;
    
    // Batch processing
    std::vector<LogMessage> batch_buffer_;

    std::string logFilePath;
    bool consoleOutput;
    LogLevel minimumLevel;
};