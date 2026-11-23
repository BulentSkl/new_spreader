// SMEnterOrder.hpp
#pragma once
#include <cstdint>
#include <string>
#include <array>
#include <vector>
#include <span>
#include <cstring>
#include "BinaryUtil.hpp"
#include "config.h"

struct SMEnterOrder
{
    char MessageType = 'O';
    std::string OrderToken;
    uint32_t OrderBookID;
    char Side;
    int64_t Quantity;
    int32_t Price;
    uint8_t TimeInForce = 0;
    uint8_t OpenClose = 0;
    std::string Client_Account;
    std::string CustomerInfo;
    std::string ExchangeInfo;
    int64_t DisplayQuantity = 0;
    uint8_t ClientCategory = 0;
    uint8_t OffHours = 0;
    uint8_t SMPMethod = 0;
    uint8_t SMPLevel = 0;
    std::string SMPID = "   ";

    SMEnterOrder() = default;

    static constexpr size_t PacketSize = 114;
    static constexpr size_t HeaderSize = 3; // Length(2) + Type(1)
    static constexpr size_t TotalSize = HeaderSize + PacketSize;

    // Paketi (SoupBinTCP header'ı dahil) çağıranın verdiği buffer'a yazar.
    // GetPacket()'in allocation'sız karşılığı: sıcak yolda stack buffer ile
    // kullanılır, emir başına bir heap alloc/free tasarruf edilir.
    void WriteToWithHeader(std::span<uint8_t> buffer) const
    {
        uint16_t len = PacketSize + 1; // +1 for 'U' type
        buffer[0] = (len >> 8) & 0xFF;
        buffer[1] = len & 0xFF;
        buffer[2] = 'U'; // Unsequenced message type

        auto span = buffer.subspan(HeaderSize, PacketSize);
        // GetPacket() vector'u sıfırla dolduruyordu; yazılmayan alanların
        // (ve koşullu alanların) sıfır kalması için aynısını burada yapıyoruz.
        std::memset(span.data(), 0, PacketSize);

        span[0] = static_cast<uint8_t>(MessageType);
        BinaryUtil::WriteFixedString(span.subspan(1, 14), OrderToken);
        BinaryUtil::WriteUInt32BE(span.subspan(15, 4), OrderBookID);
        span[19] = static_cast<uint8_t>(Side);
        BinaryUtil::WriteUInt64BE(span.subspan(20, 8), static_cast<uint64_t>(Quantity));
        BinaryUtil::WriteUInt32BE(span.subspan(28, 4), static_cast<uint32_t>(Price));
        span[32] = TimeInForce;
        span[33] = OpenClose;
        BinaryUtil::WriteFixedString(span.subspan(34, 16), Client_Account);
        BinaryUtil::WriteFixedString(span.subspan(50, 15), CustomerInfo);
        BinaryUtil::WriteFixedString(span.subspan(65, 32), ExchangeInfo);
        BinaryUtil::WriteUInt64BE(span.subspan(97, 8), static_cast<uint64_t>(DisplayQuantity));
        span[105] = ClientCategory;
        span[106] = OffHours;
        span[107] = SMPLevel;
        span[108] = SMPMethod;
        BinaryUtil::WriteFixedString(span.subspan(109, 3), SMPID);
    }

    std::vector<uint8_t> GetPacket() const
    {

        std::vector<uint8_t> packet(114, 0); // 114 byte uzunluğunda sıfırla doldurulmuş vector

        auto span = std::span(packet);

        span[0] = static_cast<uint8_t>(MessageType);
        BinaryUtil::WriteFixedString(span.subspan(1, 14), OrderToken);
        BinaryUtil::WriteUInt32BE(span.subspan(15, 4), OrderBookID);
        span[19] = static_cast<uint8_t>(Side);
        BinaryUtil::WriteUInt64BE(span.subspan(20, 8), static_cast<uint64_t>(Quantity));
        BinaryUtil::WriteUInt32BE(span.subspan(28, 4), static_cast<uint32_t>(Price));
        span[32] = TimeInForce;
        span[33] = OpenClose;
        BinaryUtil::WriteFixedString(span.subspan(34, 16), Client_Account);
        BinaryUtil::WriteFixedString(span.subspan(50, 15), CustomerInfo);
        BinaryUtil::WriteFixedString(span.subspan(65, 32), ExchangeInfo);
        BinaryUtil::WriteUInt64BE(span.subspan(97, 8), static_cast<uint64_t>(DisplayQuantity));
        span[105] = ClientCategory;
        span[106] = OffHours;
 
        span[107] = SMPLevel;
        span[108] = SMPMethod;
        BinaryUtil::WriteFixedString(span.subspan(109, 3), SMPID);
 
        return packet;
    }
};
