#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <functional>
#include <string>

// One-click bracket (OCT) çekirdeği: borsadan ve engine'den bağımsız durum makinesi.
// Fiyatlar ham (raw, kademe ölçekli) tamsayı; gerçekleşme fiyatı ortalama için double.
//
// Akış:
//   1) Giriş: Limit → alışta en iyi alış (satışta en iyi satış) fiyatından; Market → karşı fiyattan
//      (karşı tarafa vuran limit). Gün emri; kullanıcı iptal edene kadar bekler.
//   2) Her giriş gerçekleşmesinde ortalama güncellenir; tek çıkış (TP) emri ortalama ± tp kademe
//      fiyatından, açık pozisyon miktarı kadar tutulur. Fiyat ve miktar değişiklikleri Replace ile;
//      Replace miktarı emrin toplam miktarıdır (dolan kısım borsada bundan düşer).
//   3) SL: long'da en iyi alış ≤ ortalama − sl kademe (short'ta en iyi satış ≥ ortalama + sl kademe)
//      olursa kalan giriş iptal edilir ve çıkış emri o anki karşı fiyata çekilir (stop). Fiyat
//      kaçarsa çıkış emri karşı fiyatı izler (chase).
//   4) Kullanıcı kapatması: pozisyon yoksa giriş iptal; varsa giriş iptal + çıkış karşı fiyata (stop gibi).
//      Bekleyen giriş piyasaya yeniden hizalanabilir (Limit: kendi tarafın en iyisi, Market: karşı fiyat).
//   4b) Otomatik iptal (cancel_ticks > 0): giriş emri bekliyorken referans fiyat (Limit: kendi tarafın
//      en iyisi, Market: karşı fiyat) giriş fiyatından cancel_ticks kademe aleyhe (alışta yukarı,
//      satışta aşağı) uzaklaşırsa kalan giriş iptal edilir; dolan kısım varsa TP/SL ile devam eder.
//   5) Pozisyon sıfır, giriş bitmiş ve açık emir yoksa biter.
namespace oct
{
using Clock = std::chrono::steady_clock;

enum class Role : uint8_t
{
    Entry = 0,
    Exit = 1
};

enum class Phase : uint8_t
{
    New,      // henüz başlamadı
    Entry,    // giriş emri bekliyor, pozisyon yok
    Protect,  // pozisyon var, TP emri
    Stopping, // SL tetiklendi, çıkış karşı fiyatta
    Closing,  // kullanıcı kapatıyor, çıkış karşı fiyatta
    Done,     // pozisyon kapandı
    Canceled, // hiç pozisyon açılmadan bitti
};

inline const char *PhaseName(Phase p)
{
    switch (p)
    {
    case Phase::New: return "new";
    case Phase::Entry: return "entry";
    case Phase::Protect: return "protect";
    case Phase::Stopping: return "stopping";
    case Phase::Closing: return "closing";
    case Phase::Done: return "done";
    case Phase::Canceled: return "canceled";
    }
    return "?";
}

struct Params
{
    bool buy = true;     // giriş yönü
    bool market = false; // false: Limit (kendi tarafın en iyisi), true: Market (karşı fiyat)
    int64_t qty = 0;
    int tp_ticks = 0;
    int sl_ticks = 0;
    int cancel_ticks = 0; // >0: bekleyen giriş, fiyat giriş fiyatından bu kadar kademe uzaklaşınca iptal
};

/// Borsaya giden işlemler. Hepsi asenkron; sonuç On* çağrılarıyla gelir. Çekirdek bunları kendi
/// çağrısının içinden çağırır: uygulama On* çağrılarını bu çağrıların içinden yapmamalı.
struct Actions
{
    std::function<bool(Role, bool buy, int64_t qty, uint32_t px)> send; // false: hemen başarısız
    std::function<bool(Role, uint32_t px, int64_t total_qty)> replace;  // toplam miktar (dolan dahil)
    std::function<bool(Role)> cancel;
    std::function<uint32_t(uint32_t px, int n)> shift_ticks; // 0: hesaplanamadı
    std::function<uint32_t(double px)> nearest_tick;         // 0: hesaplanamadı
    std::function<void(const std::string &)> log;
};

struct OrderState
{
    bool live = false;        // borsada (ya da gönderildi, yanıt bekleniyor)
    bool pend_new = false;    // kabul bekleniyor
    bool pend_rep = false;    // fiyat düzeltme bekleniyor
    bool pend_cancel = false; // iptal bekleniyor
    bool buy = false;
    int64_t qty = 0;    // gönderilen miktar
    int64_t leaves = 0; // kalan
    int64_t filled = 0;
    uint32_t px = 0;
    uint32_t rep_px = 0;
    int64_t rep_qty = 0;

