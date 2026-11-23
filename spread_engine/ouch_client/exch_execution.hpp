#pragma once

#include <string>
#include <chrono>
#include <vector>
#include <cstdint>
#include "IGatewaySerializable.hpp"
#include "spreadgw_generated.h"

class exch_execution : public IGatewaySerializable
{
public:
    exch_execution() = default;

    exch_execution(std::string orderToken,
                   uint64_t orderID,
                   long accountID,
                   long ticketID,
                   long pairID,
                   ulong orderBookID,
                   std::string symbol,
                   ulong quantity,
                   uint32_t price,
                   uint64_t matchID,
                   uint64_t timeStamp,
                   std::string side,
                   std::string market,
                   int32_t contractSize)
        : OrderToken(std::move(orderToken)),
          OrderID(orderID),
          AccountID(accountID),
          TicketID(ticketID),
          PairID(pairID),
          OrderBookID(orderBookID),
          Symbol(std::move(symbol)),
          Quantity(quantity),
          Price(price),
          MatchID(matchID),
          TimeStamp(timeStamp),
          Side(std::move(side)),
          Market(std::move(market)),
          ContractSize(contractSize)
    {
    }

    // IGatewaySerializable implementation
    std::vector<uint8_t> serialize() const override
    {
        flatbuffers::FlatBufferBuilder builder(1024);
        auto execOffset = spreadgw::CreateExch_execution(
            builder,
            builder.CreateString(OrderToken),
            OrderID,
            AccountID,
            TicketID,
            PairID,
            OrderBookID,
            builder.CreateString(Symbol),
            Quantity, Price,
            builder.CreateString(std::to_string(MatchID)), // wire formatı string
            TimeStamp,
            builder.CreateString(Side),
            builder.CreateString(Market),
            ContractSize);

        spreadgw::EnvelopeBuilder env_builder(builder);

        env_builder.add_timestamp(std::chrono::duration_cast<std::chrono::milliseconds>(
                                      std::chrono::system_clock::now().time_since_epoch())
                                      .count());
        env_builder.add_content_type(spreadgw::MessageContent_Exch_execution);
        env_builder.add_content(execOffset.Union());
        auto envelope_offset = env_builder.Finish();

        builder.Finish(envelope_offset);

        uint8_t *buf = builder.GetBufferPointer();
        size_t size = builder.GetSize();
        return std::vector<uint8_t>(buf, buf + size);
    }

    std::string OrderToken;
    uint64_t OrderID;
    int64_t AccountID;  
    int64_t TicketID;
    int64_t PairID;
    ulong OrderBookID;
    std::string Symbol;
    ulong Quantity;
    uint32_t Price;
    // Kaynağında (OMOrderExecuted) zaten uint64; dedup/lookup bunun üzerinden
    // yapılıyor, string'e yalnızca serialize ederken dönülüyor.
    uint64_t MatchID = 0;
    uint64_t TimeStamp;
    std::string Side;
    std::string Market;
    int32_t ContractSize;
};
