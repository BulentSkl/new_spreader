#pragma once

#include <memory>
#include <string>
#include <mutex>
#include <chrono>
#include <atomic>
#include <algorithm>


// Enums
enum class MMStates {
    WaitingSpread,
    OrderSent,
    Done
};

enum class LMStates {
    New,
    WaitingSpread,
    WaitingFutLimitAccept,
    SendingFutLimit,
    WaitingFutLimitExecution,
    WaitingSpotExecution,
    WaitingReplaceResponse,
    Done
};



enum class ConsoleOutputType {
    Error,
    Info,
    Warning
};

enum class OutPacketType : uint8_t {
    OrderUpdate = 1,
    Execution = 2
};

enum class ExecutionType {
    Market,
    Limit,
    // Add other types as needed
};


// int8_t → ExecutionType
inline ExecutionType ToExecutionType(int8_t val) {
    switch (val) {
        case 0: return ExecutionType::Market;
        case 1: return ExecutionType::Limit;
        default: throw std::invalid_argument("Invalid exec_type value: " + std::to_string(val));
    }
}

// ExecutionType → int8_t
inline int8_t ToInt(ExecutionType type) {
    return static_cast<int8_t>(type);
}

// İsteğe bağlı: Enum'dan string'e
inline const char* ToString(ExecutionType type) {
    switch (type) {
        case ExecutionType::Market: return "Market";
        case ExecutionType::Limit: return "Limit";
        default: return "Unknown";
    }
}
