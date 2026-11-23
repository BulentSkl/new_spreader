// OMOrderCanceled.hpp
#pragma once
#include <cstdint>
#include <string>
#include <chrono>
#include <span>
#include "BinaryUtil.hpp"

struct OMOrderCanceled
{
    std::string OrderToken;
    uint32_t OrderBookID;
    char Side;
    uint64_t OrderID;
    uint8_t Reason;
    uint64_t TimeStamp;

    OMOrderCanceled() = default;

    bool Parse(std::span<const uint8_t> data)
    {
        TimeStamp = BinaryUtil::ReadUInt64(data);

        auto token_bytes = BinaryUtil::ReadBytes(data, 14);
        OrderBookID = BinaryUtil::ReadUInt32(data);
        Side = BinaryUtil::ReadChar(data);
        OrderID = BinaryUtil::ReadUInt64(data);
        Reason = BinaryUtil::ReadUInt8(data);

        OrderToken = std::string(token_bytes.begin(), token_bytes.end());
        return true;
    }
};
