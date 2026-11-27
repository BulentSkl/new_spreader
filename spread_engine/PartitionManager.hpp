#pragma once

#include <string>
#include <unordered_map>
#include <thread>
#include <atomic>
// #include <boost/lockfree/spsc_queue.hpp>
#include "rigtorp/SPSCQueue.h"

#include "OrderBook.hpp"
#include "mold_udp.hpp"
#include "itch_messages.hpp"
#include "MarketTimeManager.hpp"
#include "TimeMessage.hpp"

#include <sstream>
#include <iomanip>
#include <ctime>
#include <span>
#include "spreads/ticket_store.hpp"
#include "bots/BotStore.hpp"
#include <DSGateway.hpp>
#include <spreadgw_generated.h>
#include <OrderBookStore.hpp>
#include "ankerl/unordered_dense.h"
 
#include "logger/AsyncMmapLogger.hpp"
#include "app_config.hpp"
 
// #include <immintrin.h> // Modern SSE/AVX komutları için

struct RawMessage
{
    std::vector<uint8_t> data;
    size_t length;
};

struct BufferedPacket
{
    std::vector<uint8_t> data;
    uint16_t len;

    BufferedPacket(uint8_t *payload, uint16_t length)
        : data(payload, payload + length), len(length) {}
};

class PartitionManager
{
public:
    PartitionManager(const std::string &partName, const int mcastPort,
                     const CaptureConfig &capture = {})
        : partitionName(partName), mcast_port(mcastPort), running(false), fbbuilder(1024)
    {
        // Multicast capture config'den açıksa mmap logger oluşturulur; kapalıysa
        // nullptr kalır ve hot path'te sadece tek bir (tahmin edilen) branch maliyeti olur.
        if (capture.multicast)
        {
            mmap_logger = std::make_unique<AsyncMmapLogger>(
                captureSessionDir(capture), partitionName, capture.mmap_size_mb * 1024 * 1024,
                capture.cpu_core_id);
            std::cout << "Multicast capture enabled for " << partitionName
                      << " -> " << captureSessionDir(capture) << std::endl;
        }
    }
    PartitionManager() : partitionName("partName"), core_id(1), running(false) {}

    ~PartitionManager()
    {
    }
    int GetPort() const { return mcast_port; }

    void processPacket(uint8_t *payload, uint16_t len, bool logPacket = true)
    {
        diag_packets_.fetch_add(1, std::memory_order_relaxed);
        // Eğer henüz snapshot yüklenmemişse (startSeqNum == 0), buffer'a ekle
        if (unlikely(startSeqNum == 0))
        {
            diag_buffered_.fetch_add(1, std::memory_order_relaxed);
            buffered_packets_.emplace_back(payload, len);
            //  std::cout << "buffering\n";
            if (unlikely(mmap_logger != nullptr) && logPacket)
                mmap_logger->write(payload, len);
            return;
        }

        // İlk kez startSeqNum set edildiğinde, buffer'daki paketleri işle
        if (unlikely(!buffered_packets_.empty()))
        // if (!buffered_packets_.empty())
        {
            std::cout << "Processing " << buffered_packets_.size()
                      << " buffered packets (seqNum >= " << startSeqNum << ")" << std::endl;

            for (auto &buffered : buffered_packets_)
            {
                processPacketInternal(buffered.data.data(), buffered.len, false);
            }

            buffered_packets_.clear();
            buffered_packets_.shrink_to_fit(); // Memory'yi serbest bırak
            std::cout << "Buffered packets processed and cleared" << std::endl;
        }

        // Şu anki paketi işle
        processPacketInternal(payload, len, logPacket);
    }

