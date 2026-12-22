#pragma once

#include <atomic>
#include <chrono>
#include <cmath>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <flatbuffers/flatbuffers.h>
#include <spreadgw_generated.h>

#include "DSGateway.hpp"
#include "IGatewaySerializable.hpp"
#include "OrderBook.hpp"
#include "OrderBookObserver.h"
#include "OrderBookStore.hpp"
#include "PriceLimitStore.hpp"
#include "postgredb.hpp"
#include "sp_common.hpp"

// Endeks hesabı (indices + indice_stocks):  I = Σ(fiyat × pay adedi) / divisor
//
// - bid/ask endeksi: bileşen kitaplarının en iyi fiyatı değiştikçe (partition thread'lerinde,
//   NotifyOrderBookUpdate) yalnızca o hissenin katkısı güncellenir.
// - son işlem endeksi: ana döngüden periyodik (UpdateLast) hesaplanır.
// - Fiyatı olmayan tarafta yedek fiyat: son işlem, o da yoksa referans fiyatı (pay marj dosyası),
//   o da yoksa önceki kapanış. Yedekle hesaplanan bileşenler missing_* olarak sayılır;
//   missing_bid/ask > 0 iken o taraftaki değer gerçekleşebilir değildir.
// - Tavan/taban: hisse tavandaysa (alış tavanda, satış yok) satış fiyatı yerine alış (tavan) fiyatı,
//   tabandaysa (satış tabanda, alış yok) alış yerine satış (taban) fiyatı kullanılır. Bunlar eksik
//   sayılmaz; limit_bid/limit_ask olarak ayrıca sayılır (o taraftan işlem yapılamaz: ör. IDX botu
//   tavandaki hisseyi alamaz).
// - Katkılar 128-bit tamsayı (mikro-TL × pay) tutulur: artımlı güncellemede yuvarlama birikmez.
// - Hisseler birden çok partition thread'inden güncellendiği için durum kısa bir spinlock ile korunur.

class SpinLock
{
public:
    void lock() noexcept
    {
        while (flag_.test_and_set(std::memory_order_acquire))
            while (flag_.test(std::memory_order_relaxed))
                __builtin_ia32_pause();
    }
    void unlock() noexcept { flag_.clear(std::memory_order_release); }

private:
    std::atomic_flag flag_ = ATOMIC_FLAG_INIT;
};

struct IndexSnapshot
{
    bool valid = false; // divisor > 0, en az bir bileşen ve tüm bileşenlerin orderbook'u var
    double divisor = 0;
    double last = 0, bid = 0, ask = 0, mid = 0;
    int components = 0;
    int unresolved = 0;
    int missing_bid = 0, missing_ask = 0, missing_last = 0;
    int limit_bid = 0, limit_ask = 0; // tabanda alışı / tavanda satışı olmayan (karşı taraf fiyatı kullanılan) bileşen
};

// Bot'lar için bileşen bilgisi (Components())
struct IndexComponentInfo
{
    std::string code;
    std::shared_ptr<OrderBook> book;
    int64_t shares = 0;
};

