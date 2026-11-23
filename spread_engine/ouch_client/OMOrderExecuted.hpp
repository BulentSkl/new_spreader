// OMOrderExecuted.hpp
#pragma once
#include <cstdint>
#include <string>
#include <array>
#include <chrono>
#include <span>
#include "BinaryUtil.hpp"

struct OMOrderExecuted
{
    std::string OrderToken;
    uint32_t OrderBookID;
    uint64_t TradeQuantity;
    uint32_t TradePrice;
    uint64_t MatchID;

    std::array<uint8_t, 12> MatchIDRaw;
    uint8_t ClientCategory;
    uint64_t TimeStamp;

    OMOrderExecuted() = default;

    bool Parse(std::span<const uint8_t> data)
    {
        TimeStamp = BinaryUtil::ReadUInt64(data);
        auto tokenBytes = BinaryUtil::ReadBytes(data, 14);
        OrderBookID = BinaryUtil::ReadUInt32(data);
        TradeQuantity = BinaryUtil::ReadUInt64(data);
        TradePrice = BinaryUtil::ReadUInt32(data);
       // auto matchBytes = BinaryUtil::ReadBytes(data, 12);
        MatchID = BinaryUtil::ReadUInt64(data);
        auto tmpBytes = BinaryUtil::ReadBytes(data, 4);
        ClientCategory = BinaryUtil::ReadUInt8(data);
        OrderToken = std::string(tokenBytes.begin(), tokenBytes.end());
        return true;
    }
};