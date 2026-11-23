#pragma once

#include <string>
#include <unordered_map>
#include <thread>
#include <atomic>
#include <queue>

#include "OrderBook.hpp"
#include "mold_udp.hpp"
#include "itch_messages.hpp"
#include "MarketTimeManager.hpp"
#include "TimeMessage.hpp"
#include "spreads/ticket_store.hpp"
#include "bots/BotStore.hpp"

#include <sstream>
#include <iomanip>
#include <ctime>
#include <span>

#include <DSGateway.hpp>
#include <spreadgw_generated.h>
#include <OrderBookStore.hpp>
#include "logger/AsyncMmapLogger.hpp"


struct BuffMoldUdp {
    uint64_t sequence_number;
    std::vector<uint8_t> payload;
};

// Geçici mesaj saklama için struct
struct BufferedMessage
{
    BuffMoldUdp message;
    BufferedMessage(const BuffMoldUdp& msg) : message(msg) {}
};

class Partition
{
public:
    Partition(const std::string &partName, const int coreId)
        : partitionName(partName), running(false), fbbuilder(1024)
    {
          auto now = std::chrono::system_clock::now();
        auto time_t_now = std::chrono::system_clock::to_time_t(now);
        struct tm timeinfo;
        localtime_r(&time_t_now, &timeinfo);

        char timestamp[32];
        strftime(timestamp, sizeof(timestamp), "%Y%m%d_%H%M", &timeinfo);
        std::string base_dir = "/home/bulent/data/capture/" + std::string(timestamp);

        mmap_logger = std::make_unique<AsyncMmapLogger>(
            base_dir, partitionName, 256 * 1024 * 1024);
    }
    Partition() : partitionName("partName"), running(false), fbbuilder(1024) {}

    ~Partition()
    {
    }    

    void setReady(const uint64_t &seqNum)
    {
        auto books = orderBookStore.GetBooksByPartitionName(partitionName);
        if (books.empty())
        {
            std::cerr << "No order books found for partition: " << partitionName << std::endl;
            app_logger->error("No order books found for partition: {}", partitionName);
            return;
        }
        for (auto &book : books)
        {
            book->Ready = true;
            book->SaveTickSizesToDB();
        }
        startSeqNum = seqNum;
        
        // Geçici saklanan mesajları işle
        processBufferedMessages();
    }

    void AddSnapshotOrder(const IMAddOrder &addOrderMsg)
    {
        auto book = orderBookStore.GetBookByID(addOrderMsg.OrderBookID);
        if (book)
        {
            book->AddOrder(addOrderMsg.OrderID, 1, addOrderMsg.Side, addOrderMsg.Price, addOrderMsg.GetQuantity(), 
                addOrderMsg.GetRankingTime(), addOrderMsg.GetRankSeqNum(), addOrderMsg.GetTimeStamp());
        }
    }

    std::string GetPartitionName() const
    {
        return partitionName;
    }

    void feed(const uint8_t* data, size_t length)
    {
        
        std::span<MoldUDP64Message> message_span(messages.begin(), messages.end());
          size_t count = 0;
        parser.parse_packet(data, length, message_span, count);
        if (count > max_msg_count)
        {
            max_msg_count = count;
           // app_logger->info("New max messages in a packet: {}, {}", max_msg_count, partitionName);
        }

        if (startSeqNum > 0)
        {
            // Normal işlem - ready durumda
            for (size_t i = 0; i < count; ++i)
            {
                const auto &m = messages[i];
                if (m.sequence_number >= startSeqNum)
                {
                    parse_itch_message(&m);
                }
            }
        }
        else
        {
            // Ready değil - mesajları geçici olarak sakla
            for (size_t i = 0; i < count; ++i)
            { 
                const auto &m = messages[i];
                bufferedMessages.emplace( BuffMoldUdp {m.sequence_number, std::vector<uint8_t>(m.payload.begin(), m.payload.end())});
            }
        }

             mmap_logger->write(data, length);
    }

private:
    std::string partitionName;
    int core_id;
    std::atomic<bool> running;
    std::thread workerThread;
    MoldUDP64Parser parser;
    ulong startSeqNum = 0;
    flatbuffers::FlatBufferBuilder fbbuilder;
    OrderBookStore &orderBookStore = OrderBookStore::GetInstance();
    uint16_t max_msg_count = 0;
    std::array<MoldUDP64Message, 512> messages;
    std::unique_ptr<AsyncMmapLogger> mmap_logger;

    // Geçici mesaj saklama için queue
    std::queue<BufferedMessage> bufferedMessages;

