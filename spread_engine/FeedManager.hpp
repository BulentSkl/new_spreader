// FeedManager.hpp
#pragma once

#include <vector>
#include <memory>
#include <thread>
#include <atomic>
#include "rigtorp/SPSCQueue.h"

class Partition;

struct FeedMessage {
    uint16_t port;
    std::vector<uint8_t> data;
    
    FeedMessage() = default;
    FeedMessage(uint16_t p, const uint8_t* payload, size_t len) 
        : port(p), data(payload, payload + len) {}
};

// Port mapping yapısı
struct PortMapping {
    uint16_t port;
    int queue_id;
    Partition* partition;
    
    PortMapping(uint16_t p, int qid, Partition* part = nullptr)
        : port(p), queue_id(qid), partition(part) {}
};

// Queue yapısı
struct FeedQueue {
    int queue_id;
    int cpu_core_id;
    rigtorp::SPSCQueue<FeedMessage> queue;
    std::thread worker_thread;
    std::atomic<bool> running{false};
    std::vector<Partition*> partitions;
    
    FeedQueue(int qid, int core, size_t capacity) 
        : queue_id(qid), cpu_core_id(core), queue(capacity) {}
};

class FeedManager {
public:
    static FeedManager& getInstance() {
        static FeedManager instance;
        return instance;
    }

    bool initFromConfig(const std::string& config_file);
    void start();
    void stop();
    
    void enqueue(uint16_t port, const uint8_t* data, size_t len);
    void registerPartition(uint16_t port, Partition* partition);
    
private:
    FeedManager() = default;
    ~FeedManager() { stop(); }
    
    FeedManager(const FeedManager&) = delete;
    FeedManager& operator=(const FeedManager&) = delete;
    
    void worker_thread_func(FeedQueue* queue);
    
    std::vector<std::unique_ptr<FeedQueue>> queues_;
    std::vector<PortMapping> port_mappings_;  
};