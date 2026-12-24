// SoupBinTCPClient.hpp - Updated header
#ifndef OUCH_CLIENT_H
#define OUCH_CLIENT_H

#include <string>
#include <vector>
#include <functional>
#include <chrono>
#include <atomic>
#include <span>
#include <unordered_set>
#include <optional>
#include <rte_ethdev.h>
#include <rte_mbuf.h>
#include <rte_ether.h>
#include <rte_ip.h>
#include <rte_udp.h>
#include <rte_spinlock.h>
#include <rte_flow.h>

#include "OMOrderAccepted.hpp"
#include "OMOrderExecuted.hpp"
#include "OMOrderCanceled.hpp"
#include "OMOrderRejected.hpp"
#include "OMOrderReplaced.hpp"
#include "SMEnterOrder.hpp"
#include "SMReplaceOrder.hpp"
#include "SMCancelOrderByOrderID.hpp"
#include "SMCancelOrderByToken.hpp"
#include <deque>
#include "ankerl/unordered_dense.h"
#include "logger/Logger.hpp"
#include "logger/BinaryLogger.hpp"
#include "moodycamel/concurrentqueue.h"
#include "spreads/OrderTokenManager.hpp"
#include "ouch_client/sequence_map.hpp"
#include "ouch_client/exch_order.hpp"
#include "ouch_client/exch_execution.hpp"
#include "ouch_client/ring_buffer.hpp"
#include "utils.hpp"

#define MAX_EVENTS 512

class SoupBinPacketBuffer;

// Event argument classes
class SeqMessageEvArgs
{
public:
    uint32_t SeqNumber;
    std::vector<uint8_t> Message;
    SeqMessageEvArgs(uint32_t seq, const uint8_t *msg, size_t length);
};

class UnSeqMessageEvArgs
{
public:
    std::vector<uint8_t> Message;
    UnSeqMessageEvArgs(const uint8_t *msg, size_t length);
};

class OuchClient
{
public:
    enum class ReadMode
    {
        RAW_SOCKET,   // mellanox yoksa
        NORMAL_SOCKET // Normal TCP recv (VMA - Mellanox için)
    };

    OuchClient(
        uint8_t core_id,
        int64_t account_id,
        std::string client_name,
        std::string host,
        int port,
        std::string user_name,
        std::string password,
        std::string account_no,
        std::string afk,
        uint8_t client_category,
        bool is_derivative = false,
        ReadMode mode = ReadMode::NORMAL_SOCKET); 

    ~OuchClient();

    // Event callbacks
    using SeqMessageCallback = std::function<void(const SeqMessageEvArgs &)>;
    using UnSeqMessageCallback = std::function<void(const UnSeqMessageEvArgs &)>;

    // Properties
    std::string ClientName;
    std::string RemoteAddress;
    int Port{0};
    std::string UserName;
    std::string Password;
    std::string AccountNo;
    std::string AFK;
    uint8_t ClientCategory;
    int64_t _account_id;
    bool EnableTrace{true};
    bool LogRawData{false};

    // Getters
    int BytesReceived() const { return byte_received; }
    bool Connected() const { return _connected.load(); }
    bool IsCompleted() const { return _completed.load(); }
    bool IsStopped() const { return _stopped.load(); }

    // Event handlers
    void SetSeqMessageHandler(SeqMessageCallback callback) { OnSeqMessageReceived = callback; }
    void SetUnSeqMessageHandler(UnSeqMessageCallback callback) { OnUnSeqMessageReceived = callback; }

    // Main methods - all non-blocking
    bool Start();
    void Run(); // Call this from main loop
    void Stop();
    void SendDataUnsequenced(const std::vector<uint8_t> &data);
    // Header'ı zaten yazılmış paketi doğrudan sokete verir; ara buffer/vector yok.
    void SendPacketDirect(const uint8_t *packet, size_t packet_len);
    void CheckHeartbeat(std::chrono::time_point<std::chrono::steady_clock> curTime);
    // void FeedRawData(std::span<const uint8_t> data);

    void SendAsync(const std::vector<uint8_t> &data);
    void FlushPendingSends(); // only from ff_run thread

    void CancelOrderByToken(const std::string &token);
    void CancelOrderByOrderID(const uint64_t &order_id);
    void EnqueueRawPacket(std::vector<uint8_t> &&data);
    void ReplaceOrder(
        const std::string &existing_token,
        const std::string &new_token,
        const uint32_t price,
        const int64_t quantity);

