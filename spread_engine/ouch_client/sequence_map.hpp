#pragma once

#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <cstdint>
#include <stdexcept>
#include <atomic>

class sequence_map {
public:
    explicit sequence_map(const char* path)  : filePath(path) {
        openOrCreateFile();
        mapFile();
        loadInitialValue();
    }

    ~sequence_map() {
        if (mapped) {
            msync(mapped, sizeof(uint64_t), MS_SYNC);
            munmap(mapped, sizeof(uint64_t));
        }
        if (fd >= 0)
            close(fd);
    }

    void increment() {
        ++sequence;
        *mapped = sequence.load(std::memory_order_relaxed);
        msync(mapped, sizeof(uint64_t), MS_ASYNC);
    }

    uint64_t current() const {
        return sequence.load(std::memory_order_relaxed);
    }

private:
    const char* filePath;
    int fd = -1;
    uint64_t* mapped = nullptr;
    std::atomic<uint64_t> sequence{0};

    void openOrCreateFile() {
        fd = open(filePath, O_RDWR | O_CREAT, 0644);
        if (fd < 0)
            throw std::runtime_error("Cannot open file");

        if (lseek(fd, sizeof(uint64_t) - 1, SEEK_SET) == -1)
            throw std::runtime_error("lseek failed");

        if (write(fd, "", 1) != 1)
            throw std::runtime_error("write failed");
    }

    void mapFile() {
        mapped = static_cast<uint64_t*>(mmap(nullptr, sizeof(uint64_t),
                                             PROT_READ | PROT_WRITE,
                                             MAP_SHARED, fd, 0));
        if (mapped == MAP_FAILED)
            throw std::runtime_error("mmap failed");
    }

    void loadInitialValue() {
        sequence.store(*mapped, std::memory_order_relaxed);
    }
};