    bool Busy() const { return pend_new || pend_rep || pend_cancel; }
    void Reset() { *this = OrderState{}; }
};

class Core
{
public:
    static constexpr auto kResendDelay = std::chrono::milliseconds(1000); // reddedilen çıkış emri
    static constexpr auto kChaseDelay = std::chrono::milliseconds(100);   // stop emri fiyat izleme

    Core(Params p, Actions a) : p_(p), a_(std::move(a)) {}

    /// Giriş emrini gönderir. Hata metni boşsa başladı.
    std::string Start(uint32_t bid, uint32_t ask, bool continuous)
    {
        if (phase_ != Phase::New)
            return "Zaten başladı";
        bid_ = bid;
        ask_ = ask;
        continuous_ = continuous;
        if (!continuous)
            return "Kontrat sürekli işlemde değil";
        if (p_.qty <= 0 || p_.tp_ticks <= 0 || p_.sl_ticks <= 0)
            return "Miktar, TP ve SL kademe sıfırdan büyük olmalı";
        const uint32_t px = p_.market ? (p_.buy ? ask : bid) : (p_.buy ? bid : ask);
        if (px == 0)
            return p_.market ? "Karşı tarafta fiyat yok" : "Kendi tarafında fiyat yok";
        // Kademe tablosu çalışıyor mu (TP/SL fiyatı sonra hesaplanamazsa pozisyon korumasız kalır)
        if (a_.shift_ticks(px, p_.tp_ticks) == 0 || a_.shift_ticks(px, -p_.sl_ticks) == 0 ||
            a_.shift_ticks(px, -p_.tp_ticks) == 0 || a_.shift_ticks(px, p_.sl_ticks) == 0)
            return "Fiyat kademesi hesaplanamadı";
        entry_.Reset();
        entry_.live = entry_.pend_new = true;
        entry_.buy = p_.buy;
        entry_.qty = entry_.leaves = p_.qty;
        entry_.px = px;
        phase_ = Phase::Entry;
        if (!a_.send(Role::Entry, p_.buy, p_.qty, px))
        {
            entry_.Reset();
            phase_ = Phase::Canceled;
            return reason_.empty() ? "Giriş emri gönderilemedi" : reason_;
        }
        Log(std::string("giriş ") + (p_.buy ? "AL " : "SAT ") + std::to_string(p_.qty) + " @" + std::to_string(px));
        return {};
    }

    void OnQuote(uint32_t bid, uint32_t ask, bool continuous, Clock::time_point now)
    {
        bid_ = bid;
        ask_ = ask;
        continuous_ = continuous;
        Reconcile(now);
    }

    void OnAccepted(Role r)
    {
        auto &o = Ord(r);
        o.pend_new = false;
    }

