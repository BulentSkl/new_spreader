// OMOrderAccepted.hpp
#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <chrono>
#include <cstring>
#include <span>
#include "BinaryUtil.hpp"
#include "config.h"

struct OMOrderAccepted
{
    std::string OrderToken;
    uint32_t OrderBookID;
    char Side;
    uint64_t OrderID;
    uint64_t Quantity;
    uint32_t Price;
    uint8_t TimeInForce;
    uint8_t OpenClose;
    uint8_t OrderState;
    std::string Client_Account;
    std::string CustomerInfo;
    std::string ExchangeInfo;
    uint64_t PreTradeQuantity;
    uint64_t DisplayQuantity;
    uint8_t ClientCategory;
    uint8_t OffHours;

    uint64_t TimeStamp;

    OMOrderAccepted() = default;

    bool Parse(std::span<const uint8_t> data)
    {
        TimeStamp = BinaryUtil::ReadUInt64(data);
        auto token_bytes = BinaryUtil::ReadBytes(data, 14);
        OrderBookID = BinaryUtil::ReadUInt32(data);
        Side = BinaryUtil::ReadChar(data);
        OrderID = BinaryUtil::ReadUInt64(data);
        Quantity = BinaryUtil::ReadUInt64(data);
        Price = BinaryUtil::ReadUInt32(data);
        TimeInForce = BinaryUtil::ReadUInt8(data);
        OpenClose = BinaryUtil::ReadUInt8(data);
        auto account_bytes = BinaryUtil::ReadBytes(data, 16);
        OrderState = BinaryUtil::ReadUInt8(data);
        auto customer_bytes = BinaryUtil::ReadBytes(data, 15);
        auto exchange_bytes = BinaryUtil::ReadBytes(data, 32);
        PreTradeQuantity = BinaryUtil::ReadUInt64(data);
        DisplayQuantity = BinaryUtil::ReadUInt64(data);
        ClientCategory = BinaryUtil::ReadUInt8(data);
        OffHours = BinaryUtil::ReadUInt8(data);

        OrderToken = std::string(token_bytes.begin(), token_bytes.end());
        Client_Account = std::string(account_bytes.begin(), account_bytes.end());
        CustomerInfo = std::string(customer_bytes.begin(), customer_bytes.end());
        ExchangeInfo = std::string(exchange_bytes.begin(), exchange_bytes.end());
        return true;
    }
};
