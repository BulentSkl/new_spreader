#pragma once
#include <cstdint>
#include <string>
#include <array>
#include <vector>
#include <span>
#include <cstring>
#include "BinaryUtil.hpp"
#include "config.h"

struct SMReplaceOrder
{
    char MessageType = 'U';
    std::string ExistingOrderToken;
    std::string ReplacementOrderToken;

    int64_t Quantity;
    int32_t Price;
    uint8_t OpenClose = 0;
    std::string Client_Account;
    std::string CustomerInfo;
    std::string ExchangeInfo;
    int64_t DisplayQuantity = 0;
    uint8_t ClientCategory = 0;

    SMReplaceOrder() = default;

    static constexpr size_t PacketSize = 122;
    static constexpr size_t HeaderSize = 3;
    static constexpr size_t TotalSize = HeaderSize + PacketSize;

    void WriteToWithHeader(std::span<uint8_t> buffer) const
    {
        uint16_t len = PacketSize + 1;
        buffer[0] = (len >> 8) & 0xFF;
        buffer[1] = len & 0xFF;
        buffer[2] = 'U';

        auto span = buffer.subspan(HeaderSize, PacketSize);
        std::memset(span.data(), 0, PacketSize);

        span[0] = static_cast<uint8_t>(MessageType);
        BinaryUtil::WriteFixedString(span.subspan(1, 14), ExistingOrderToken);
        BinaryUtil::WriteFixedString(span.subspan(15, 14), ReplacementOrderToken);
        BinaryUtil::WriteUInt64BE(span.subspan(29, 8), static_cast<uint64_t>(Quantity));
        BinaryUtil::WriteUInt32BE(span.subspan(37, 4), static_cast<uint32_t>(Price));
        span[41] = OpenClose;

        if (!Client_Account.empty())
            BinaryUtil::WriteFixedString(span.subspan(42, 16), Client_Account);

        if (!CustomerInfo.empty())
            BinaryUtil::WriteFixedString(span.subspan(58, 15), CustomerInfo);

        if (!ExchangeInfo.empty())
            BinaryUtil::WriteFixedString(span.subspan(73, 32), ExchangeInfo);

        BinaryUtil::WriteUInt64BE(span.subspan(105, 8), static_cast<uint64_t>(DisplayQuantity));
        span[113] = ClientCategory;
    }

    std::vector<uint8_t> GetPacket() const
    {
        std::vector<uint8_t> packet(122, 0);

        auto span = std::span(packet);

        span[0] = static_cast<uint8_t>(MessageType);
        BinaryUtil::WriteFixedString(span.subspan(1, 14), ExistingOrderToken);
        BinaryUtil::WriteFixedString(span.subspan(15, 14), ReplacementOrderToken);
        BinaryUtil::WriteUInt64BE(span.subspan(29, 8), static_cast<uint64_t>(Quantity));
        BinaryUtil::WriteUInt32BE(span.subspan(37, 4), static_cast<uint32_t>(Price));
        span[41] = OpenClose;

        if (!Client_Account.empty())
            BinaryUtil::WriteFixedString(span.subspan(42, 16), Client_Account);

        if (!CustomerInfo.empty())
            BinaryUtil::WriteFixedString(span.subspan(58, 15), CustomerInfo);

        if (!ExchangeInfo.empty())
            BinaryUtil::WriteFixedString(span.subspan(73, 32), ExchangeInfo);

        BinaryUtil::WriteUInt64BE(span.subspan(105, 8), static_cast<uint64_t>(DisplayQuantity));
        span[113] = ClientCategory;

        return packet;
    }
};