    std::shared_ptr<exch_order> SendOrder(
        const uint32_t order_book_id,
        const int64_t ticket_id,
        const int64_t quantity,
        const uint32_t price,
        const std::string &token,
        const std::string &side,
        const std::string &symbol,
        const std::string &customer_info,
        const uint8_t time_in_force,
        const double price_multiplier,
        const int32_t contract_size);

    std::pair<std::vector<uint8_t>, std::shared_ptr<exch_order>>
    PrepareOrder(
        const uint32_t order_book_id,
        const int64_t ticket_id,
        const int64_t quantity,
        const uint32_t price,
        const std::string &token,
        const std::string &side,
        const std::string &symbol,
        const std::string &customer_info,
        const uint8_t time_in_force,
        const double price_multiplier,
        const int32_t contract_size);

    // --- restart mutabakati -------------------------------------------------
    // DB'den geri kurulmus bir emri token tablosuna koyar. Bunsuz, yeniden
    // baslatmadan once gonderilmis emirlere ait Accepted/Executed/Canceled
    // mesajlari "Order not found in exch_orders" deyip dusuruluyor.
    // Yalnizca acilista, OUCH baglantisi kurulmadan once cagrilir.
    void RestoreOrder(const std::shared_ptr<exch_order> &order);

    // Login kabul edildi mi? Replay bundan sonra akmaya baslar.
    bool LoginAccepted() const { return _login_accepted.load(std::memory_order_relaxed); }

    // Login'den bu yana gelen son sequenced mesajin uzerinden gecen sure.
    // Replay'in bittigini anlamak icin kullaniliyor: SoupBinTCP akisin
    // sonunu ayrica bildirmiyor, o yuzden "bir sure sessizlik" tek isaret.
    std::chrono::milliseconds SinceLastSequencedMessage() const;

    bool SendPreparedOrder(const std::vector<uint8_t> packet, std::shared_ptr<exch_order> order);
    void ProcessBuffer();
private:
    // Connection state
    int _socket{-1};
    int _epfd{-1};
    bool _is_derivative{false};
  std::string _channel;
    std::unique_ptr<sequence_map> sequence;
    RingBuffer _ring_buffer{1024 * 1024}; // 1 MB ring buffer for incoming data
    // Flat tablo: lookup ve insert'te dugum takibi/allocation yok.
    // erase() swap-remove yapar; iterator saklamiyoruz, sorun degil.
    ankerl::unordered_dense::map<std::string, std::shared_ptr<exch_order>> exch_orders;

    // Terminal hale gelen (dolmus/iptal/red) emirler exch_orders'tan hemen
    // silinmiyor: iptal ile fill yarissa ya da borsa gec bir mesaj gonderse
    // token'in hala bulunabilmesi gerekiyor. Bunun yerine bir bekleme kuyruguna
    // alinip kRetireGraceNs kadar sonra siliniyor. Aksi halde map butun seans
    // boyunca buyuyor ve lookup/insert maliyeti surekli artiyordu
    // (olculdu: emir basina 700 -> 1130 cycle, tek kosuda).
    static constexpr uint64_t kRetireGraceNs = 60ULL * 1000 * 1000 * 1000; // 60 sn
    std::deque<std::pair<std::string, uint64_t>> retire_queue_; // token, steady_clock ns
    void RetireOrder(const std::string &token);                 // orders_mutex_ ALINMADAN cagrilir
    void PurgeRetiredOrders();                                  // orders_mutex_ TUTULURKEN cagrilir

    struct PendingReplace
    {
        std::string ExistingToken;
        int64_t Quantity;
    };
    std::unordered_map<std::string, PendingReplace> replace_requests;
    std::unordered_set<std::string> cancel_requests;

    // Açığa satış / uptick red kodları (-420395, -420613) için sessiz reprice-retry.
    static constexpr int32_t REJ_SHORTSELL_LAST_PRICE = -420395;
    static constexpr int32_t REJ_SHORTSELL_UPTICK = -420613;
    static constexpr int SHORTSELL_REPRICE_MAX_ATTEMPTS = 5;
    std::unordered_map<std::string, int> reprice_retry_count_;

