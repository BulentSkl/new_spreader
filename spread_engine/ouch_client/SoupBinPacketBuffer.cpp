#include "SoupBinPacketBuffer.hpp"
#include <cstring>
#include <algorithm>

SoupBinPacketBuffer::SoupBinPacketBuffer(size_t capacity) 
    : capacity(capacity), 
      write_position(0), 
      read_position(0), 
      data_length(0) {
    buffer = std::make_unique<uint8_t[]>(capacity);
}

SoupBinPacketBuffer::~SoupBinPacketBuffer() {
    // std::unique_ptr will automatically free buffer
}

bool SoupBinPacketBuffer::Write(const uint8_t* data, size_t length) {
    if (length > capacity - data_length)
        return false;

    size_t bytes_to_end = capacity - write_position;
    if (length <= bytes_to_end) {
        // Data fits before end of buffer
        std::memcpy(buffer.get() + write_position, data, length);
        write_position = (write_position + length) % capacity;
    } else {
        // Data wraps around buffer end
        std::memcpy(buffer.get() + write_position, data, bytes_to_end);
        std::memcpy(buffer.get(), data + bytes_to_end, length - bytes_to_end);
        write_position = length - bytes_to_end;
    }

    data_length += length;
    return true;
}

bool SoupBinPacketBuffer::TryGetPacket(const uint8_t** packet, size_t* packet_length) {
    *packet = nullptr;
    *packet_length = 0;

    if (data_length < 2) // At least 2 bytes needed (length header)
        return false;

    // Read message length
    int msg_len = GetMessageLength();
    if (msg_len > 300) // Check for max SoupBinTCP packet size
        return false;

    size_t total_length = msg_len + 2; // payload + header
    if (data_length < total_length)
        return false;

    static std::vector<uint8_t> temp_buffer;

    if (read_position + total_length <= capacity) {
        // Packet is contiguous in buffer
        *packet = buffer.get() + read_position;
        *packet_length = total_length;
    } else {
        // Packet is split at buffer end, copy to temporary buffer
        temp_buffer.resize(total_length);
        size_t first_part = capacity - read_position;

        std::memcpy(temp_buffer.data(), buffer.get() + read_position, first_part);
        std::memcpy(temp_buffer.data() + first_part, buffer.get(), total_length - first_part);

        *packet = temp_buffer.data();
        *packet_length = total_length;
    }

    // Update read position and length
    read_position = (read_position + total_length) % capacity;
    data_length -= total_length;

    return true;
}

int SoupBinPacketBuffer::GetMessageLength() const {
    if (read_position + 1 < capacity)
        return (buffer[read_position] << 8) | buffer[read_position + 1];

    // Length header is split at buffer end
    return (buffer[read_position] << 8) | buffer[0];
}

void SoupBinPacketBuffer::Clear() {
    write_position = 0;
    read_position = 0;
    data_length = 0;
}