    void OnFill(Role r, int64_t q, double price, Clock::time_point now)
    {
        if (q <= 0)
            return;
        auto &o = Ord(r);
        o.filled += q;
        o.leaves = std::max<int64_t>(0, o.leaves - q);
        o.pend_new = false;
        // Rol bazında ortalama gerçekleşme fiyatı (ekranda giriş / çıkış)
        double &ravg = r == Role::Entry ? entry_avg_ : exit_avg_;
        int64_t &rq = r == Role::Entry ? entry_fill_qty_ : exit_fill_qty_;
        ravg = (ravg * static_cast<double>(rq) + price * static_cast<double>(q)) / static_cast<double>(rq + q);
        rq += q;
        const int64_t sq = o.buy ? q : -q;
        ApplyFill(sq, price);
        if (r == Role::Entry)
        {
            if (o.leaves == 0)
                o.live = o.pend_rep = o.pend_cancel = false;
            UpdateTargets();
            if (phase_ == Phase::Entry)
                phase_ = Phase::Protect;
        }
        else if (o.leaves == 0)
            o.Reset();
        Reconcile(now);
    }

    void OnReplaced(Role r, uint32_t px, Clock::time_point now)
    {
        auto &o = Ord(r);
        if (!o.pend_rep)
            return;
        o.pend_rep = false;
        o.px = px ? px : o.rep_px;
        if (o.rep_qty > 0)
        {
            o.qty = o.rep_qty;
            o.leaves = std::max<int64_t>(0, o.qty - o.filled);
        }
        Reconcile(now);
    }

    /// Bekleyen girişi o anki fiyata çeker (Limit: kendi tarafın en iyisi, Market: karşı fiyat).
    /// Hata metni boşsa düzeltme gönderildi.
    std::string RealignEntry(Clock::time_point now)
    {
        if (!entry_.live || entry_.leaves <= 0)
            return "Bekleyen giriş emri yok";
        if (entry_.Busy())
            return "Giriş emrinde bekleyen işlem var";
        if (close_requested_ || phase_ == Phase::Stopping || phase_ == Phase::Closing)
            return "Tıklama kapanıyor";
        if (!continuous_)
            return "Kontrat sürekli işlemde değil";
        const uint32_t px = p_.market ? (p_.buy ? ask_ : bid_) : (p_.buy ? bid_ : ask_);
        if (px == 0)
            return "Fiyat yok";
        if (px == entry_.px)
            return {};
        entry_.pend_rep = true;
        entry_.rep_px = px;
        entry_.rep_qty = entry_.qty;
        if (!a_.replace(Role::Entry, px, entry_.qty))
        {
            entry_.pend_rep = false;
            return "Giriş emri düzeltilemedi";
        }
        Log("giriş fiyatı " + std::to_string(entry_.px) + " → " + std::to_string(px));
        (void)now;
        return {};
    }

    void OnReplaceRejected(Role r, Clock::time_point now)
    {
        auto &o = Ord(r);
        o.pend_rep = false;
        last_replace_ = now;
        if (r == Role::Exit)
            last_rep_fail_ = now;
        Log("fiyat düzeltme reddedildi");
        Reconcile(now);
    }

    void OnCanceled(Role r, Clock::time_point now)
    {
        Ord(r).Reset();
        Reconcile(now);
    }

    void OnRejected(Role r, const std::string &why, Clock::time_point now)
    {
        Ord(r).Reset();
        if (r == Role::Entry)
        {
            if (pos_ == 0 && phase_ == Phase::Entry)
                reason_ = "Giriş emri reddedildi: " + why;
        }
        else
        {
            ++exit_failures_;
            last_exit_fail_ = now;
            reason_ = "Çıkış emri reddedildi: " + why;
        }
        Log(reason_);
        Reconcile(now);
    }

    /// Kullanıcı kapatma isteği.
    void RequestClose(Clock::time_point now)
    {
        if (Finished())
            return;
        close_requested_ = true;
        if (pos_ != 0 && phase_ != Phase::Stopping)
        {
            phase_ = Phase::Closing;
            reason_ = "Kullanıcı kapattı";
        }
        Log("kapatma isteği");
        Reconcile(now);
    }

