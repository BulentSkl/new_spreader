// FeedManager.cpp
#include "FeedManager.hpp"
#include "Partition.hpp"
#include <nlohmann/json.hpp>
#include <fstream>
#include <sched.h>
#include <pthread.h>
#include <algorithm>

using json = nlohmann::json;

bool FeedManager::initFromConfig(const std::string& config_file) {
    std::ifstream file(config_file);
    if (!file.is_open()) {
        app_logger->error("Failed to open config file: {}", config_file);
        return false;
    }
    
    json config;
    file >> config;
    
    // Feed queue'ları oluştur
    for (const auto& queue_config : config["feed_queues"]) {
        int queue_id = queue_config["queue_id"];
        int cpu_core = queue_config["cpu_core_id"];
        size_t capacity = queue_config.value("capacity", 4096);
        
        auto queue = std::make_unique<FeedQueue>(queue_id, cpu_core, capacity);
        
        std::vector<std::string> partition_names = queue_config["partitions"];
        
        app_logger->info("Created FeedQueue {}: Core={}, Capacity={}, Partitions={}", 
                        queue_id, cpu_core, capacity, partition_names.size());
        
        queues_.push_back(std::move(queue));
    }
    
    // Port mappings'i oluştur
    for (const auto& part_config : config["partitions"]) {
        std::string part_name = part_config["partitionName"];
        uint16_t port = part_config["multicastPort"];
        
        // Bu partition hangi queue'da?
        int target_queue_id = -1;
        for (const auto& queue_config : config["feed_queues"]) {
            std::vector<std::string> partition_names = queue_config["partitions"];
            if (std::find(partition_names.begin(), partition_names.end(), part_name) 
                != partition_names.end()) {
                target_queue_id = queue_config["queue_id"];
                break;
            }
        }
        
        if (target_queue_id >= 0) {
            port_mappings_.emplace_back(port, target_queue_id);
            app_logger->info("Mapped port {} ({}) to queue {}", 
                           port, part_name, target_queue_id);
        } else {
            app_logger->warn("No queue mapping found for partition {} (port {})", 
                           part_name, port);
        }
    }
    

    port_mappings_.reserve(16);  // Reserve capacity (genelde 10 civarı olacak)
    
    return true;
}

void FeedManager::registerPartition(uint16_t port, Partition* partition) {
    // Port mapping'i bul
    for (auto& mapping : port_mappings_) {
        if (mapping.port == port) {
            mapping.partition = partition;
            
            // İlgili queue'ya da ekle
            int queue_id = mapping.queue_id;
            if (queue_id < queues_.size()) {
                queues_[queue_id]->partitions.push_back(partition);
                app_logger->info("Registered partition for port {} to queue {}", 
                               port, queue_id);
            }
            return;
        }
    }
    
    app_logger->warn("No mapping found for port {} during partition registration", port);
}

void FeedManager::start() {
    for (auto& queue : queues_) {
        queue->running = true;
        queue->worker_thread = std::thread(&FeedManager::worker_thread_func, this, queue.get());
        
        cpu_set_t cpuset;
        CPU_ZERO(&cpuset);
        CPU_SET(queue->cpu_core_id, &cpuset);
        
        int rc = pthread_setaffinity_np(queue->worker_thread.native_handle(), 
                                       sizeof(cpu_set_t), &cpuset);
        if (rc != 0) {
            app_logger->error("Failed to set CPU affinity for queue {}", queue->queue_id);
        } else {
            app_logger->info("Worker thread for queue {} pinned to core {}", 
                           queue->queue_id, queue->cpu_core_id);
        }
    }
}

void FeedManager::stop() {
    for (auto& queue : queues_) {
        queue->running = false;
    }
    
    for (auto& queue : queues_) {
        if (queue->worker_thread.joinable()) {
            queue->worker_thread.join();
        }
    }
    
    app_logger->info("FeedManager stopped");
}

// CRITICAL PATH - packet_receiver tarafından çağrılır
void FeedManager::enqueue(uint16_t port, const uint8_t* data, size_t len) {
    for (const auto& mapping : port_mappings_) {
        if (mapping.port == port) {
            int queue_id = mapping.queue_id;
            
            if (queue_id >= queues_.size()) [[unlikely]] {
                return;
            }
            
            auto& queue = queues_[queue_id];
            
            // Lock-free push
            if (!queue->queue.try_push(FeedMessage(port, data, len))) {
                static std::atomic<uint64_t> drop_count{0};
                if (++drop_count % 10000 == 0) {
                    app_logger->warn("Queue {} is full, dropped {} packets", 
                                   queue_id, drop_count.load());
                }
            }
            return;
        }
    }
}

// Worker thread
void FeedManager::worker_thread_func(FeedQueue* queue) {
    app_logger->info("Worker thread started for queue {} on core {}", 
                    queue->queue_id, queue->cpu_core_id);
    
    while (queue->running) {
        auto* msg = queue->queue.front();
        if (msg) {
            // Partition'ı bul
            for (const auto& mapping : port_mappings_) {
                if (mapping.port == msg->port && mapping.partition) {
                    // ZERO-COPY: pointer direk partition'a ver
                    mapping.partition->feed(msg->data.data(), msg->data.size());
                    break;
                }
            }
            
            queue->queue.pop();
        } else {
            #ifdef DEBUG_MODE
            std::this_thread::sleep_for(std::chrono::microseconds(10));
            #else
            std::this_thread::yield();
            #endif
        }
    }
    
    app_logger->info("Worker thread stopped for queue {}", queue->queue_id);
}