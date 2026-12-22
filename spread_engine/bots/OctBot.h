#pragma once

#include <chrono>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>

#include <nlohmann/json.hpp>

#include "BaseBot.hpp"
#include "IGatewaySerializable.hpp"
#include "OrderBookObserver.h"
#include "bots/OctCore.hpp"
#include "bots/parameters/oct_parameter.hpp"

class OrderBook;
class IndexCalculator;

// One-click bracket botu (OCT): tek VİOP kontratında giriş + TP/SL. Bir tıklama = bir bot.
// Strateji OctCore'da (borsadan bağımsız); bu sınıf onu kitaba, OUCH'a ve gateway'e bağlar.
//
// - Giriş gün emri (TIF 0); Limit: kendi tarafın en iyi fiyatı, Market: karşı fiyat.
// - TP: ortalama gerçekleşme ± tp kademe; SL tetik: long'da alış ≤ ort. − sl kademe (short'ta satış ≥
//   ort. + sl kademe). Tetiklenince çıkış emri karşı fiyata çekilir ve onu izler.
// - Kullanıcı "cancel"/"stop": pozisyon yoksa giriş iptal; varsa çıkış karşı fiyattan (kapat).
//   "realign": bekleyen girişi o anki fiyata çeker (Limit: kendi tarafın en iyisi, Market: karşı fiyat).
// - Pozisyon kapanınca "done", hiç açılmadan biterse "canceled"; ikisinde de BotStore'dan çıkar.
// - Engine restart'ı: borsadaki emirler takip edilemediği için bot "halted" geri kurulur (pozisyon
//   rapordan/gerçekleşmelerden gösterilir), işlem yapmaz; kullanıcı pozisyonu elle yönetir, "cancel" ile kapatır.
// - Endeks tetiği (trigger_index doluysa): bot önce "armed" bekler, giriş göndermez. Sentetik endeks
//   trigger_window_ms içinde vadelinin trigger_ticks kademesi kadar hareket edince (yukarı: endeks bid,
//   aşağı: endeks ask) o yönde giriş açılır ve normal bracket akışı başlar. Tek seferlik.
// - dry_run: emir gönderilmez; emirler kitap fiyatı karşıya geçince kendi fiyatından dolmuş sayılır.
//
// Thread'ler: kitap bildirimleri (try_lock), OUCH yanıtları, ana döngü Tick'i (1 ms), gateway komutları.
class OctBot : public BaseBot,
               public IOrderBookObserver,
               public IGatewaySerializable,
               public std::enable_shared_from_this<OctBot>
{
public:
    static constexpr char kJobType = 'O';
    static constexpr const char *kTypeName = "OCT";
    static constexpr const char *kTokenPrefix = "OW";
    // Job status: bekleyen girişi o anki fiyata çek (cancel/stop: kapat)
    static constexpr const char *kRealign = "realign";

    // DB'deki bitmemiş OCT botlarını "halted" olarak geri kurar. Açılışta, OUCH bağlanmadan önce.
    static size_t RestoreAll();

    void Create(const long id, const long account_id, const std::string &name, const std::string &owner,
                const std::string &parameter_str, const std::string &report_str) override;
    void Update(const std::string &status, const std::string &parameter_str) override;

    long GetID() const override { return id_; }
    BotType GetType() const override { return BotType::OCT; }
    long GetAccountID() const override { return account_id_; }
    std::string GetStatus() const override;
    std::string GetName() const override { return name_; }
    std::string GetOwner() const override { return owner_; }

    void HandleAccepted(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;
    void HandleCanceled(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;
    void HandleExecution(const OrderTokenInfo &tokinfo, const std::shared_ptr<exch_order> &order,
                         const std::shared_ptr<exch_execution> &transaction) override;
    void HandleReplaced(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;
    void HandleReplaceRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;
    void HandleOrderRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;
    void HandleBookStateChanged(int64_t bookID, const std::string &newState) override;

    void NotifyOrderBookUpdate(uint64_t order_book_id, uint8_t change_type) override;
    void Tick() override;

    void Start() override;
    void Stop() override;

    std::vector<uint8_t> serialize() const override;
    nlohmann::json Report() const;

private:
    using Clock = std::chrono::steady_clock;

    struct SimOrder
    {
        bool active = false;
        bool buy = false;
        int64_t leaves = 0;
        uint32_t px = 0;
        int64_t filled = 0;
    };
    enum class SimKind : uint8_t
    {
        Accepted,
        Replaced,
        Canceled,
        Fill
    };
    struct SimEvent
    {
        SimKind kind;
        oct::Role role;
        int64_t qty = 0;
        uint32_t px = 0;
    };

    oct::Actions MakeActionsLocked();
    std::string StartCoreLocked();
    void EvalTriggerLocked(Clock::time_point now);
    double FutTickPointsLocked() const;
    bool SendLocked(oct::Role r, bool buy, int64_t qty, uint32_t px);
    bool ReplaceLocked(oct::Role r, uint32_t px, int64_t total_qty);
    bool CancelLocked(oct::Role r);
    uint32_t NextOrderNoLocked();
    void SimMatchLocked();
    void DrainSimLocked(Clock::time_point now);
    void AfterCoreLocked();
    std::optional<oct::Role> RoleOf(const exch_order *o) const;
    void DetachLocked();
    nlohmann::json ReportLocked() const;
    void MarkPublish() { publish_dirty_ = true; }

    long id_ = 0;
    long account_id_ = 0;
    std::string name_, owner_;

    mutable std::mutex mutex_;
    std::string status_ = BotStatus::Running;
    std::string reason_;
    oct_parameter params_;
    bool params_valid_ = false;
    bool halted_ = false; // restart sonrası: işlem yapmaz
    bool finished_published_ = false;

    std::shared_ptr<Account> account_;
    std::shared_ptr<OrderBook> book_;
    bool subscribed_ = false;
    bool continuous_ = false;
    std::unique_ptr<oct::Core> core_;

    // Endeks tetiği
    std::shared_ptr<IndexCalculator> index_;
    bool index_subscribed_ = false;
    bool armed_ = false;          // tetik bekliyor (core yok)
    bool triggered_ = false;      // tetikten açıldı
    bool restored_armed_ = false; // restart'ta "armed" idi: iptal edilir
    oct::IndexTrigger trigger_;
    double trig_threshold_ = 0;   // puan
    double idx_bid_ = 0, idx_ask_ = 0;
    bool idx_valid_ = false;
    double fired_move_ = 0, fired_idx_ = 0;
    double max_up_ = 0, max_down_ = 0; // kurulumdan beri görülen en büyük pencere hareketi (puan)
    int64_t fired_at_ms_ = 0;

    // Canlı emirler (rol → emir); token değişse de (Replace) nesne aynı kalır
    std::shared_ptr<exch_order> orders_[2];
    // dry-run
    SimOrder sim_[2];
    std::deque<SimEvent> sim_events_;
    std::unordered_set<uint64_t> seen_matches_;

    // halted geri kurulumda gösterilen pozisyon
    int64_t restored_pos_ = 0;
    double restored_avg_ = 0;
    // Geri kurulumda önceki rapordan (TL / gerçek fiyat): K/Z ve giriş/çıkış ortalamaları kaybolmasın
    double restored_realized_ = 0;
    double restored_entry_avg_ = 0;
    double restored_exit_avg_ = 0;

    uint32_t order_seq_ = 0;
    uint32_t last_bid_ = 0, last_ask_ = 0;
    Clock::time_point last_publish_{};
    bool publish_dirty_ = true;
};
