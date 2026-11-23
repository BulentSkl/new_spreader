#pragma once
#ifndef THREAD_UTIL_HPP
#define THREAD_UTIL_HPP

#include <pthread.h>
#include <thread>
#include <iostream>

inline  void set_thread_affinity(std::thread& t, int core_id) {
    cpu_set_t cpuset;
    CPU_ZERO(&cpuset);
    CPU_SET(core_id, &cpuset);
    
    int rc = pthread_setaffinity_np(t.native_handle(), sizeof(cpu_set_t), &cpuset);
    if (rc != 0) {
        std::cerr << "Error calling pthread_setaffinity_np: " << rc << std::endl;
    }
}

inline  void set_thread_affinity_multiple_cores(std::thread& t, const std::vector<int>& core_ids) {
    cpu_set_t cpuset;
    CPU_ZERO(&cpuset);
    
    for (int core_id : core_ids) {
        CPU_SET(core_id, &cpuset);
    }
    
    int rc = pthread_setaffinity_np(t.native_handle(), sizeof(cpu_set_t), &cpuset);
    if (rc != 0) {
        std::cerr << "Error calling pthread_setaffinity_np: " << rc << std::endl;
    }
    //kullanım: set_thread_affinity_multiple_cores(t1, {1, 3, 5}); 
}

#endif