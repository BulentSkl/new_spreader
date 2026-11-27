
#include <string>
#include <fstream>
#include <thread>
#include <atomic>
#include <filesystem>
#include "sp_common.hpp"
#include "rigtorp/SPSCQueue.h"

// Log entry
struct AsyncLogEntry
{
    uint8_t data[2048];
    uint16_t len;
    uint16_t queue_id;
};

// Özel komutlar için
enum class LogCommand
{
    WRITE,
    ROLL,
    SHUTDOWN
};

struct AsyncLogMessage
{
    LogCommand cmd;
    AsyncLogEntry entry;
};

class AsyncMmapLogger
{
private:
    std::string base_dir;
    std::string queue_name;
    int file_counter{0};

    // Current file
    int fd{-1};
    uint8_t *mapped{nullptr};
    size_t file_size;
    size_t current_offset{0};

    rigtorp::SPSCQueue<AsyncLogMessage> msg_queue;

    // Logger thread
    std::thread logger_thread;
    std::atomic<bool> running{true};

    // Stats
    std::atomic<uint64_t> packets_written{0};
    std::atomic<uint64_t> bytes_written{0};
    std::atomic<uint64_t> packets_dropped{0};

public:
    AsyncMmapLogger(const std::string &base_dir,
                    const std::string &queue_name,
                    size_t initial_size = 256 * 1024 * 1024,
                    int cpu_core_id = -1) // < 0: pin'leme yapılmaz
        : msg_queue(16384), base_dir(base_dir), queue_name(queue_name), file_size(initial_size)
    {

        std::filesystem::create_directories(base_dir);

        // İlk dosyayı aç
        open_new_file();

        // Logger thread başlat
        logger_thread = std::thread(&AsyncMmapLogger::logger_thread_func, this);

        // Thread'i ayrı core'a pin'le (worker'lardan uzakta)
        if (cpu_core_id >= 0)
        {
            cpu_set_t cpuset;
            CPU_ZERO(&cpuset);
            CPU_SET(cpu_core_id, &cpuset);
            pthread_setaffinity_np(logger_thread.native_handle(),
                                   sizeof(cpu_set_t), &cpuset);
        }
    }

    ~AsyncMmapLogger()
    {
        // Shutdown komutu gönder
        AsyncLogMessage msg;
        msg.cmd = LogCommand::SHUTDOWN;
        msg_queue.try_push(msg);

        running = false;
        logger_thread.join();

        close_current_file();

        printf("[%s] Stats: %lu packets, %lu bytes, %lu dropped\n",
               queue_name.c_str(),
               packets_written.load(),
               bytes_written.load(),
               packets_dropped.load());
    }

    // HOT PATH - Called from worker thread
    // ~50ns (sadece memcpy + queue push)
    inline bool write(const void *data, size_t len)
    {
        AsyncLogMessage msg;
        msg.cmd = LogCommand::WRITE;
        msg.entry.len = static_cast<uint16_t>(len);
        memcpy(msg.entry.data, data, len);

        if (unlikely(!msg_queue.try_push(msg)))
        {
            // Queue full - drop packet
            packets_dropped.fetch_add(1, std::memory_order_relaxed);
            return false;
        }

        return true;
    }

    // NON-BLOCKING - Called from signal handler
    inline void request_roll()
    {
        AsyncLogMessage msg;
        msg.cmd = LogCommand::ROLL;
        msg_queue.try_push(msg);
    }

