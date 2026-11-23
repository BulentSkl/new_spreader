#pragma once
#include <memory>
#include <unordered_map>
#include <mutex>
#include <optional>
#include "StopOrder.hpp"
#include <spreadgw_generated.h>

class StopOrderManager
{
public:
    StopOrderManager() = default;
    ~StopOrderManager() = default;

    // Add with FlatBuffers StopOrderUpdate - returns the created StopOrder
    std::shared_ptr<StopOrder> Add(const spreadgw::StopOrderUpdate* update);

    // Add with individual parameters
    std::shared_ptr<StopOrder> Add(
        long stop_order_id,
        long orderbook_id,
        const std::string& side,
        int qty,
        int rule_type,
        double rule_value,
        int status,
        long account_id);

    // Get stop order by ID
    std::shared_ptr<StopOrder> Get(long stop_order_id);

    // Update existing stop order with FlatBuffers StopOrderUpdate
    bool Update(const spreadgw::StopOrderUpdate* update);

    // Update with individual parameters
    bool Update(
       long stop_order_id,
        int qty,
        int rule_type,
        double rule_value
      );

    // Remove stop order by ID
    bool Remove(long stop_order_id);    
    void InitFromDB();
    // Get all stop orders
    std::unordered_map<long, std::shared_ptr<StopOrder>> GetAll() const;

    // Get count
    size_t Count() const;

    // Clear all
    void Clear();

private:
    std::unordered_map<long, std::shared_ptr<StopOrder>> stop_orders_;
    mutable std::mutex mutex_; // Thread safety
};