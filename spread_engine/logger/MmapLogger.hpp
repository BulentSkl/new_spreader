#include <sys/mman.h>
#include <fcntl.h>
#include <string>
#include <atomic>
#include <chrono>
#include <thread>
#include "sp_common.hpp"

class ProductionMmapLogger {
private:
    int fd;
    uint8_t* mapped;
    size_t file_size;
    size_t current_offset;
    std::atomic<bool> running{true};
    std::thread sync_thread;
    
public:
    ProductionMmapLogger(const std::string& filename, 
                         size_t initial_size = 512*1024*1024) {  // 512MB
        
        fd = open(filename.c_str(), O_RDWR | O_CREAT | O_TRUNC, 0644);
        if (fd < 0) {
            throw std::runtime_error("Cannot open file");
        }
        
        // Dosyayı büyüt
        if (ftruncate(fd, initial_size) < 0) {
            close(fd);
            throw std::runtime_error("ftruncate failed");
        }
        
        // Map et (with pre-fault)
        mapped = (uint8_t*)mmap(NULL, initial_size, 
                                PROT_READ | PROT_WRITE,
                                MAP_SHARED | MAP_POPULATE,  // Pre-fault
                                fd, 0);
        
        if (mapped == MAP_FAILED) {
            close(fd);
            throw std::runtime_error("mmap failed");
        }
        
        file_size = initial_size;
        current_offset = 0;
        
        // Optimize et
        madvise(mapped, initial_size, MADV_SEQUENTIAL | MADV_WILLNEED);
        madvise(mapped, initial_size, MADV_NOHUGEPAGE);  // THP çakışmasını önle
        
        // Background sync thread
        sync_thread = std::thread([this]() {
            while (running) {
                std::this_thread::sleep_for(std::chrono::seconds(1));
                
                // Async sync (non-blocking)
                if (current_offset > 0) {
                    msync(mapped, current_offset, MS_ASYNC);
                }
            }
        });
    }
    
    // Hot path - inline
    inline void write(const void* data, size_t len) {
        // Boundary check
        if (unlikely(current_offset + len > file_size)) {
            expand(len);
        }
        
        // Fast path: memcpy (~10-50ns)
        memcpy(mapped + current_offset, data, len);
        current_offset += len;
    }
    
    void expand(size_t additional) {
        // Dosyayı 2x büyüt
        size_t new_size = file_size * 2;
        
        ftruncate(fd, new_size);
        
        // Remap
        uint8_t* new_mapped = (uint8_t*)mremap(mapped, file_size, new_size, 
                                               MREMAP_MAYMOVE);
        if (new_mapped == MAP_FAILED) {
            throw std::runtime_error("mremap failed");
        }
        
        mapped = new_mapped;
        file_size = new_size;
        
        // Yeni bölgeyi pre-fault et
        for (size_t i = file_size/2; i < file_size; i += 4096) {
            mapped[i] = 0;
        }
    }
    
    ~ProductionMmapLogger() {
        running = false;
        sync_thread.join();
        
        // Final sync
        if (current_offset > 0) {
            msync(mapped, current_offset, MS_SYNC);  // Blocking sync
        }
        
        // Kullanılan kadarını tut
        ftruncate(fd, current_offset);
        
        munmap(mapped, file_size);
        close(fd);
    }
};