    // ---- durum ----
    Phase GetPhase() const { return phase_; }
    bool Finished() const { return phase_ == Phase::Done || phase_ == Phase::Canceled; }
    int64_t Position() const { return pos_; }
    double AvgPrice() const { return avg_; }
    double Realized() const { return realized_; } // fiyat × adet (kontrat büyüklüğü uygulanmamış)
    double EntryAvg() const { return entry_avg_; } // 0: giriş gerçekleşmesi yok
    double ExitAvg() const { return exit_avg_; }   // 0: çıkış gerçekleşmesi yok
    uint32_t TpPrice() const { return tp_px_; }
    uint32_t SlPrice() const { return sl_px_; }
    const OrderState &Entry() const { return entry_; }
    const OrderState &Exit() const { return exit_; }
    const std::string &Reason() const { return reason_; }
    int ExitFailures() const { return exit_failures_; }
    const Params &GetParams() const { return p_; }

private:
    OrderState &Ord(Role r) { return r == Role::Entry ? entry_ : exit_; }

    void Log(const std::string &s)
    {
        if (a_.log)
            a_.log(s);
    }

    void ApplyFill(int64_t sq, double price)
    {
        if (pos_ == 0 || (pos_ > 0) == (sq > 0))
        {
            const double a = static_cast<double>(std::llabs(pos_)), b = static_cast<double>(std::llabs(sq));
            avg_ = (a * avg_ + b * price) / (a + b);
            pos_ += sq;
            return;
        }
        const int64_t closing = std::min(std::llabs(pos_), std::llabs(sq));
        realized_ += static_cast<double>(closing) * (price - avg_) * (pos_ > 0 ? 1 : -1);
        const int64_t before = pos_;
        pos_ += sq;
        if (pos_ == 0)
            avg_ = 0;
        else if ((before > 0) != (pos_ > 0))
            avg_ = price; // çıkış fazla doldu (olmamalı)
    }

    // TP/SL fiyatları giriş ortalamasından (yalnızca giriş gerçekleşmelerinde değişir)
    void UpdateTargets()
    {
        if (pos_ == 0)
            return;
        const uint32_t anchor = a_.nearest_tick(avg_);
        if (anchor == 0)
        {
            reason_ = "Ortalama fiyat kademeye yuvarlanamadı";
            return;
        }
        const bool lng = p_.buy;
        const uint32_t tp = a_.shift_ticks(anchor, lng ? p_.tp_ticks : -p_.tp_ticks);
        const uint32_t sl = a_.shift_ticks(anchor, lng ? -p_.sl_ticks : p_.sl_ticks);
        if (tp)
            tp_px_ = tp;
        if (sl)
            sl_px_ = sl;
        if (!tp || !sl)
            reason_ = "TP/SL fiyatı hesaplanamadı";
    }

