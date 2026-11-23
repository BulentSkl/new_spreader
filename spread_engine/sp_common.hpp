#ifndef COMMON_HPP
#define COMMON_HPP

#ifndef likely
#define likely(x) __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)
#endif

#include <stdint.h>
#include <thread>
#include "ouch_client/OuchClient.hpp"

extern uint64_t hz;

extern uint64_t ms_cycles;
extern uint64_t us_cycles;
extern uint8_t loggers_cpu_core_id;
extern uint8_t gateway_cpu_core_id;

extern std::shared_ptr<Logger> app_logger;


#endif // COMMON_HPP