class IndexCalculator : public IOrderBookObserver,
                        public IGatewaySerializable,
                        public std::enable_shared_from_this<IndexCalculator>
{
public:
    explicit IndexCalculator(std::string name) : name_(std::move(name)) {}

    const std::string &Name() const { return name_; }

    // Bileşenleri ve divisor'ı (yeniden) kurar. divisor <= 0 veya boş liste: endeks devre dışı.
    // Ana thread veya gateway thread'inden çağrılır; abonelikleri günceller.
    void Configure(double divisor, const std::vector<std::pair<std::string, int64_t>> &stocks)
    {
        std::lock_guard<std::mutex> cfg(config_mutex_);
        auto &store = OrderBookStore::GetInstance();

        std::vector<Component> comps;
        std::vector<std::string> unresolved;
        std::unordered_set<uint64_t> new_books;
        if (divisor > 0)
        {
            comps.reserve(stocks.size());
            for (const auto &[code, shares] : stocks)
            {
                auto book = store.GetBookBySymbol(code + ".E");
                if (!book)
                    book = store.GetBookBySymbol(code);
                if (!book)
                {
                    unresolved.push_back(code);
                    continue;
                }
                if (!new_books.insert(book->OrderBookID).second)
                    continue; // aynı kitap iki kez (".E"li ve ".E"siz kod) eklenmesin

                Component c;
                c.code = code;
                c.book = book;
                c.shares = shares;
                const int dec = std::clamp(book->DecimalInPrice, 0, 6);
                c.scale = Pow10(6 - dec);
                double ref = PriceLimitStore::GetInstance().GetReferencePrice(book->Sym);
                if (ref <= 0)
                    ref = book->GetPrevClose();
                c.ref_raw = ref > 0 ? static_cast<uint32_t>(std::llround(ref * std::pow(10.0, dec))) : 0;
                const double up = PriceLimitStore::GetInstance().GetUpperLimit(book->Sym);
                const double low = PriceLimitStore::GetInstance().GetLowerLimit(book->Sym);
                c.up_raw = up > 0 ? static_cast<uint32_t>(std::llround(up * std::pow(10.0, dec))) : 0;
                c.low_raw = low > 0 ? static_cast<uint32_t>(std::llround(low * std::pow(10.0, dec))) : 0;
                comps.push_back(std::move(c));
            }
        }

        // Önce yeni kitaplara abone ol, sonra durumu değiştir, en son eskilerden çık:
        // arada gelen güncellemeler ya yok sayılır (henüz haritada değil) ya da aşağıdaki
        // tohumlamadan sonra işlenir; hiçbiri kaybolmaz.
        auto self = shared_from_this();
        for (auto &c : comps)
            if (!subscribed_.contains(c.book->OrderBookID))
                c.book->Subscribe(self);

        std::vector<std::shared_ptr<OrderBook>> old_books;
        {
            std::lock_guard<SpinLock> lk(lock_);
            for (auto &c : comps_)
                if (!new_books.contains(c.book->OrderBookID))
                    old_books.push_back(c.book);

            comps_ = std::move(comps);
            by_book_.clear();
            for (size_t i = 0; i < comps_.size(); ++i)
                by_book_[comps_[i].book->OrderBookID] = i;
            divisor_ = divisor;
            unresolved_ = static_cast<int>(unresolved.size());
            ++config_version_;

            // Tohumlama: kitapların mevcut en iyi fiyatları (başka thread'in kitabını okuyoruz;
            // sonraki her değişiklik zaten NotifyOrderBookUpdate ile gelecek).
            for (auto &c : comps_)
            {
                c.bid = c.book->RawBid();
                c.ask = c.book->RawAsk();
            }
            RecomputeLocked();
            ++seq_;
        }
        for (auto &b : old_books)
            b->Unsubscribe(self);
        subscribed_ = std::move(new_books);

        if (!unresolved.empty())
        {
            std::string list;
            for (auto &u : unresolved)
                list += (list.empty() ? "" : ",") + u;
            app_logger->error("Index {}: orderbook'u bulunamayan bileşenler ({}): {}", name_, unresolved.size(), list);
        }
    }

    // OrderBook en iyi fiyatı değişti (partition thread'i). change_type 1: yalnızca miktar.
    void NotifyOrderBookUpdate(uint64_t order_book_id, uint8_t change_type) override
    {
        if (change_type != 0)
            return;
        {
            std::lock_guard<SpinLock> lk(lock_);
            auto it = by_book_.find(order_book_id);
            if (it == by_book_.end())
                return;
            Component &c = comps_[it->second];
            const uint32_t nb = c.book->RawBid(), na = c.book->RawAsk();
            if (nb == c.bid && na == c.ask)
                return;
            c.bid = nb;
            c.ask = na;
            sum_bid_ -= c.cbid;
            sum_ask_ -= c.cask;
            missing_bid_ -= c.fb_bid;
            missing_ask_ -= c.fb_ask;
            limit_bid_ -= c.lim_bid;
            limit_ask_ -= c.lim_ask;
            UpdateSides(c);
            sum_bid_ += c.cbid;
            sum_ask_ += c.cask;
            missing_bid_ += c.fb_bid;
            missing_ask_ += c.fb_ask;
            limit_bid_ += c.lim_bid;
            limit_ask_ += c.lim_ask;
            ++seq_;
        }
        NotifyListeners(order_book_id); // kilit dışında
    }

    // Bileşen bid/ask'i (dolayısıyla endeks bid/ask'i) değişince haber alacak dinleyici (bot).
    // Bildirim, değişikliği yapan partition thread'inden ve endeks güncellendikten SONRA yapılır;
    // dinleyici NotifyOrderBookUpdate(bileşen kitap id, 0) alır.
    void AddListener(const std::shared_ptr<IOrderBookObserver> &l)
    {
        std::lock_guard<std::mutex> lk(listeners_mutex_);
        auto cur = listeners_.load();
        auto next = std::make_shared<Listeners>(cur ? *cur : Listeners{});
        next->push_back(l);
        listeners_.store(std::move(next));
    }

    void RemoveListener(const IOrderBookObserver *l)
    {
        std::lock_guard<std::mutex> lk(listeners_mutex_);
        auto cur = listeners_.load();
        if (!cur)
            return;
        auto next = std::make_shared<Listeners>();
        for (auto &w : *cur)
            if (auto sp = w.lock(); sp && sp.get() != l)
                next->push_back(w);
        listeners_.store(std::move(next));
    }

    // Bileşenler + divisor; version Configure'da artar (bot bileşen değişimini buradan anlar)
    std::vector<IndexComponentInfo> Components(double &divisor, uint64_t &version) const
    {
        std::lock_guard<SpinLock> lk(lock_);
        std::vector<IndexComponentInfo> out;
        out.reserve(comps_.size());
        for (auto &c : comps_)
            out.push_back({c.code, c.book, c.shares});
        divisor = divisor_;
        version = config_version_;
        return out;
    }

    uint64_t ConfigVersion() const
    {
        std::lock_guard<SpinLock> lk(lock_);
        return config_version_;
    }

    // Son işlem endeksini hesaplar; yedek fiyatların (son işlem) değişimini de bid/ask'e yansıtır.
    // Ana döngüden periyodik çağrılır.
    void UpdateLast()
    {
        std::lock_guard<SpinLock> lk(lock_);
        const auto before_last = sum_last_;
        const auto before_bid = sum_bid_, before_ask = sum_ask_;
        RecomputeLocked();
        if (sum_last_ != before_last || sum_bid_ != before_bid || sum_ask_ != before_ask)
            ++seq_;
    }

    IndexSnapshot Snapshot() const
    {
        std::lock_guard<SpinLock> lk(lock_);
        return SnapshotLocked();
    }

    // Değiştiyse (veya heartbeat süresi dolduysa) gateway'e gönderilmeli mi
    bool ShouldPublish(std::chrono::steady_clock::time_point now, std::chrono::milliseconds heartbeat)
    {
        const uint64_t s = seq_snapshot();
        if (s != published_seq_ || now - published_at_ >= heartbeat)
        {
            published_seq_ = s;
            published_at_ = now;
            return true;
        }
        return false;
    }

    std::vector<uint8_t> serialize() const override
    {
        const IndexSnapshot s = Snapshot();
        flatbuffers::FlatBufferBuilder fb(256);
        auto name = fb.CreateString(name_);
        auto iv = spreadgw::CreateIndexValue(fb, name, s.last, s.bid, s.ask, s.mid, s.divisor, s.components,
                                             s.unresolved, s.missing_bid, s.missing_ask, s.missing_last);
        spreadgw::EnvelopeBuilder env(fb);
        env.add_id(1);
        env.add_timestamp(std::chrono::duration_cast<std::chrono::milliseconds>(
                              std::chrono::system_clock::now().time_since_epoch())
                              .count());
        env.add_content_type(spreadgw::MessageContent_IndexValue);
        env.add_content(iv.Union());
        fb.Finish(env.Finish());
        return std::vector<uint8_t>(fb.GetBufferPointer(), fb.GetBufferPointer() + fb.GetSize());
    }

private:
    using i128 = __int128;

    struct Component
    {
        std::string code;
        std::shared_ptr<OrderBook> book;
        int64_t shares = 0;
        i128 scale = 1;      // ham fiyat → mikro-TL çarpanı (10^(6 - DecimalInPrice))
        uint32_t ref_raw = 0; // referans fiyatı (ham)
        uint32_t up_raw = 0, low_raw = 0; // günlük tavan / taban (ham; 0: bilinmiyor)
        uint32_t bid = 0, ask = 0;
        i128 cbid = 0, cask = 0, clast = 0; // katkılar: ham fiyat × scale × pay
        bool fb_bid = false, fb_ask = false, fb_last = false;
        bool lim_bid = false, lim_ask = false; // tavan/taban: karşı taraf fiyatı kullanıldı
    };

    static i128 Pow10(int n)
    {
        i128 r = 1;
        while (n-- > 0)
            r *= 10;
        return r;
    }

    // Son işlem fiyatı, yoksa referans; ikisi de yoksa 0
    static uint32_t Fallback(const Component &c, bool &used_ref)
    {
        const uint32_t lt = c.book->GetLastTradePrice();
        used_ref = lt == 0;
        return lt != 0 ? lt : c.ref_raw;
    }

    void UpdateSides(Component &c)
    {
        bool dummy;
        uint32_t pb = c.bid, pa = c.ask;
        // Tavan: satış yok, alış tavanda → satış yerine tavan; taban: alış yok, satış tabanda → alış yerine taban
        c.lim_ask = pa == 0 && pb != 0 && c.up_raw != 0 && pb >= c.up_raw;
        c.lim_bid = pb == 0 && pa != 0 && c.low_raw != 0 && pa <= c.low_raw;
        if (c.lim_ask)
            pa = pb;
        if (c.lim_bid)
            pb = pa;
        c.fb_bid = pb == 0;
        c.fb_ask = pa == 0;
        if (c.fb_bid)
            pb = Fallback(c, dummy);
        if (c.fb_ask)
            pa = Fallback(c, dummy);
        c.cbid = static_cast<i128>(pb) * c.scale * c.shares;
        c.cask = static_cast<i128>(pa) * c.scale * c.shares;
    }

    void RecomputeLocked()
    {
        sum_bid_ = sum_ask_ = sum_last_ = 0;
        missing_bid_ = missing_ask_ = missing_last_ = 0;
        limit_bid_ = limit_ask_ = 0;
        for (auto &c : comps_)
        {
            UpdateSides(c);
            bool used_ref;
            const uint32_t pl = Fallback(c, used_ref);
            c.fb_last = used_ref;
            c.clast = static_cast<i128>(pl) * c.scale * c.shares;
            sum_bid_ += c.cbid;
            sum_ask_ += c.cask;
            sum_last_ += c.clast;
            missing_bid_ += c.fb_bid;
            missing_ask_ += c.fb_ask;
            missing_last_ += c.fb_last;
            limit_bid_ += c.lim_bid;
            limit_ask_ += c.lim_ask;
        }
    }

    using Listeners = std::vector<std::weak_ptr<IOrderBookObserver>>;

    void NotifyListeners(uint64_t order_book_id)
    {
        auto ls = listeners_.load(std::memory_order_acquire);
        if (!ls)
            return;
        for (auto &w : *ls)
            if (auto l = w.lock())
                l->NotifyOrderBookUpdate(order_book_id, 0);
    }

    double ToIndex(i128 sum) const
    {
        return divisor_ > 0 ? static_cast<double>(static_cast<long double>(sum) / 1e6L / divisor_) : 0.0;
    }

    IndexSnapshot SnapshotLocked() const
    {
        IndexSnapshot s;
        s.divisor = divisor_;
        s.components = static_cast<int>(comps_.size());
        s.unresolved = unresolved_;
        s.valid = divisor_ > 0 && !comps_.empty() && unresolved_ == 0;
        s.bid = ToIndex(sum_bid_);
        s.ask = ToIndex(sum_ask_);
        s.mid = (s.bid + s.ask) / 2;
        s.last = ToIndex(sum_last_);
        s.missing_bid = missing_bid_;
        s.missing_ask = missing_ask_;
        s.missing_last = missing_last_;
        s.limit_bid = limit_bid_;
        s.limit_ask = limit_ask_;
        return s;
    }

    uint64_t seq_snapshot() const
    {
        std::lock_guard<SpinLock> lk(lock_);
        return seq_;
    }

    const std::string name_;

    std::mutex config_mutex_;                // Configure çağrılarını sıraya koyar
    std::unordered_set<uint64_t> subscribed_; // config_mutex_ altında

    mutable SpinLock lock_; // aşağıdakileri korur
    std::vector<Component> comps_;
    std::unordered_map<uint64_t, size_t> by_book_;
    double divisor_ = 0;
    int unresolved_ = 0;
    i128 sum_bid_ = 0, sum_ask_ = 0, sum_last_ = 0;
    int missing_bid_ = 0, missing_ask_ = 0, missing_last_ = 0;
    int limit_bid_ = 0, limit_ask_ = 0;
    uint64_t seq_ = 0;
    uint64_t config_version_ = 0;

    std::mutex listeners_mutex_; // yazanları sıraya koyar; okuma kilitsiz
    std::atomic<std::shared_ptr<const Listeners>> listeners_;

    // Yalnızca ana döngü (IndexStore::Tick) kullanır
    uint64_t published_seq_ = ~0ull;
    std::chrono::steady_clock::time_point published_at_{};
};

