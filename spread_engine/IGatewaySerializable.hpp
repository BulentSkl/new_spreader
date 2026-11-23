#pragma once
#include <vector>
struct IGatewaySerializable {
    virtual ~IGatewaySerializable() = default;
    virtual std::vector<uint8_t> serialize() const = 0;
};
