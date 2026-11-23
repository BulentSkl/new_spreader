#pragma once

#include <IGatewaySerializable.hpp>
#include <spreadgw_generated.h>

class TimeMessage : public IGatewaySerializable
{
    private:
    int32_t second;
public:
    TimeMessage(int32_t second)
        : second(second)
    {
    }

    std::vector<uint8_t> serialize() const override
    {
        flatbuffers::FlatBufferBuilder fbbuilder(1024);
        auto tm_offset = spreadgw::CreateMarketTime(fbbuilder, second);

        spreadgw::EnvelopeBuilder env_builder(fbbuilder);
        env_builder.add_id(1); // message ID
        env_builder.add_timestamp(std::chrono::duration_cast<std::chrono::milliseconds>(
                                      std::chrono::system_clock::now().time_since_epoch())
                                      .count());
        env_builder.add_content_type(spreadgw::MessageContent_MarketTime);
        env_builder.add_content(tm_offset.Union());
        auto envelope_offset = env_builder.Finish();

        fbbuilder.Finish(envelope_offset); // root_type Envelope
        uint8_t *buf = fbbuilder.GetBufferPointer();
        size_t size = fbbuilder.GetSize();
        return std::vector<uint8_t>(buf, buf + size);
    }
};