    void processBufferedMessages()
    {
        // Geçici saklanan mesajları işle
        while (!bufferedMessages.empty())
        {
            const auto& bufferedMsg = bufferedMessages.front();
            if (bufferedMsg.message.sequence_number >= startSeqNum)
            {
                const auto msg = MoldUDP64Message {
                    bufferedMsg.message.sequence_number,
                    std::span<const uint8_t>(bufferedMsg.message.payload.data(), bufferedMsg.message.payload.size())
                };
                parse_itch_message(&msg);
            }
            bufferedMessages.pop();
        }
    }

    int64_t to_scaled(double val)
    {
        return static_cast<int64_t>(val * 1000);
    }

    std::vector<uint8_t> build_market_time(int32_t second)
    {
        fbbuilder.Clear();
        auto tm_offset = spreadgw::CreateMarketTime(
            fbbuilder,
            second);

        spreadgw::EnvelopeBuilder env_builder(fbbuilder);
        env_builder.add_id(1);
        env_builder.add_timestamp(std::chrono::duration_cast<std::chrono::milliseconds>(
                                      std::chrono::system_clock::now().time_since_epoch())
                                      .count());
        env_builder.add_content_type(spreadgw::MessageContent_MarketTime);
        env_builder.add_content(tm_offset.Union());
        auto envelope_offset = env_builder.Finish();

        fbbuilder.Finish(envelope_offset);

        uint8_t *buf = fbbuilder.GetBufferPointer();
        size_t size = fbbuilder.GetSize();
        return std::vector<uint8_t>(buf, buf + size);
    }

    void parse_itch_message(const MoldUDP64Message *msg)
    {
        char msgType = msg->payload[0];
        bool bid_ask_changed = false;
        std::shared_ptr<OrderBook> book;

        if (!needParse(msg->payload, msgType))
            return;

        if (msgType == AddOrder)
        {
            IMAddOrder addOrderMsg(msg->payload.data()+1);
            book = orderBookStore.GetBookByID(addOrderMsg.OrderBookID);
            if (book)
            {
                bid_ask_changed = book->AddOrder(addOrderMsg.OrderID, 1, addOrderMsg.Side, addOrderMsg.Price,
                     addOrderMsg.GetQuantity(), addOrderMsg.GetRankingTime(), addOrderMsg.GetRankSeqNum(), addOrderMsg.GetTimeStamp());
            }
        }
        else if (msgType == OrderDelete)
        {
          IMDeleteOrder orderDeleteMsg(msg->payload.data() + 1);
            book = orderBookStore.GetBookByID(orderDeleteMsg.OrderBookID);
            if (book)
                bid_ask_changed = book->DeleteOrder(orderDeleteMsg.OrderID, orderDeleteMsg.Side);
        }
        else if (msgType == OrderExecuted)
        {
            IMOrderExecuted orderExecutedMsg (msg->payload.data() + 1);
            book = orderBookStore.GetBookByID(orderExecutedMsg.OrderBookID);
            if (book)
                bid_ask_changed = book->ExecuteOrder(orderExecutedMsg.Side, orderExecutedMsg.OrderID, orderExecutedMsg.Quantity);
        }
        else if (msgType == OrderBookState)
        {
            IMOrderBookState bookState(msg->payload.data() + 1);
            book = orderBookStore.GetBookByID(bookState.OrderBookID);
            if (book != nullptr)
            {
                book->State = std::string(bookState.StateName.data(), 20);
                TicketStore::Instance().HandleBookStateChange(book->OrderBookID, book->getState());
                BotStore::Instance().HandleBookStateChange(book->OrderBookID, book->getState());
            }
        }
        else if (msgType == OrderbookFlush)
        {
            IMOrderbookFlush book_flush (msg->payload.data() + 1);
            book = orderBookStore.GetBookByID(book_flush.OrderBookID);
            if (book)
                book->Clear();
        }
        else if (msgType == Time)
        {
            IMTime timeMsg (msg->payload.data() + 1);
            if (MarketTimeManager::instance().UpdateTime(timeMsg.second))
            {
              //  std::cout << "Market time updated: " << timeMsg.second << " seconds" << std::endl;
                auto tmsg = std::make_shared<TimeMessage>(timeMsg.second);
                auto &gateway = DSGateway::instance();
                gateway.send_object(tmsg);
            }
        }
        else if (msgType == ShortSellStatus)
        {
            IMShortSellStatus shortSellStatusMsg(msg->payload.data() + 1);
            book = orderBookStore.GetBookByID(shortSellStatusMsg.OrderBookID);
            if (book)
                book->ShortSellRestriction = shortSellStatusMsg.Restriction;
        }

        if (bid_ask_changed)
        {
            if (!book->Sym.empty())
            {
                std::shared_ptr<IGatewaySerializable> base_ptr = book;
                DSGateway::instance().send_object(base_ptr);
            }
        }
    }
};