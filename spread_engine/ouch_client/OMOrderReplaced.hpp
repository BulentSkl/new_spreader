// OMOrderReplaced.hpp
#pragma once
#include <cstdint>
#include <string>
#include <chrono>
#include <span>
#include "BinaryUtil.hpp"

struct OMOrderReplaced
{
    std::string ReplacementOrderToken;
    std::string PreviousOrderToken;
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

    OMOrderReplaced() = default;

    bool Parse(std::span<const uint8_t> data)
    {
        TimeStamp = BinaryUtil::ReadUInt64(data);

        auto reptokenBytes = BinaryUtil::ReadBytes(data, 14);
        auto prevtokenBytes = BinaryUtil::ReadBytes(data, 14);
        OrderBookID = BinaryUtil::ReadUInt32(data);
        Side = BinaryUtil::ReadChar(data);
        OrderID = BinaryUtil::ReadUInt64(data);
        Quantity = BinaryUtil::ReadUInt64(data);
        Price = BinaryUtil::ReadUInt32(data);
        TimeInForce = BinaryUtil::ReadUInt8(data);
        OpenClose = BinaryUtil::ReadUInt8(data);
        auto accountBytes = BinaryUtil::ReadBytes(data, 16);
        OrderState = BinaryUtil::ReadUInt8(data);
        auto customerBytes = BinaryUtil::ReadBytes(data, 15);
        auto exchangeBytes = BinaryUtil::ReadBytes(data, 32);
        PreTradeQuantity = BinaryUtil::ReadUInt64(data);
        DisplayQuantity = BinaryUtil::ReadUInt64(data);
        ClientCategory = BinaryUtil::ReadUInt8(data);

        ReplacementOrderToken = std::string(reptokenBytes.begin(), reptokenBytes.end());
        PreviousOrderToken = std::string(prevtokenBytes.begin(), prevtokenBytes.end());
        Client_Account = std::string(accountBytes.begin(), accountBytes.end());
        CustomerInfo = std::string(customerBytes.begin(), customerBytes.end());
        ExchangeInfo = std::string(exchangeBytes.begin(), exchangeBytes.end());
        return true;
    }
};
