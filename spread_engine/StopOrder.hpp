#pragma once
#include <string>
#include <OrderBookObserver.h>
#include <IGatewaySerializable.hpp>
#include "spreadgw_generated.h"
#include "OrderBookStore.hpp"

class StopOrder :  public std::enable_shared_from_this<StopOrder>, public IOrderBookObserver, public IGatewaySerializable
{
public:
    StopOrder(
        long StopOrderId,
        long OrderbookId,
        const std::string &Side,
        int Qty,
        int RuleType,
        double RuleValue,
        int Status,
        long accountID);

    ~StopOrder() = default;

    void NotifyOrderBookUpdate(uint64_t order_book_id, uint8_t change_type) override;
    void Start();
    void Cancel();    
    // Getters
    long GetStopOrderId() const { return stop_order_id; }
    long GetOrderbookId() const { return orderbook_id; }
    const std::string& GetSide() const { return side; }
    int GetQty() const { return qty; }
    int GetRuleType() const { return rule_type; }
    double GetRuleValue() const { return rule_value; }
    int GetStatus() const { return status; }
    long GetAccountId() const { return account_id; }
    
    // Setters
    void SetStopOrderId(long value) { stop_order_id = value; }
    void SetOrderbookId(long value) { orderbook_id = value; }
    void SetSide(const std::string& value) { side = value; }
    void SetQty(int value) { qty = value; }
    void SetRuleType(int value) { rule_type = value; }
    void SetRuleValue(double value) { rule_value = value; }
    void SetStatus(int value) { status = value; }
    void SetAccountId(long value) { account_id = value; }
    void CheckRules();
      std::vector<uint8_t> serialize() const override
    {
        flatbuffers::FlatBufferBuilder builder(1024);
        auto ticketOffset = spreadgw::CreateStopOrderUpdate(
            builder,
            stop_order_id,
            orderbook_id,
            builder.CreateString(side),
            qty,
            rule_type,
            rule_value,
            status,
            account_id);
          

        spreadgw::EnvelopeBuilder env_builder(builder);

        env_builder.add_timestamp(std::chrono::duration_cast<std::chrono::milliseconds>(
                                      std::chrono::system_clock::now().time_since_epoch())
                                      .count());
        env_builder.add_content_type(spreadgw::MessageContent_StopOrderUpdate);
        env_builder.add_content(ticketOffset.Union());
        auto envelope_offset = env_builder.Finish();

        builder.Finish(envelope_offset);

        uint8_t *buf = builder.GetBufferPointer();
        size_t size = builder.GetSize();
        return std::vector<uint8_t>(buf, buf + size);
    }

private:
    long stop_order_id;
    long orderbook_id;
    std::string side;
    int qty;
    int rule_type;
    double rule_value;
    int status;
    long account_id;
    std::weak_ptr<OrderBook> orderbook;
    std::shared_ptr<Account> account_;
};