// Endeks hesaplayıcıları: açılışta ve gateway'den "reload_indices" gelince DB'den yüklenir.
// Hesaplayıcı nesneleri isim bazında kalıcıdır (botlar referans tutabilir); tanımı kalkan
// endeks devre dışı bırakılır (valid = false).
class IndexStore
{
public:
    static IndexStore &Instance()
    {
        static IndexStore instance;
        return instance;
    }

    bool Load()
    {
        bool ok = false;
        auto defs = PostgreDB::getInstance().getIndexDefinitions(ok);
        if (!ok)
        {
            app_logger->error("IndexStore: endeks tanımları okunamadı; mevcut tanımlar korunuyor");
            return false;
        }

        std::lock_guard<std::mutex> lk(mutex_);
        std::unordered_set<std::string> seen;
        for (const auto &d : defs)
        {
            seen.insert(d.name);
            auto &calc = indices_[d.name];
            if (!calc)
                calc = std::make_shared<IndexCalculator>(d.name);
            calc->Configure(d.divisor, d.stocks);
            auto s = calc->Snapshot();
            app_logger->info("Index {}: {} bileşen (bulunamayan {}), divisor {}, last {:.2f} bid {:.2f} ask {:.2f} "
                             "(yedek fiyatlı: last {}, bid {}, ask {})",
                             d.name, s.components, s.unresolved, s.divisor, s.last, s.bid, s.ask,
                             s.missing_last, s.missing_bid, s.missing_ask);
        }
        for (auto &[name, calc] : indices_)
            if (!seen.contains(name))
            {
                calc->Configure(0, {});
                app_logger->info("Index {}: tanımı kaldırıldı, devre dışı", name);
            }
        return true;
    }

    std::shared_ptr<IndexCalculator> Get(const std::string &name) const
    {
        std::lock_guard<std::mutex> lk(mutex_);
        auto it = indices_.find(name);
        return it != indices_.end() ? it->second : nullptr;
    }

    // Ana döngüden periyodik: son işlem endeksi + değişenleri gateway'e gönder
    void Tick()
    {
        std::vector<std::shared_ptr<IndexCalculator>> list;
        {
            std::lock_guard<std::mutex> lk(mutex_);
            list.reserve(indices_.size());
            for (auto &[_, c] : indices_)
                list.push_back(c);
        }
        const auto now = std::chrono::steady_clock::now();
        for (auto &c : list)
        {
            c->UpdateLast();
            if (c->ShouldPublish(now, std::chrono::seconds(5)))
                DSGateway::instance().send_object(c);
        }
    }

private:
    IndexStore() = default;
    mutable std::mutex mutex_;
    std::unordered_map<std::string, std::shared_ptr<IndexCalculator>> indices_;
};