    void ProcessMoldFromBinaryFile(const std::string &fileName)
    {
        // 1) Tüm dosyayı memory'e yükle
        auto t_load_start = std::chrono::high_resolution_clock::now();

        std::ifstream in(fileName, std::ios::binary | std::ios::ate);
        if (!in.is_open())
        {
            std::cerr << "Failed to open file: " << fileName << std::endl;
            return;
        }

        std::streamsize fileSize = in.tellg();
        in.seekg(0, std::ios::beg);

        std::vector<uint8_t> fileData(fileSize);
        if (!in.read(reinterpret_cast<char *>(fileData.data()), fileSize))
        {
            std::cerr << "Failed to read file" << std::endl;
            return;
        }
        in.close();

        auto t_load_end = std::chrono::high_resolution_clock::now();
        auto load_duration_us = std::chrono::duration_cast<std::chrono::microseconds>(t_load_end - t_load_start).count();

        std::cout << "File loaded: " << fileSize << " bytes in " << load_duration_us << " us\n";

        // 2) Pure parsing performance - timing sadece burada
        auto t_parse_start = std::chrono::high_resolution_clock::now();

        uint64_t packetCount = 0;
        uint64_t totalBytes = 0;

        uint8_t *ptr = fileData.data();
        const uint8_t *end = fileData.data() + fileSize;

        while (ptr + sizeof(uint16_t) <= end)
        {
            // Length oku
            uint16_t len = *reinterpret_cast<const uint16_t *>(ptr);
            ptr += sizeof(uint16_t);

            if (len == 0 || len > 65535 || ptr + len > end)
            {
                std::cerr << "Invalid packet length: " << len << std::endl;
                break;
            }
            packetCount++;
            // Asıl işleme - zero copy, direkt pointer kullan
            processPacketInternal(ptr, len, false);

            ptr += len;
        }

        auto t_parse_end = std::chrono::high_resolution_clock::now();
        auto parse_duration_us = std::chrono::duration_cast<std::chrono::microseconds>(t_parse_end - t_parse_start).count();

        std::cout
            << "Parsing completed\n"
            << "  Packets      : " << packetCount << "\n"
            << "  Bytes        : " << totalBytes << "\n"
            << "  Parse Time   : " << parse_duration_us << " us\n"
            << "  Throughput   : " << (totalBytes * 1000000.0 / parse_duration_us / 1024 / 1024) << " MB/s\n"
            << "  Msg/sec      : " << (packetCount * 1000000.0 / parse_duration_us) << "\n"
            << "  Avg per msg  : " << (parse_duration_us * 1000.0 / packetCount) << " ns\n"
            << "  Add Count    : " << add_count << "\n"
            << "  Delete Count : " << delete_count << "\n"
            << "  Trade Count  : " << trade_count << "\n"
            << "  Exec Count   : " << execute_count << "\n";
    }
    /*void pushMessage(const RawMessage &msg)
    {
        msgQueue_.push(std::move(msg));
    }*/

    void setReady(const uint64_t &seqNum)
    {
        BuildLocalCache();

        auto books = orderBookStore.GetBooksByPartitionName(partitionName);
        if (books.empty())
        {
            std::cerr << "No order books found for partition: " << partitionName << std::endl;
            return;
        }
        for (auto &book : books)
        {
            book->Ready = true;
            book->SaveTickSizesToDB();
            // std::cout << "OrderBook set ready: " << book->Sym << ", ID: " << book->OrderBookID << std::endl;
        }
        startSeqNum = seqNum;
    }

    void AddSnapshotOrder(const IMAddOrder &addOrderMsg)
    {
        auto book = orderBookStore.GetBookByID(addOrderMsg.OrderBookID);
        if (book)
        {
            book->AddOrder(addOrderMsg.OrderID, 1, addOrderMsg.Side, addOrderMsg.Price, addOrderMsg.GetQuantity(),
                           addOrderMsg.GetRankSeqNum(), addOrderMsg.GetRankingTime(), addOrderMsg.GetTimeStamp());
            //  std::cout << "Snapshot Order added: " << addOrderMsg.OrderID << ", BookID: " << addOrderMsg.OrderBookID << std::endl;
        }
    }

    std::string GetPartitionName() const
    {
        return partitionName;
    }

