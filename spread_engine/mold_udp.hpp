#pragma once

#include <cstdint>
#include <vector>
#include <string>
#include <cstring>
#include <span>
#include <deque>
#include <iostream>
#include <map>
#include "sp_common.hpp"

struct MoldUDP64Message {
    uint64_t sequence_number;
    std::span<const uint8_t> payload;
};

class MoldUDP64Parser
{
public:
    bool parse_packet(const uint8_t* data, size_t len,
                      std::span<MoldUDP64Message> out,
                      size_t& out_count)
    {
        out_count = 0;

        if (len < 20)
        {
            app_logger->warn("Incomplete moldudp packet header");
            return false; // Header yetersiz
        }

        uint64_t seq_num = be64toh(*reinterpret_cast<const uint64_t*>(&data[10]));
        uint16_t msg_count = (data[18] << 8) | data[19];
        
        if (expected_sequence_number_ > 0 && seq_num != expected_sequence_number_)
        {
           // std::cerr << "Unexpected sequence number: " << seq_num << ", expected: " << expected_sequence_number_ << "\n";   
            app_logger->warn("Unexpected sequence number: {}, expected: {}", seq_num, expected_sequence_number_);         
        }
        size_t offset = 20;
        
        expected_sequence_number_ = seq_num + msg_count;
        
        for (int i = 0; i < msg_count && out_count < out.size(); ++i)
        {
            if (offset + 2 > len)
            {
                app_logger->warn("Incomplete message length at sequence number: {}, message index: {}", seq_num + i, i);
                return false;
            }
            uint16_t msg_len = (data[offset] << 8) | data[offset + 1];
            if (offset + 2 + msg_len > len)
             {
                app_logger->warn("Incomplete message at sequence number: {}, message index: {}", seq_num + i, i);
                 return false;
             }  

            out[out_count++] = {
                seq_num + i,
                std::span<const uint8_t>(&data[offset + 2], msg_len)
            };

            offset += 2 + msg_len;
        }

        return true;
    }
private:
    uint64_t expected_sequence_number_ = 0;
};
