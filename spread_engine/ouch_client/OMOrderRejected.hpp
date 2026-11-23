// OMOrderCanceled.hpp
#pragma once
#include <cstdint>
#include <string>
#include <chrono>
#include <span>
#include "BinaryUtil.hpp"

struct OMOrderRejected
{
    std::string OrderToken;
    int32_t RejectCode;
    uint64_t TimeStamp;

    OMOrderRejected() = default;

    bool Parse(std::span<const uint8_t> data)
    {
        TimeStamp = BinaryUtil::ReadUInt64(data);

        auto token_bytes = BinaryUtil::ReadBytes(data, 14);
        RejectCode = BinaryUtil::ReadInt32(data);

        OrderToken = std::string(token_bytes.begin(), token_bytes.end());
        return true;
    }
};
