#ifndef SOUP_BIN_PACKET_BUFFER_H
#define SOUP_BIN_PACKET_BUFFER_H

#include <cstdint>
#include <memory>
#include <tuple>
#include <vector>

class SoupBinPacketBuffer {
public:
    SoupBinPacketBuffer(size_t capacity = 65536); // 64KB default
    ~SoupBinPacketBuffer();

    bool Write(const uint8_t* data, size_t length);
    bool TryGetPacket(const uint8_t** packet, size_t* length);
    void Clear();

private:
    std::unique_ptr<uint8_t[]> buffer;
    size_t write_position;
    size_t read_position;
    size_t data_length;
    size_t capacity;

    int GetMessageLength() const;
};

#endif // SOUP_BIN_PACKET_BUFFER_H