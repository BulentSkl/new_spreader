#ifndef binary_util
#define binary_util

#include <cstdint>
#include <span>
#include <chrono>
#include <span>
#include <algorithm>
#include <array>
#include <string>
#include <vector>
#include <cstring>

class BinaryUtil
{
public:
    // --- UInt64 ---
    inline static uint64_t ReadUInt64(std::span<const uint8_t> &data)
    {
        uint64_t value;
        std::memcpy(&value, data.data(), sizeof(uint64_t));
        data = data.subspan(sizeof(uint64_t));
        return __builtin_bswap64(value);
    }

    inline static uint64_t ReadUInt64(const std::vector<uint8_t> &data, size_t &offset)
    {
        uint64_t value;
        std::memcpy(&value, &data[offset], sizeof(uint64_t));
        offset += sizeof(uint64_t);
        return __builtin_bswap64(value);
    }

    // --- UInt32 ---
    inline static uint32_t ReadUInt32(std::span<const uint8_t> &data)
    {
        uint32_t value;
        std::memcpy(&value, data.data(), sizeof(uint32_t));
        data = data.subspan(sizeof(uint32_t));
        return __builtin_bswap32(value);
    }

    inline static uint32_t ReadUInt32(const std::vector<uint8_t> &data, size_t &offset)
    {
        uint32_t value;
        std::memcpy(&value, &data[offset], sizeof(uint32_t));
        offset += sizeof(uint32_t);
        return __builtin_bswap32(value);
    }

    // --- Int32 ---
    inline static int32_t ReadInt32(std::span<const uint8_t> &data)
    {
        int32_t value;
        std::memcpy(&value, data.data(), sizeof(int32_t));
        data = data.subspan(sizeof(int32_t));
        return static_cast<int32_t>(__builtin_bswap32(static_cast<uint32_t>(value)));
    }

    inline static int32_t ReadInt32(const std::vector<uint8_t> &data, size_t &offset)
    {
        int32_t value;
        std::memcpy(&value, &data[offset], sizeof(int32_t));
        offset += sizeof(int32_t);
        return static_cast<int32_t>(__builtin_bswap32(static_cast<uint32_t>(value)));
    }

    // --- UInt16 ---
    inline static uint16_t ReadUInt16(std::span<const uint8_t> &data)
    {
        uint16_t value;
        std::memcpy(&value, data.data(), sizeof(uint16_t));
        data = data.subspan(sizeof(uint16_t));
        return __builtin_bswap16(value);
    }

    inline static uint16_t ReadUInt16(const std::vector<uint8_t> &data, size_t &offset)
    {
        uint16_t value;
        std::memcpy(&value, &data[offset], sizeof(uint16_t));
        offset += sizeof(uint16_t);
        return __builtin_bswap16(value);
    }

    // --- UInt8 ---
    inline static uint8_t ReadUInt8(std::span<const uint8_t> &data)
    {
        uint8_t value = data[0];
        data = data.subspan(1);
        return value;
    }

    inline static uint8_t ReadUInt8(const std::vector<uint8_t> &data, size_t &offset)
    {
        uint8_t value = data[offset];
        offset += 1;
        return value;
    }

    // --- Char ---
    inline static char ReadChar(std::span<const uint8_t> &data)
    {
        char value = static_cast<char>(data[0]);
        data = data.subspan(1);
        return value;
    }

    inline static char ReadChar(const std::vector<uint8_t> &data, size_t &offset)
    {
        if (offset + 1 > data.size())
            throw std::out_of_range("Buffer overflow in ReadChar");
        char value = static_cast<char>(data[offset]);
        offset += 1;
        return value;
    }

    // --- String ---
    inline static std::string ReadString(const std::vector<uint8_t> &data, size_t &offset, size_t length)
    {
        std::string result(reinterpret_cast<const char *>(&data[offset]), length);
        offset += length;
        return result;
    }

    inline static std::string ReadString(std::span<const uint8_t> &data, size_t length)
    {
        std::string result(reinterpret_cast<const char *>(data.data()), length);
        data = data.subspan(length);
        return result;
    }

    static void WriteFixedString(std::span<uint8_t> dest, std::string_view value)
    {
        size_t copy_len = std::min(dest.size(), value.size());
        std::memcpy(dest.data(), value.data(), copy_len);

        // Geri kalanları sıfırla (null padding)
        if (copy_len < dest.size())
        {
            std::memset(dest.data() + copy_len, 0, dest.size() - copy_len);
        }
    }

    inline static void WriteUInt32BE(std::span<uint8_t> dest, uint32_t value)
    {
        uint32_t be_value = __builtin_bswap32(value);
        std::memcpy(dest.data(), &be_value, 4);
    }

    inline static void WriteUInt64BE(std::span<uint8_t> dest, uint64_t value)
    {
        uint64_t be_value = __builtin_bswap64(value);
        std::memcpy(dest.data(), &be_value, 8);
    }

    inline static std::vector<uint8_t> ReadBytes(std::span<const uint8_t> &data, size_t length)
    {
        std::vector<uint8_t> result(length);
        std::memcpy(result.data(), data.data(), length);
        data = data.subspan(length);
        return result;
    }

    template <size_t N>
    inline static std::array<uint8_t, N> ReadFixedBytes(std::span<const uint8_t> &data)
    {
        std::array<uint8_t, N> result;
        std::memcpy(result.data(), data.data(), N);
        data = data.subspan(N);
        return result;
    }

    template <size_t N>
    inline static std::array<char, N> ReadFixedString(std::span<const uint8_t> &data)
    {
        std::array<char, N> result;
        std::memcpy(result.data(), data.data(), N);
        data = data.subspan(N);
        return result;
    }

    static std::string arrayToBigIntString(const std::array<uint8_t, 12> &matchID)
    {

        std::vector<uint32_t> digits;

        // Her byte'ı işle
        for (uint8_t byte : matchID)
        {
            uint32_t carry = byte;

            // Mevcut digits'ları 256 ile çarp ve carry ekle
            for (auto &digit : digits)
            {
                uint64_t temp = static_cast<uint64_t>(digit) * 256 + carry;
                digit = temp % 1000000000; // 9 haneli base
                carry = temp / 1000000000;
            }

            while (carry > 0)
            {
                digits.push_back(carry % 1000000000);
                carry /= 1000000000;
            }
        }

        if (digits.empty())
            return "0";

        // String'e çevir
        std::string result = std::to_string(digits.back());
        for (int i = digits.size() - 2; i >= 0; --i)
        {
            std::string part = std::to_string(digits[i]);
            result += std::string(9 - part.length(), '0') + part;
        }

        return result;
    }
};

#endif
