#pragma once

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <nlohmann/json.hpp>

#include "BaseBot.hpp"
#include "IGatewaySerializable.hpp"
#include "IndexCalculator.hpp"
#include "OrderBookObserver.h"
#include "bots/IndexArbMath.hpp"
#include "bots/parameters/idx_parameter.hpp"

// Endeks arbitraj botu (IDX): vadeli endeks short + endeks hisse sepeti long.
//
// - Açılış: vadeli_bid − endeks_ask ≥ open_basis → batch kadar vadeli satış + sepet alışı.
//   Kapanış: vadeli_ask − endeks_bid ≤ close_basis → batch kadar vadeli alış + eldeki hisselerden
//   orantılı satış (son partide hepsi). Endeksin o taraftaki değeri gerçekleşebilir olmalı
//   (bileşenlerin hepsinde gerçek kotasyon), vadeli ve hisse kitapları sürekli işlemde olmalı.
// - Emirler IOC, aktif fiyat ± ticks kademe (tavan/taban ile sınırlı); bir partinin bütün bacakları
//   aynı anda gider. Dolmayan kısım için, önceki turun bütün emirleri sonuçlandıktan sonra güncel
//   fiyattan yeni tur gönderilir; max_retries turda tamamlanamazsa bot duraklar (pause).
// - Bot yalnızca kendi emirlerinin gerçekleşmelerini (defter) bilir: satış hiçbir zaman eldekini aşmaz;
//   vadeli hiçbir zaman long'a dönmez. Başka botun/vadenin hissesine dokunulmaz.
// - Engine restart'ında DB'den (bots + bist_executions) pozisyonlarıyla geri kurulur ve durdurulmuş gelir.
// - dry_run: emir gönderilmez, dolum anlık bid/ask'ten simüle edilir; defter rapordan geri kurulur.
//
// Thread'ler: kitap/endeks bildirimleri (partition thread'leri, try_lock), OUCH yanıtları, ana döngü
// Tick'i (1 ms) ve gateway komutları. Bütün durum mutex_ altında.
class IndexArbBot : public BaseBot,
                    public IOrderBookObserver,
                    public IGatewaySerializable,
                    public std::enable_shared_from_this<IndexArbBot>
{
public:
    static constexpr char kJobType = 'I';
    static constexpr const char *kTypeName = "IDX";
    static constexpr const char *kTokenPrefix = "IW";

    // DB'deki aktif IDX botlarını geri kurar (durdurulmuş halde). Açılışta, OUCH bağlanmadan önce.
    static size_t RestoreAll();

    void Create(const long id, const long account_id, const std::string &name, const std::string &owner,
                const std::string &parameter_str, const std::string &report_str) override;
    void Update(const std::string &status, const std::string &parameter_str) override;

    // Yeni oluşturulan bot Start()'ta çalışır duruma mı geçsin (job status "start")
    void SetStartRunning(bool run) { start_running_ = run; }
    // Rapor + DB'den defteri geri kurar (Create'ten sonra, Start'tan önce)
    void RestoreState(const std::string &report_str);

    long GetID() const override { return id_; }
    BotType GetType() const override { return BotType::IDX; }
    long GetAccountID() const override { return account_id_; }
    std::string GetStatus() const override;
    std::string GetName() const override { return name_; }
    std::string GetOwner() const override { return owner_; }

    void HandleAccepted(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;
    void HandleCanceled(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;
    void HandleExecution(const OrderTokenInfo &tokinfo, const std::shared_ptr<exch_order> &order,
                         const std::shared_ptr<exch_execution> &transaction) override;
    void HandleReplaced(const OrderTokenInfo, std::shared_ptr<exch_order>) override {}
    void HandleReplaceRejected(const OrderTokenInfo, std::shared_ptr<exch_order>) override {}
    void HandleOrderRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;
    void HandleBookStateChanged(int64_t bookID, const std::string &newState) override;

    void NotifyOrderBookUpdate(uint64_t order_book_id, uint8_t change_type) override;
    void Tick() override;

    void Start() override;
    void Stop() override;

    std::vector<uint8_t> serialize() const override;

    // Rapor (JSON) — serialize ve testler için
    nlohmann::json Report() const;

    // Emir gönderimi yerine geçen fonksiyon (testler / simülasyon). Tanımlıysa OUCH ve hesap
    // bağlantıları kullanılmaz. Gönderilen emri döndürmeli; yanıtlar Handle* ile beslenir.
    using OrderSender = std::function<std::shared_ptr<exch_order>(const OrderBook &book, bool fut, bool buy, int64_t qty,
                                                                  uint32_t price, const std::string &token)>;
    void SetOrderSender(OrderSender s)
    {
        std::lock_guard<std::mutex> lk(mutex_);
        sender_ = std::move(s);
    }

private:
    using Clock = std::chrono::steady_clock;

    struct Position
    {
        int64_t qty = 0;     // + long, − short
        double avg = 0;      // açık pozisyon ortalama fiyatı
        double realized = 0; // TL
        void Fill(int64_t signed_qty, double price, double mult);
    };

    struct Stock
    {
        uint64_t book_id = 0;
        std::string code;
        std::shared_ptr<OrderBook> book;
        int64_t shares = 0; // endeksteki pay adedi (endeksten çıktıysa 0; elde varsa satılabilir)
        bool continuous = false;
        Position pos;
    };

    struct Plan
    {
        bool open = true;
        int64_t contracts = 0;  // partinin kontrat sayısı
        int64_t fut_target = 0; // hedef vadeli pozisyonu (≤ 0)
        std::unordered_map<uint64_t, int64_t> stock_target;
        int rounds = 0;
        double basis = 0;
        Clock::time_point last_round{};
    };

    struct InFlight
    {
        std::shared_ptr<exch_order> order;
        bool fut = false;
        uint64_t book_id = 0;
        bool buy = false;
        int64_t qty = 0;
        int64_t filled = 0;
        std::unordered_set<uint64_t> matches;
        Clock::time_point sent{};
        bool timeout_warned = false;
    };

    struct OrderReq
    {
        bool fut;
        uint64_t book_id;
        std::shared_ptr<OrderBook> book;
        bool buy;
        int64_t qty;
    };

    bool AttachLocked();
    void DetachLocked();
    void RefreshCompositionLocked(bool force);
    void UpdateExpiryLocked();
    bool CloseOnlyLocked() const { return params_.close_only || auto_close_only_; }
    bool FlatLocked() const;
    void EvaluateLocked(Clock::time_point now);
    void ContinuePlanLocked(Clock::time_point now);
    bool PlanCompleteLocked() const;
    void SendRoundLocked(Clock::time_point now);
    bool SendOneLocked(const OrderReq &r);
    void ApplyFillLocked(bool fut, uint64_t book_id, bool buy, int64_t qty, double price);
    uint32_t NextOrderNoLocked();
    void PauseLocked(const std::string &reason);
    void ApplyParamsLocked(const std::string &parameter_str);
    nlohmann::json ReportLocked() const;
    void MarkPublish() { publish_dirty_ = true; }

    long id_ = 0;
    long account_id_ = 0;
    std::string name_, owner_;

    mutable std::mutex mutex_;
    std::string status_ = BotStatus::Paused;
    std::string reason_;
    idx_parameter params_;
    bool params_valid_ = false;
    bool start_running_ = false;
    bool restore_failed_ = false;
    std::string initial_report_;

    std::shared_ptr<Account> account_;
    OrderSender sender_;
    std::shared_ptr<OrderBook> fut_book_;
    std::shared_ptr<IndexCalculator> index_;
    bool subscribed_ = false;
    bool fut_continuous_ = false;
    uint64_t comp_version_ = ~0ull;
    double divisor_ = 0;

    Position fut_;
    std::unordered_map<uint64_t, Stock> stocks_;
    std::optional<Plan> plan_;
    std::unordered_map<const exch_order *, InFlight> inflight_;

    uint32_t order_seq_ = 0;
    uint32_t seq_date_ = 0;
    int64_t batches_open_ = 0, batches_close_ = 0;

    bool auto_close_only_ = false;
    int days_to_expiry_ = INT32_MIN;
    uint32_t expiry_checked_date_ = 0;

    double last_open_basis_ = NAN, last_close_basis_ = NAN;
    double last_index_bid_ = 0, last_index_ask_ = 0, last_fut_bid_ = 0, last_fut_ask_ = 0;

    Clock::time_point last_batch_end_{};
    Clock::time_point last_publish_{};
    Clock::time_point last_expiry_check_{};
    bool publish_dirty_ = true;
};