    void Reconcile(Clock::time_point now)
    {
        if (Finished() || phase_ == Phase::New)
            return;

        const bool entry_open = entry_.live || entry_.Busy();

        // Bitiş
        if (pos_ == 0 && !entry_open && !exit_.live && !exit_.Busy())
        {
            phase_ = entry_.filled > 0 || exit_.filled > 0 || realized_ != 0 || had_position_ ? Phase::Done : Phase::Canceled;
            if (phase_ == Phase::Canceled && reason_.empty())
                reason_ = close_requested_ ? "Kullanıcı iptal etti" : "Giriş emri iptal edildi";
            Log(std::string("bitti: ") + PhaseName(phase_));
            return;
        }
        if (pos_ != 0)
            had_position_ = true;

        // Kullanıcı iptali seans durumundan bağımsız: bekleyen giriş hemen iptal edilir
        if (close_requested_ && entry_.live && !entry_.pend_cancel)
        {
            entry_.pend_cancel = true;
            if (!a_.cancel(Role::Entry))
                entry_.pend_cancel = false;
        }

        if (!continuous_)
            return;

        // SL tetik
        if (phase_ == Phase::Protect && pos_ != 0 && sl_px_ != 0)
        {
            const bool lng = pos_ > 0;
            if (lng ? (bid_ != 0 && bid_ <= sl_px_) : (ask_ != 0 && ask_ >= sl_px_))
            {
                phase_ = Phase::Stopping;
                reason_ = "SL tetiklendi";
                Log("SL tetiklendi (alış " + std::to_string(bid_) + ", satış " + std::to_string(ask_) + ", SL " +
                    std::to_string(sl_px_) + ")");
            }
        }

        // Kalan giriş: stop / kapatma / iptal isteğinde iptal
        if (entry_.live && !entry_.pend_cancel && (phase_ == Phase::Stopping || phase_ == Phase::Closing || close_requested_))
        {
            entry_.pend_cancel = true;
            if (!a_.cancel(Role::Entry))
                entry_.pend_cancel = false;
        }

        // Otomatik iptal: fiyat girişten cancel_ticks kademe aleyhe uzaklaştı
        if (p_.cancel_ticks > 0 && entry_.live && !entry_.Busy() && entry_.leaves > 0 && phase_ != Phase::Stopping &&
            phase_ != Phase::Closing)
        {
            const uint32_t ref = p_.market ? (p_.buy ? ask_ : bid_) : (p_.buy ? bid_ : ask_);
            const uint32_t lim = a_.shift_ticks(entry_.px, p_.buy ? p_.cancel_ticks : -p_.cancel_ticks);
            if (ref != 0 && lim != 0 && (p_.buy ? ref >= lim : ref <= lim))
            {
                entry_.pend_cancel = true;
                if (!a_.cancel(Role::Entry))
                    entry_.pend_cancel = false;
                else
                {
                    if (pos_ == 0)
                        reason_ = "Giriş iptal: fiyat " + std::to_string(p_.cancel_ticks) + " kademe uzaklaştı";
                    Log("giriş otomatik iptal (fiyat " + std::to_string(ref) + ", giriş " + std::to_string(entry_.px) + ", sınır " +
                        std::to_string(lim) + ")");
                }
            }
        }

        // Çıkış emri
        if (exit_.Busy())
            return;
        const int64_t need = std::llabs(pos_);
        const bool exit_buy = pos_ < 0;
        if (need == 0)
        {
            if (exit_.live)
            {
                exit_.pend_cancel = true;
                if (!a_.cancel(Role::Exit))
                    exit_.pend_cancel = false;
            }
            return;
        }
        const bool aggressive = phase_ == Phase::Stopping || phase_ == Phase::Closing;
        const uint32_t target = aggressive ? (exit_buy ? ask_ : bid_) : tp_px_;
        if (target == 0)
            return;

        if (!exit_.live)
        {
            if (exit_failures_ > 0 && now - last_exit_fail_ < kResendDelay)
                return;
            exit_.Reset();
            exit_.live = exit_.pend_new = true;
            exit_.buy = exit_buy;
            exit_.qty = exit_.leaves = need;
            exit_.px = target;
            if (!a_.send(Role::Exit, exit_buy, need, target))
            {
                exit_.Reset();
                ++exit_failures_;
                last_exit_fail_ = now;
                return;
            }
            Log(std::string(aggressive ? "stop " : "TP ") + (exit_buy ? "AL " : "SAT ") + std::to_string(need) + " @" +
                std::to_string(target));
            return;
        }
        if (exit_.buy != exit_buy)
        {
            // Olmamalı (pozisyon yön değiştirdi): iptal + yeniden
            exit_.pend_cancel = true;
            if (!a_.cancel(Role::Exit))
                exit_.pend_cancel = false;
            return;
        }
        // Fiyat ya da miktar (yeni giriş dolumu) değişti: Replace, toplam miktar = dolan + açık pozisyon
        const bool qty_change = exit_.leaves != need;
        if (now - last_rep_fail_ < kResendDelay)
            return; // reddedilen düzeltmeyi hemen tekrarlama
        if (qty_change || (exit_.px != target && (!aggressive || now - last_replace_ >= kChaseDelay)))
        {
            const int64_t total = exit_.filled + need;
            exit_.pend_rep = true;
            exit_.rep_px = target;
            exit_.rep_qty = total;
            last_replace_ = now;
            if (!a_.replace(Role::Exit, target, total))
                exit_.pend_rep = false;
            else
                Log(std::string(aggressive ? "stop " : "TP ") + std::to_string(exit_.px) + " → " + std::to_string(target) +
                    (qty_change ? ", toplam " + std::to_string(total) : ""));
        }
    }

