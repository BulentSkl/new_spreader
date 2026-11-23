#include "StopOrderManager.hpp"
#include <stdexcept>
#include "postgredb.hpp"

std::shared_ptr<StopOrder> StopOrderManager::Add(const spreadgw::StopOrderUpdate* update)
{
    if (!update)
        throw std::invalid_argument("StopOrderUpdate cannot be null");

    return Add(
        update->StopOrderID(),
        update->OrderbookID(),
        update->Side() ? update->Side()->str() : "",
        update->Qty(),
        update->RuleType(),
        update->RuleValue(),
        update->Status(),
        update->AccountID()
    );
}

std::shared_ptr<StopOrder> StopOrderManager::Add(
    long stop_order_id,
    long orderbook_id,
    const std::string& side,
    int qty,
    int rule_type,
    double rule_value,
    int status,
    long account_id)
{
    std::lock_guard<std::mutex> lock(mutex_);

    // Check if already exists
    if (stop_orders_.find(stop_order_id) != stop_orders_.end())
        throw std::runtime_error("StopOrder with ID " + std::to_string(stop_order_id) + " already exists");

    auto stop_order = std::make_shared<StopOrder>(
        stop_order_id,
        orderbook_id,
        side,
        qty,
        rule_type,
        rule_value,
        status,
        account_id
    );

    stop_orders_[stop_order_id] = stop_order;
    return stop_order;
}

std::shared_ptr<StopOrder> StopOrderManager::Get(long stop_order_id)
{
    std::lock_guard<std::mutex> lock(mutex_);

    auto it = stop_orders_.find(stop_order_id);
    if (it != stop_orders_.end())
        return it->second;

    return nullptr;
}

bool StopOrderManager::Update(const spreadgw::StopOrderUpdate* update)
{
    if (!update)
        return false;

    return Update(
        update->StopOrderID(),    
        update->Qty(),
        update->RuleType(),
        update->RuleValue()
    );
}

bool StopOrderManager::Update(
    long stop_order_id,
    int qty,
    int rule_type,
    double rule_value)
{
    std::lock_guard<std::mutex> lock(mutex_);

    auto it = stop_orders_.find(stop_order_id);
    if (it == stop_orders_.end())
        return false;
        
    stop_orders_[stop_order_id]->SetQty(qty);
    stop_orders_[stop_order_id]->SetRuleType(rule_type);
    stop_orders_[stop_order_id]->SetRuleValue(rule_value);
    return true;
}

bool StopOrderManager::Remove(long stop_order_id)
{
    std::lock_guard<std::mutex> lock(mutex_);

    auto it = stop_orders_.find(stop_order_id);
    if (it == stop_orders_.end())
        return false;

    stop_orders_.erase(it);
    return true;
}

std::unordered_map<long, std::shared_ptr<StopOrder>> StopOrderManager::GetAll() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return stop_orders_;
}

size_t StopOrderManager::Count() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return stop_orders_.size();
}

void StopOrderManager::Clear()
{
    std::lock_guard<std::mutex> lock(mutex_);
    stop_orders_.clear();
}

void StopOrderManager::InitFromDB()
{
    auto records = PostgreDB::getInstance().getStopOrders();
     for (const auto& record : records)
    {
      auto stop_order = Add(
            record.stop_order_id,
            record.orderbook_id,
            record.side,
            record.qty,
            record.rule_type,
            record.rule_value,
            record.status,
            record.account_id
        );
        stop_order->Start();
    }
}