    uint64_t get_packets_dropped() const
    {
        return packets_dropped.load();
    }

private:
    void logger_thread_func()
    {
        // AsyncLogMessage msg;
        auto last_sync = std::chrono::steady_clock::now();
        AsyncLogMessage *msg_ptr;

        /*printf("[%s] Logger thread started on core %d\n",
               queue_name.c_str(), sched_getcpu());*/

        while (running)
        {
            bool got_message = false;

            // Batch processing - process up to 128 messages
            for (int i = 0; i < 128; i++)
            {

                msg_ptr = msg_queue.front();
                if (msg_ptr)
                {
                    got_message = true;

                    switch (msg_ptr->cmd)
                    {
                    case LogCommand::WRITE:
                        write_to_file(&msg_ptr->entry.len, sizeof(msg_ptr->entry.len));
                        write_to_file(msg_ptr->entry.data, msg_ptr->entry.len);

                        packets_written.fetch_add(1, std::memory_order_relaxed);
                        bytes_written.fetch_add(msg_ptr->entry.len, std::memory_order_relaxed);
                        break;

                    case LogCommand::ROLL:
                        //   printf("[%s] Rolling (in logger thread)...\n", queue_name.c_str());
                        close_current_file();
                        open_new_file();
                        // printf("[%s] Roll complete\n", queue_name.c_str());
                        break;

                    case LogCommand::SHUTDOWN:
                        running = false;
                        break;
                    }
                    msg_queue.pop();
                }
                else
                {
                    break;
                }
            }

            if (!got_message)
            {
                // Queue boş, biraz bekle
                std::this_thread::sleep_for(std::chrono::microseconds(10));

                // Periyodik sync (her 100ms)
                auto now = std::chrono::steady_clock::now();
                if (std::chrono::duration_cast<std::chrono::milliseconds>(
                        now - last_sync)
                        .count() > 100)
                {

                    if (mapped && current_offset > 0)
                    {
                        msync(mapped, current_offset, MS_ASYNC);
                    }
                    last_sync = now;
                }
            }
        }

        // Cleanup: kalan mesajları işle
      //  printf("[%s] Processing remaining messages...\n", queue_name.c_str());
        while ((msg_ptr = msg_queue.front()) != nullptr)
        {
            if (msg_ptr->cmd == LogCommand::WRITE)
            {
                write_to_file(&msg_ptr->entry.len, sizeof(msg_ptr->entry.len));
                write_to_file(msg_ptr->entry.data, msg_ptr->entry.len);
            }

            msg_queue.pop(); // ← Her iterasyonda pop!
        }

        printf("[%s] Logger thread stopped\n", queue_name.c_str());
    }

    void open_new_file()
    {
        std::string filename = base_dir + "/" + queue_name + "_MOLD_" +
                               std::to_string(file_counter++) + ".bin";

        fd = open(filename.c_str(), O_RDWR | O_CREAT | O_TRUNC, 0644);
        if (fd < 0)
        {
            throw std::runtime_error("Cannot open file: " + filename);
        }

        ftruncate(fd, file_size);

        mapped = (uint8_t *)mmap(NULL, file_size,
                                 PROT_READ | PROT_WRITE,
                                 MAP_SHARED | MAP_POPULATE,
                                 fd, 0);

        if (mapped == MAP_FAILED)
        {
            close(fd);
            throw std::runtime_error("mmap failed");
        }

        // Optimize
        madvise(mapped, file_size, MADV_SEQUENTIAL | MADV_WILLNEED);
        madvise(mapped, file_size, MADV_NOHUGEPAGE);

        current_offset = 0;

        printf("[%s] Opened: %s\n", queue_name.c_str(), filename.c_str());
    }

    void close_current_file()
    {
        if (!mapped || fd < 0)
            return;

        if (current_offset > 0)
        {
            msync(mapped, current_offset, MS_SYNC);
            ftruncate(fd, current_offset);
        }

        munmap(mapped, file_size);
        close(fd);

        /*printf("[%s] Closed file #%d (%zu bytes)\n",
               queue_name.c_str(), file_counter - 1, current_offset);
        */
        mapped = nullptr;
        fd = -1;
    }

    void write_to_file(const void *data, size_t len)
    {
        if (current_offset + len > file_size)
        {
            // Dosya dolu, yeni dosya aç
            close_current_file();
            open_new_file();
        }

        memcpy(mapped + current_offset, data, len);
        current_offset += len;
    }
};