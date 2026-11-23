#ifndef SOUP_MESSAGES_H
#define SOUP_MESSAGES_H

#include <string>
#include <cstring>
#include <vector>
#include <cstdint>

// Helpers for byte conversion
namespace SoupBinUtil {
    // Convert a 16-bit integer to network byte order (big endian)
    inline std::vector<uint8_t> ToNetworkOrder(uint16_t value) {
        std::vector<uint8_t> result(2);
        result[0] = (value >> 8) & 0xFF;
        result[1] = value & 0xFF;
        return result;
    }

    // Read a fixed-length string from a byte array
    inline std::string ReadString(const uint8_t* data, size_t& offset, size_t length) {
        std::string result(reinterpret_cast<const char*>(data + offset), length);
        offset += length;
        return result;
    }

    // Pad a string to a fixed length with space characters
    inline std::string PadRight(const std::string& str, size_t length, char padChar = ' ') {
        if (str.length() >= length) return str.substr(0, length);
        return str + std::string(length - str.length(), padChar);
    }

    // Pad a string to a fixed length with space characters (left padding)
    inline std::string PadLeft(const std::string& str, size_t length, char padChar = ' ') {
        if (str.length() >= length) return str.substr(0, length);
        return std::string(length - str.length(), padChar) + str;
    }
}

// Login Request Message
class LoginRequest {
public:
    std::string UserName;
    std::string Password;
    std::string RequestedSession;
    uint64_t ReqSequenceNumber;

    LoginRequest(const std::string& userName, const std::string& password)
        : UserName(userName), Password(password), RequestedSession(""), ReqSequenceNumber(0) {
    }

    std::vector<uint8_t> GetPacket() const {
        std::string un = SoupBinUtil::PadRight(UserName, 6);
        std::string pw = SoupBinUtil::PadRight(Password, 10);
        std::string ses = SoupBinUtil::PadRight(RequestedSession, 10);
        std::string sq = SoupBinUtil::PadLeft(std::to_string(ReqSequenceNumber), 20);

        uint16_t pLen = 47;
        std::vector<uint8_t> packet(pLen + 2);

        // Length (2 bytes in network byte order)
        auto lenBytes = SoupBinUtil::ToNetworkOrder(pLen);
        packet[0] = lenBytes[0];
        packet[1] = lenBytes[1];

        // Message type
        packet[2] = 'L';

        // Username
        std::memcpy(packet.data() + 3, un.c_str(), 6);

        // Password
        std::memcpy(packet.data() + 9, pw.c_str(), 10);

        // Session
        std::memcpy(packet.data() + 19, ses.c_str(), 10);

        // Sequence number
        std::memcpy(packet.data() + 29, sq.c_str(), 20);

        return packet;
    }
};

// Logout Request Message
class LogoutRequest {
public:
    static std::vector<uint8_t> GetPacket() {
        return {0x00, 0x01, 'O'};  // 0x4F = 'O'
    }
};

// HeartBeat Out Message
class HeartBeatOut {
public:
    static std::vector<uint8_t> GetPacket() {
        return {0x00, 0x01, 'R'};  // 0x52 = 'R'
    }
};

// Login Accept Message
class LoginAccept {
public:
    std::string Session;
    uint64_t SequenceNumber;

    LoginAccept() : Session(""), SequenceNumber(0) {}
    LoginAccept(const std::string& session, uint64_t seqNo)
        : Session(session), SequenceNumber(seqNo) {}
};

// Debug Message
class DebugPacket {
private:
    std::string text;

public:
    DebugPacket(const std::string& text) : text(text) {}

    std::vector<uint8_t> GetPacket() const {
        // Convert text to bytes
        std::vector<uint8_t> textBytes(text.begin(), text.end());
        
        // Create packet with header
        std::vector<uint8_t> packet(3 + textBytes.size());
        
        // Length bytes (2 bytes) + message type (1 byte)
        uint16_t messageLength = textBytes.size() + 1; // +1 for message type
        auto lenBytes = SoupBinUtil::ToNetworkOrder(messageLength);
        packet[0] = lenBytes[0];
        packet[1] = lenBytes[1];
        packet[2] = '+'; // Debug message type
        
        // Copy text data
        std::memcpy(packet.data() + 3, textBytes.data(), textBytes.size());
        
        return packet;
    }
};

#endif // SOUP_MESSAGES_H