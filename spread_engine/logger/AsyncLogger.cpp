// AsyncLogger.cpp - Simplified without batch processing
#include <logger/AsyncLogger.hpp>
#include <sstream>
#include <iomanip>
#include <chrono>
#include <filesystem>
#include <thread_util.hpp>
#include "sp_common.hpp"

AsyncLogger::~AsyncLogger()
{
    running = false;
    cv_.notify_all(); // Wake up the logger thread
    
    if (loggerThread.joinable())
    {
        loggerThread.join();
    }
    if (logFile.is_open())
    {
        logFile.close();
    }
}

void AsyncLogger::log(LogLevel level, const std::string &message)
{
#ifdef SPREAD_LOGGING_DISABLED
    (void)level; (void)message;
    return;
#else
    if (level >= minimumLevel) {
        LogMessage msg(level, message);
        if (messageQueue.enqueue(std::move(msg))) {
            cv_.notify_one();
        }
    }
#endif
}

void AsyncLogger::processLogs()
{ 
    bind_to_core(loggers_cpu_core_id);
    
    auto last_flush = std::chrono::steady_clock::now();
    
    while (running.load(std::memory_order_relaxed) || messageQueue.size_approx() > 0)
    {
        LogMessage msg(LogLevel::INFO, "");
        bool got_message = false;
        
        // Try to get a message without waiting
        if (messageQueue.try_dequeue(msg)) {
            got_message = true;
            writeLogToFile(msg);
        }
        
        // If no message, wait with timeout
        if (!got_message && running.load()) {
            std::unique_lock<std::mutex> lock(cv_mutex_);
            cv_.wait_for(lock, std::chrono::milliseconds(100), [this] { 
                return !running.load() || messageQueue.size_approx() > 0; 
            });
        }
        
        // Periodic flush for crash safety (every 1 second)
        auto now = std::chrono::steady_clock::now();
        if (now - last_flush > std::chrono::seconds(1)) {
            std::lock_guard<std::mutex> lock(fileMutex);
            if (logFile.is_open()) {
                logFile.flush();
            }
            last_flush = now;
        }
    }
    
    // Process any remaining messages on shutdown
    LogMessage msg(LogLevel::INFO, "");
    while (messageQueue.try_dequeue(msg)) {
        writeLogToFile(msg);
    }
    
    // Final flush
    std::lock_guard<std::mutex> lock(fileMutex);
    if (logFile.is_open()) {
        logFile.flush();
    }
}

std::string AsyncLogger::formatLogMessage(const LogMessage &msg)
{
    // Optimize string formatting
    thread_local std::ostringstream oss;
    oss.str("");
    oss.clear();
    
    // Log level to string
    const char* levelStr;
    switch (msg.level) {
        case LogLevel::TRACE: levelStr = "TRACE"; break;
        case LogLevel::DEBUG: levelStr = "DEBUG"; break;
        case LogLevel::INFO:  levelStr = "INFO";  break;
        case LogLevel::WARN:  levelStr = "WARN";  break;
        case LogLevel::ERROR: levelStr = "ERROR"; break;
        case LogLevel::FATAL: levelStr = "FATAL"; break;
        default:              levelStr = "UNKNOWN"; break;
    }
    
    auto time_t_now = std::chrono::system_clock::to_time_t(msg.time);
    
    // Calculate milliseconds and microseconds
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                  msg.time.time_since_epoch()) % 1000;
    auto us = std::chrono::duration_cast<std::chrono::microseconds>(
                  msg.time.time_since_epoch()) % 1000000;
    auto us_part = us.count() % 1000;
    
    oss << std::put_time(std::localtime(&time_t_now), "%H:%M:%S");
    oss << '.' << std::setfill('0') << std::setw(3) << ms.count();
    oss << '.' << std::setfill('0') << std::setw(3) << us_part;
    oss << " [" << levelStr << "] " << msg.content;
    
    return oss.str();
}

void AsyncLogger::writeLogToFile(const LogMessage &msg)
{
    if (msg.level < minimumLevel) return;
    
    std::string formatted = formatLogMessage(msg);
    
    std::lock_guard<std::mutex> lock(fileMutex);
    
    if (logFile.is_open()) {
        logFile << formatted << '\n';
        // Don't flush after every write - let periodic flush handle it
    } else {
        std::cout << "Log file is not open" << std::endl;
    }
    
    if (consoleOutput || msg.level >= LogLevel::ERROR) {
        std::cout << formatted << std::endl;
    }
}

void AsyncLogger::setLogLevel(LogLevel level)
{
    minimumLevel = level;
}

void AsyncLogger::setConsoleOutput(bool enable)
{
    consoleOutput = enable;
}