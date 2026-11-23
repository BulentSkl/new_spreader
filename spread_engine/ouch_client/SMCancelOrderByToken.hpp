 
#pragma once
#include <cstdint>
#include <string>
#include <array>
#include <vector>
#include <span>
#include <cstring>
#include "BinaryUtil.hpp"
#include "config.h"

struct SMCancelOrderByToken
{
    char MessageType = 'X';
    std::string OrderToken;
    
    SMCancelOrderByToken() = default;

    static constexpr size_t PacketSize = 15;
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
        BinaryUtil::WriteFixedString(span.subspan(1, 14), OrderToken);
    }

    std::vector<uint8_t> GetPacket() const
    {

        std::vector<uint8_t> packet(15, 0);  

        auto span = std::span(packet);

        span[0] = static_cast<uint8_t>(MessageType);
        BinaryUtil::WriteFixedString(span.subspan(1, 14), OrderToken);
       
        return packet;
    }
};
