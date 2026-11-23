#pragma once
#include "logger/AsyncLogger.hpp"
#include <fmt-lib/format.h>
#include "logger/LogConfig.hpp"

class Logger {
public:
    Logger(const std::string& basename,
           bool console = false,
           LogLevel level = LogLevel::INFO)
        : logger(std::make_shared<AsyncLogger>(basename, console, level)) {}

    // fmt destekli
    template <typename... Args>
    void info(fmt::format_string<Args...> fmt_str, Args&&... args) {
        logFormatted(LogLevel::INFO, fmt_str, std::forward<Args>(args)...);
    }

    template <typename... Args>
    void warn(fmt::format_string<Args...> fmt_str, Args&&... args) {
        logFormatted(LogLevel::WARN, fmt_str, std::forward<Args>(args)...);
    }

    template <typename... Args>
    void error(fmt::format_string<Args...> fmt_str, Args&&... args) {
        logFormatted(LogLevel::ERROR, fmt_str, std::forward<Args>(args)...);
    }

    // raw string
    void info(const std::string& message) {
#ifndef SPREAD_LOGGING_DISABLED
        logger->log(LogLevel::INFO, message);
#else
        (void)message;
#endif
    }

    void warn(const std::string& message) {
#ifndef SPREAD_LOGGING_DISABLED
        logger->log(LogLevel::WARN, message);
#else
        (void)message;
#endif
    }

    void error(const std::string& message) {
#ifndef SPREAD_LOGGING_DISABLED
        logger->log(LogLevel::ERROR, message);
#else
        (void)message;
#endif
    }

    void setConsoleOutput(bool enable) {
        logger->setConsoleOutput(enable);
    }

    void setLogLevel(LogLevel level) {
        logger->setLogLevel(level);
    }

private:
    std::shared_ptr<AsyncLogger> logger;

    template <typename... Args>
    void logFormatted(LogLevel level, fmt::format_string<Args...> fmt_str, Args&&... args) {
#ifndef SPREAD_LOGGING_DISABLED
        std::string formatted = fmt::format(fmt_str, std::forward<Args>(args)...);
        logger->log(level, formatted);
#else
        // fmt::format'a hic girmiyoruz: string allocation ve kopyalama da yok.
        (void)level;
        (void)fmt_str;
        (void)sizeof...(args);
#endif
    }
};
