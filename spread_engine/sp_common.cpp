#include <sp_common.hpp>

uint64_t hz = 0;
uint64_t ms_cycles = 0;
uint64_t us_cycles = 0;
uint8_t loggers_cpu_core_id = 0;
uint8_t gateway_cpu_core_id = 0;
std::shared_ptr<Logger> app_logger;
 