    /// Teşhis: son çağrıdan bu yana sayaçları loglar (main loop'tan periyodik çağrılır).
    void LogDiagnostics()
    {
        auto take = [](std::atomic<uint64_t> &a) { return a.exchange(0, std::memory_order_relaxed); };
        const uint64_t pkts = take(diag_packets_), buf = take(diag_buffered_), msgs = take(diag_msgs_),
                       drop = take(diag_dropped_seq_), unk = take(diag_unknown_ob_), noceil = take(diag_no_ceiling_),
                       chg = take(diag_price_changes_), stray = take(diag_stray_);
        app_logger->info("DIAG {} pkts={} buffered={} msgs={} start_seq={} last_seq={} dropped_seq={} unknown_ob={} no_ceiling={} price_changes={} stray={} books={}",
                         partitionName, pkts, buf, msgs, startSeqNum, diag_last_seq_.load(std::memory_order_relaxed),
                         drop, unk, noceil, chg, stray, local_book_cache_.size());
    }

    /// RX worker bu partition'ın queue'sunda başka porta ait (yanlış yönlenmiş) paket gördüğünde çağırır.
    void AddStray() { diag_stray_.fetch_add(1, std::memory_order_relaxed); }

private:
    // Teşhis sayaçları (paket thread'i yazar, main loop okur/sıfırlar)
    std::atomic<uint64_t> diag_packets_{0}, diag_buffered_{0}, diag_msgs_{0}, diag_dropped_seq_{0},
        diag_unknown_ob_{0}, diag_no_ceiling_{0}, diag_price_changes_{0}, diag_last_seq_{0},
        diag_stray_{0};

    ankerl::unordered_dense::map<uint32_t, OrderBook *> local_book_cache_;

    std::unique_ptr<AsyncMmapLogger> mmap_logger; // capture.multicast kapalıysa nullptr

    std::vector<BufferedPacket> buffered_packets_;

    std::string partitionName;
    int core_id;
    std::atomic<bool> running;
    std::thread workerThread;
    MoldUDP64Parser parser;
    ulong startSeqNum = 0;
    flatbuffers::FlatBufferBuilder fbbuilder;
    OrderBookStore &orderBookStore = OrderBookStore::GetInstance();
    const std::string opening_msg_ = "P_ACILIS_EMIR_TPL";
    const std::string closing_msg_ = "P_KAPANIS_EMIR_TPL";

    bool opening_triggered_ = false;
    int time_sync_count_ = 0;

    // Performans metrikleri
    std::atomic<uint64_t> total_packets_{0};
    std::atomic<uint64_t> total_messages_{0};
    std::atomic<uint64_t> total_bytes_{0};
    std::chrono::steady_clock::time_point start_time_;
    std::chrono::steady_clock::time_point last_report_time_;

    std::array<MoldUDP64Message, 512> messages;

    int add_count = 0;
    int delete_count = 0;
    int execute_count = 0;
    int trade_count = 0;
    int mcast_port = 0;

    int64_t to_scaled(double val)
    {
        return static_cast<int64_t>(val * 1000);
    }

    void BuildLocalCache()
    {
        auto books = orderBookStore.GetBooksByPartitionName(partitionName);
        for (auto &b : books)
            local_book_cache_[b->OrderBookID] = b.get();
    }

    void processPacketInternal(uint8_t *payload, uint16_t len, bool logPacket)
    {
        size_t count = 0;
        parser.parse_packet(payload, len,
                            std::span<MoldUDP64Message>(messages.data(), messages.size()),
                            count);

        for (size_t i = 0; i < count; ++i)
        {
            const uint64_t seq = messages[i].sequence_number;
            diag_msgs_.fetch_add(1, std::memory_order_relaxed);
            if (seq > diag_last_seq_.load(std::memory_order_relaxed))
                diag_last_seq_.store(seq, std::memory_order_relaxed);
            if (seq >= startSeqNum)
            {
                parse_itch_message(&messages[i]);
            }
            else
                diag_dropped_seq_.fetch_add(1, std::memory_order_relaxed);
        }

        if (unlikely(mmap_logger != nullptr) && logPacket)
            mmap_logger->write(payload, len);
    }

   
    std::string getGmtTimestamp()
    {
        using namespace std::chrono;

        auto now = system_clock::now();
        auto us = duration_cast<microseconds>(now.time_since_epoch()) % 1s;
        auto in_time_t = system_clock::to_time_t(now);

        std::ostringstream ss;
        ss << std::put_time(std::gmtime(&in_time_t), "%Y%m%d-%H:%M:%S")
           << "." << std::setw(6) << std::setfill('0') << us.count(); // 6 basamaklı mikrosaniye
        return ss.str();
    }

