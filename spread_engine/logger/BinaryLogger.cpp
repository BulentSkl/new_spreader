#include "BinaryLogger.hpp"
#include <iostream>
#include "sp_common.hpp"

BinaryLogger::BinaryLogger(const std::string &base_name)
{
    // outfile_.open(filename, std::ios::binary | std::ios::out);
    auto logFilePath = getDatedFilePath(base_name);
    outfile_.open(logFilePath, std::ios::binary | std::ios::out | std::ios::app);

    writer_thread_ = std::thread(&BinaryLogger::writerLoop, this);
}

BinaryLogger::~BinaryLogger()
{
    stop_ = true;
    writer_thread_.join();
    outfile_.close();
}

void BinaryLogger::log(Direction dir, const uint8_t *data, size_t length)
{
#ifdef SPREAD_LOGGING_DISABLED
    (void)dir; (void)data; (void)length;
    return;
#else
    uint64_t timestamp_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                                std::chrono::high_resolution_clock::now().time_since_epoch())
                                .count();

    LogEntry entry;
    entry.timestamp_ns = timestamp_ns;
    entry.direction = dir;
    entry.data.assign(data, data + length);

    queue_.try_enqueue(std::move(entry));
#endif
}

void BinaryLogger::writerLoop()
{
    bind_to_core(loggers_cpu_core_id);
    while (!stop_)
    {
        LogEntry entry;
        while (queue_.try_dequeue(entry))
        {
            uint8_t dir_byte = static_cast<uint8_t>(entry.direction);
            uint32_t len = static_cast<uint32_t>(entry.data.size());

            outfile_.write(reinterpret_cast<char *>(&entry.timestamp_ns), sizeof(entry.timestamp_ns));
            outfile_.write(reinterpret_cast<char *>(&dir_byte), sizeof(dir_byte));
            outfile_.write(reinterpret_cast<char *>(&len), sizeof(len));
            outfile_.write(reinterpret_cast<const char *>(entry.data.data()), len);
            outfile_.flush();            
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    // kalanları boşalt
    LogEntry entry;
    while (queue_.try_dequeue(entry))
    {
        uint8_t dir_byte = static_cast<uint8_t>(entry.direction);
        uint32_t len = static_cast<uint32_t>(entry.data.size());

        outfile_.write(reinterpret_cast<char *>(&entry.timestamp_ns), sizeof(entry.timestamp_ns));
        outfile_.write(reinterpret_cast<char *>(&dir_byte), sizeof(dir_byte));
        outfile_.write(reinterpret_cast<char *>(&len), sizeof(len));
        outfile_.write(reinterpret_cast<const char *>(entry.data.data()), len);
        outfile_.flush();
    }
}