    mutable std::mutex rep_token_mtx_;
    mutable std::mutex ord_token_mtx_;
    std::mutex orders_mutex_;
    std::unique_ptr<Logger> logger;
    std::unique_ptr<BinaryLogger> binary_logger;
    // std::string _ringName;
    //  rte_ring *_ring = nullptr;
    uint8_t _cpu_core;
    std::atomic<bool> _stopped{true};
    std::atomic<bool> _completed{false};
    std::atomic<bool> _connected{false};
    std::atomic<bool> _login_sent{false};
    std::atomic<bool> _login_accepted{false};
    // steady_clock ns; login kabulunde ve her sequenced mesajda guncellenir.
    std::atomic<int64_t> _last_seq_msg_ns{0};

    // Timing
    std::chrono::steady_clock::time_point _deadline;
    std::chrono::steady_clock::time_point _last_hb_sent;
    std::chrono::steady_clock::time_point _last_hb_received;
    std::chrono::steady_clock::time_point _prev_hb_received;

    std::chrono::steady_clock::time_point _last_receive_time;

    moodycamel::ConcurrentQueue<std::vector<uint8_t>> messageQueue;

    ReadMode _read_mode;

    // Protocol state
    // uint32_t _last_seq_num{0};
    // uint64_t _start_seq{1};
    std::atomic<int> byte_received{0};
    std::string _session;

    // Buffer management
    /*std::vector<uint8_t> _receive_buffer;
    std::vector<uint8_t> _total_buffer;*/

    // Event callbacks
    SeqMessageCallback OnSeqMessageReceived;
    UnSeqMessageCallback OnUnSeqMessageReceived;

    std::thread _reader_thread;
    std::thread _parser_thread;

    std::atomic<bool> _reader_running;
    std::mutex _recv_mutex;

    // Non-blocking state machine methods
    void InitializeConnection();
    void CheckConnection();
    void SendLogin();

    void CleanupConnection();

    // Message processing
    void ProcessAvailableMessages();
    void ProcessSingleMessage(std::span<const uint8_t> msgData);
    void ProcessMessage(char msg_type, std::span<const uint8_t> payload);

    // Message parsers
    void ParseLoginAccept(std::span<const uint8_t> msg);
    void ParseLoginReject(std::span<const uint8_t> msg);
    void ParseEndOfSession(std::span<const uint8_t> msg);
    void ParseSequencedMessage(std::span<const uint8_t> msg);
    void ParseUnSequencedMessage(std::span<const uint8_t> msg);

    void HandleOrderAccepted(const OMOrderAccepted &msg);
    void HandleOrderReplaced(const OMOrderReplaced &msg);
    void HandleOrderExecuted(const OMOrderExecuted &msg);
    // Ticket'ı/botu bulunamayan gerçekleşme: emir güncellenir, işlem gateway'e (DB + pozisyon) gider.
    void HandleOrphanExecution(const OrderTokenInfo &token, const OMOrderExecuted &msg);
    void HandleOrderRejected(const OMOrderRejected &msg);
    void HandleOrderCanceled(const OMOrderCanceled &msg);

    void HandleNewOrderRejected(OrderTokenInfo token, std::shared_ptr<exch_order> order, int32_t reject_code);
    void HandleReplaceRejected(OrderTokenInfo token, const OMOrderRejected &rej_msg);

    // Açığa satış (short sell) uptick red kodları için: son işlem fiyatı + 1 tick hedefini hesaplar,
    // uygunsa (kod eşleşiyor, deneme limiti dolmamış, son işlem fiyatı biliniyor) döner ve deneme sayacını artırır.
    std::optional<uint32_t> TryGetShortSellRepriceTarget(const std::string &orig_token, uint32_t order_book_id, int32_t reject_code);
    std::string GenerateRetryToken(const OrderTokenInfo &info);
    void ResendOrderWithNewPrice(std::shared_ptr<exch_order> order, const std::string &new_token, uint32_t new_price);

    void ReaderLoop();
    void ParserLoop();
    void read_data_lazy();
    std::shared_ptr<exch_order> UpdateToken(const std::string &old_token, const std::string &new_token);

    // Utility methods
    void SendHeartbeat();
    std::vector<uint8_t> CreateLoginRequest(uint64_t startSeq) const;
    void Trace(const std::string &message);
};

#endif // OUCH_CLIENT_H