    void parse_itch_message(const MoldUDP64Message *msg)
    {
        char msgType = msg->payload[0];
        bool bid_ask_changed = false;
        std::shared_ptr<OrderBook> book;

        switch (msgType)
        {
        case AddOrder:
        {
            const uint8_t *p = msg->payload.data() + 1;

            uint32_t obid = __builtin_bswap32(*reinterpret_cast<const uint32_t *>(p + 12));

            auto it = local_book_cache_.find(obid);
            if (it == local_book_cache_.end())
            {
                diag_unknown_ob_.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            OrderBook *book = it->second;
            if (book->GetCeiling() == 0)
                diag_no_ceiling_.fetch_add(1, std::memory_order_relaxed);

            bid_ask_changed = book->AddOrderFromWire(p);
            if (bid_ask_changed)
                diag_price_changes_.fetch_add(1, std::memory_order_relaxed);
            return;
        }

        case OrderDelete:
        {
            const uint8_t *p = msg->payload.data() + 1;

            uint32_t obid = __builtin_bswap32(*reinterpret_cast<const uint32_t *>(p + 12));
            auto it = local_book_cache_.find(obid);
            if (it == local_book_cache_.end())
            {
                diag_unknown_ob_.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            OrderBook *book = it->second;
            bid_ask_changed = book->DeleteOrderFromWire(p);
            if (bid_ask_changed)
                diag_price_changes_.fetch_add(1, std::memory_order_relaxed);
            return;
        }

        case OrderExecuted:
        {
            const uint8_t *p = msg->payload.data() + 1;
            uint32_t obid = __builtin_bswap32(*reinterpret_cast<const uint32_t *>(p + 12));
            auto it = local_book_cache_.find(obid);
            if (it == local_book_cache_.end())
            {
                diag_unknown_ob_.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            OrderBook *book = it->second;
            bid_ask_changed = book->ExecuteOrderFromWire(p);
            if (bid_ask_changed)
                diag_price_changes_.fetch_add(1, std::memory_order_relaxed);
            return;
        }

        case OrderBookState:
        {
              IMOrderBookState bookState (msg->payload.data() + 1);
            auto state = trim(std::string(bookState.StateName.data(), 20));

            // Bilinen book'lar için normal state güncellemesi
            auto it = local_book_cache_.find(bookState.OrderBookID);
            if (it != local_book_cache_.end())
            {
                OrderBook *book = it->second;
                book->State = std::string(bookState.StateName.data(), 20);
                TicketStore::Instance().HandleBookStateChange(book->OrderBookID, book->getState());
                BotStore::Instance().HandleBookStateChange(book->OrderBookID, book->getState());                
            }
 
            return;
        }

        case OrderbookFlush:
        {
            IMOrderbookFlush book_flush (msg->payload.data() + 1);
            auto it = local_book_cache_.find(book_flush.OrderBookID);
            if (it == local_book_cache_.end())
                return;

            OrderBook *book = it->second;
            book->Clear();

            return;
        }

        case Time:
        {
           IMTime timeMsg (msg->payload.data() + 1);
            if (MarketTimeManager::instance().UpdateTime(timeMsg.second))
            {
              //   std::cout << "Market time updated: " << timeMsg.second << " seconds" << std::endl;
                auto tmsg = std::make_shared<TimeMessage>(timeMsg.second);
                auto &gateway = DSGateway::instance();
                gateway.send_object(tmsg);
            }
            return;
        }
        default:
            return;
        }
 
    }
};