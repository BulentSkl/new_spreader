#ifndef BINARY_UTIL_H
#define BINARY_UTIL_H

#include <string>
#include <vector>
#include <cstdint>
#include <algorithm>

class SoupBinUtil {
public:
    // Convert a 16-bit integer to network byte order (big endian)
    static std::vector<uint8_t> ToNetworkOrder(uint16_t value) {
        std::vector<uint8_t> result(2);
        result[0] = (value >> 8) & 0xFF;
        result[1] = value & 0xFF;
        return result;
    }

    // Read a fixed-length string from a byte array
    static std::string ReadString(const uint8_t* data, size_t& offset, size_t length) {
        std::string result(reinterpret_cast<const char*>(data + offset), length);
        offset += length;
        return result;
    }

    // Pad a string to a fixed length with space characters
    static std::string PadRight(const std::string& str, size_t length, char padChar = ' ') {
        if (str.length() >= length) return str.substr(0, length);
        return str + std::string(length - str.length(), padChar);
    }

    // Pad a string to a fixed length with space characters (left padding)
    static std::string PadLeft(const std::string& str, size_t length, char padChar = ' ') {
        if (str.length() >= length) return str.substr(0, length);
        return std::string(length - str.length(), padChar) + str;
    }

    // Trim trailing whitespace from a string
    static std::string TrimEnd(const std::string& str) {
        size_t end = str.find_last_not_of(" \t\n\r\f\v");
        return (end == std::string::npos) ? "" : str.substr(0, end + 1);
    }
};

#endif // BINARY_UTIL_H