    Params p_;
    Actions a_;
    Phase phase_ = Phase::New;
    OrderState entry_, exit_;
    int64_t pos_ = 0;
    double avg_ = 0;
    double realized_ = 0;
    double entry_avg_ = 0, exit_avg_ = 0;
    int64_t entry_fill_qty_ = 0, exit_fill_qty_ = 0;
    uint32_t tp_px_ = 0, sl_px_ = 0;
    uint32_t bid_ = 0, ask_ = 0;
    bool continuous_ = false;
    bool close_requested_ = false;
    bool had_position_ = false;
    int exit_failures_ = 0;
    std::string reason_;
    Clock::time_point last_exit_fail_{}, last_replace_{}, last_rep_fail_{};
};

/// Endeks tetiği (tek seferlik): sentetik endeks son `window` içinde `threshold` puan hareket ederse yön verir.
/// Yukarı: endeks bid'i penceredeki en düşük bid'den threshold kadar yükseldi → alış (+1).
/// Aşağı: endeks ask'i penceredeki en yüksek ask'ten threshold kadar düştü → satış (−1).
/// İkisi birden olursa büyük olan. Geçersiz örnek (endeks geçersiz / yedek fiyatlı taraf) geçmişi siler:
/// yedek fiyattan gerçek fiyata geçiş sahte hareket üretmesin.
class IndexTrigger
{
public:
    struct Sample
    {
        Clock::time_point t;
        double bid, ask;
    };

    void Configure(std::chrono::milliseconds window) { window_ = window; }
    void Reset() { hist_.clear(); up_ = down_ = 0; }

    /// threshold: puan (vadeli N kademe). Döner: +1 alış, −1 satış, 0 yok.
    int Push(Clock::time_point now, double bid, double ask, bool valid, double threshold)
    {
        if (!valid || bid <= 0 || ask <= 0 || threshold <= 0)
        {
            Reset();
            return 0;
        }
        // Pencere başında geçerli olan değer korunur: ilk örnek, ikincisi de pencere dışındaysa atılır
        while (hist_.size() >= 2 && now - hist_[1].t >= window_)
            hist_.pop_front();
        double min_bid = bid, max_ask = ask;
        for (const auto &h : hist_)
        {
            min_bid = std::min(min_bid, h.bid);
            max_ask = std::max(max_ask, h.ask);
        }
        up_ = bid - min_bid;
        down_ = max_ask - ask;
        if (hist_.empty() || hist_.back().bid != bid || hist_.back().ask != ask)
            hist_.push_back({now, bid, ask}); // yalnızca değişimde (değer bir sonraki değişime kadar geçerli)
        // Kayan nokta: eşik "≥" toleranslı
        const double eps = threshold * 1e-9;
        const bool u = up_ + eps >= threshold, d = down_ + eps >= threshold;
        if (u && (!d || up_ >= down_))
            return +1;
        if (d)
            return -1;
        return 0;
    }

    double Up() const { return up_; }     // pencere içindeki yukarı hareket (puan)
    double Down() const { return down_; } // pencere içindeki aşağı hareket (puan)

private:
    std::chrono::milliseconds window_{50};
    std::deque<Sample> hist_;
    double up_ = 0, down_ = 0;
};
} // namespace oct
