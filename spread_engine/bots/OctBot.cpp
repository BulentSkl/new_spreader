#include "OctBot.h"

#include <cmath>
#include <unordered_set>

#include <flatbuffers/flatbuffers.h>
#include <spreadgw_generated.h>

#include "AccountManager.hpp"
#include "DSGateway.hpp"
#include "IndexCalculator.hpp"
#include "OrderBookStore.hpp"
#include "bots/BotStore.hpp"
#include "postgredb.hpp"
#include "sp_common.hpp"
#include "spreads/OrderTokenManager.hpp"

namespace
{
constexpr const char *kFutContinuous = "VIOP_SUREKLI_MZYD";
constexpr uint8_t kTifDay = 0;
constexpr uint32_t kMaxOrderNo = 0x5000; // üstü OuchClient'ın yeniden fiyatlama token'larına ayrılmış
constexpr const char *kCustomerInfo = "SPD.OCT.";

int64_t NowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

const char *RoleName(oct::Role r) { return r == oct::Role::Entry ? "giriş" : "çıkış"; }
} // namespace

// ---------------------------------------------------------------- Oluşturma / geri kurma

void OctBot::Create(const long id, const long account_id, const std::string &name, const std::string &owner,
                    const std::string &parameter_str, const std::string &)
{
    std::lock_guard<std::mutex> lk(mutex_);
    id_ = id;
    account_id_ = account_id;
    name_ = name;
    owner_ = owner;
    const auto err = oct_parameter::Parse(parameter_str, params_);
    params_valid_ = err.empty();
    if (!params_valid_)
    {
        reason_ = err;
        app_logger->error("OCT bot {}: {}", id_, err);
    }
}

size_t OctBot::RestoreAll()
{
    bool ok = false;
    const auto rows = PostgreDB::getInstance().getActiveBots(kTypeName, ok);
    if (!ok)
    {
        app_logger->error("OCT botları DB'den okunamadı");
        return 0;
    }
    size_t n = 0;
    for (const auto &row : rows)
    {
        if (BotStore::Instance().Exists(row.id))
            continue;
        auto bot = std::make_shared<OctBot>();
        bot->Create(row.id, row.account_id, row.name, row.owner, row.parameters, row.report);
        {
            std::lock_guard<std::mutex> lk(bot->mutex_);
            bot->halted_ = true;
            bot->status_ = BotStatus::Paused;
            bot->reason_ = "Engine yeniden başlatıldı; bot emirleri artık takip etmiyor. Pozisyonu ve bekleyen emirleri elle yönetin, "
                           "sonra botu kapatın.";
            try
            {
                auto r = nlohmann::json::parse(row.report.empty() ? "{}" : row.report);
                auto num = [&](const char *k) { return r.contains(k) && r[k].is_number() ? r[k].get<double>() : 0.0; };
                bot->restored_realized_ = num("realized_pnl");
                bot->restored_entry_avg_ = num("entry_avg");
                bot->restored_exit_avg_ = num("exit_avg");
                bot->restored_armed_ = r.value("phase", std::string{}) == "armed";
            }
            catch (const std::exception &)
            {
            }
            if (bot->params_valid_ && bot->params_.dry_run)
            {
                try
                {
                    auto r = nlohmann::json::parse(row.report.empty() ? "{}" : row.report);
                    bot->restored_pos_ = r.value("pos", int64_t{0});
                    bot->restored_avg_ = r.value("avg", 0.0);
                }
                catch (const std::exception &)
                {
                }
            }
            else
            {
                bool eok = false;
                std::unordered_set<std::string> seen;
                for (const auto &e : PostgreDB::getInstance().getBotExecutions(row.id, kTokenPrefix, eok))
                {
                    if (e.qty <= 0 || !seen.insert(e.token + "|" + e.matchid).second)
                        continue;
                    const int64_t sq = !e.side.empty() && e.side[0] == 'B' ? e.qty : -e.qty;
                    const int64_t before = bot->restored_pos_;
                    if (before == 0 || (before > 0) == (sq > 0))
                        bot->restored_avg_ = (std::llabs(before) * bot->restored_avg_ + std::llabs(sq) * e.price) /
                                             static_cast<double>(std::llabs(before) + std::llabs(sq));
                    bot->restored_pos_ += sq;
                    if (bot->restored_pos_ == 0)
                        bot->restored_avg_ = 0;
                }
                if (!eok)
                    bot->reason_ += " (Gerçekleşmeler okunamadı; pozisyon bilinmiyor.)";
            }
        }
        BotStore::Instance().AddBot(bot);
        bot->Start();
        ++n;
        app_logger->warn("OCT bot {} ({}) geri kuruldu (halted), pozisyon {}", row.id, row.name, bot->restored_pos_);
    }
    return n;
}

// ---------------------------------------------------------------- Komutlar

void OctBot::Start()
{
    bool remove = false;
    {
        std::lock_guard<std::mutex> lk(mutex_);
        auto fail = [&](const std::string &why)
        {
            reason_ = why;
            status_ = BotStatus::Canceled;
            DetachLocked();
            remove = true;
            app_logger->warn("OCT bot {}: başlatılamadı: {}", id_, why);
        };

        if (!params_valid_)
            fail(reason_.empty() ? "Parametreler geçersiz" : reason_);
        else
        {
            book_ = OrderBookStore::GetInstance().GetBookBySymbol(params_.symbol);
            if (!book_)
                fail("Kontrat bulunamadı: " + params_.symbol);
            else if (book_->Product != 3 && book_->Product != 1)
                fail("Yalnızca VİOP kontratları: " + params_.symbol);
        }

        if (!remove && !halted_ && !params_.dry_run)
        {
            account_ = AccountManager::GetInstance().GetAccountById(account_id_);
            if (!account_)
                fail("Hesap bulunamadı: " + std::to_string(account_id_));
            else if (!account_->GetVIOPClient())
                fail("Hesabın VİOP OUCH bağlantısı yok");
        }

        if (!remove)
        {
            if (!subscribed_)
            {
                book_->Subscribe(shared_from_this());
                subscribed_ = true;
            }
            continuous_ = book_->getState() == kFutContinuous;
            last_bid_ = book_->RawBid();
            last_ask_ = book_->RawAsk();
        }

        if (!remove && halted_ && restored_armed_)
            fail("Engine yeniden başlatıldı; kurulu tetik iptal edildi");
        else if (!remove && !halted_ && !params_.trigger_index.empty())
        {
            index_ = IndexStore::Instance().Get(params_.trigger_index);
            if (!index_)
                fail("Endeks tanımı bulunamadı: " + params_.trigger_index);
            else if (!continuous_)
                fail("Kontrat sürekli işlemde değil");
            else if (FutTickPointsLocked() <= 0)
                fail("Fiyat kademesi hesaplanamadı");
            else
            {
                index_->AddListener(shared_from_this());
                index_subscribed_ = true;
                trigger_.Configure(std::chrono::milliseconds(params_.trigger_window_ms));
                armed_ = true;
                status_ = BotStatus::Running;
                app_logger->info("OCT bot {}{}: {} tetik kuruldu: {} {} kademe / {} ms, {} kontrat, TP {} / SL {} kademe", id_,
                                 params_.dry_run ? " [dry-run]" : "", params_.symbol, params_.trigger_index, params_.trigger_ticks,
                                 params_.trigger_window_ms, params_.qty, params_.tp_ticks, params_.sl_ticks);
                EvalTriggerLocked(Clock::now());
            }
        }
        else if (!remove && !halted_)
        {
            const auto err = StartCoreLocked();
            if (!err.empty())
                fail(err);
        }
        if (remove)
            finished_published_ = true;
        MarkPublish();
    }
    DSGateway::instance().send_object(shared_from_this());
    if (remove)
        BotStore::Instance().RemoveBot(id_);
}

void OctBot::Stop()
{
    std::lock_guard<std::mutex> lk(mutex_);
    DetachLocked();
}

void OctBot::Update(const std::string &status, const std::string &)
{
    bool remove = false;
    {
        std::lock_guard<std::mutex> lk(mutex_);
        if (status_ == BotStatus::Canceled || status_ == BotStatus::Done)
            return;
        // TP/SL ve diğer parametreler açıldıktan sonra değişmez; yalnızca kapatma ve giriş hizalama işlenir
        if (status == kRealign)
        {
            if (armed_)
                app_logger->info("OCT bot {}: tetik bekliyor, hizalanacak giriş yok", id_);
            else if (!core_ || halted_)
                reason_ = "Bot emirleri takip etmiyor";
            else
            {
                const auto err = core_->RealignEntry(Clock::now());
                if (!err.empty())
                    app_logger->info("OCT bot {}: hizalanamadı: {}", id_, err);
                DrainSimLocked(Clock::now());
                AfterCoreLocked();
            }
        }
        else if (status == BotStatusRequest::Cancel || status == BotStatusRequest::Stop)
        {
            if (armed_)
            {
                armed_ = false;
                status_ = BotStatus::Canceled;
                reason_ = "Kullanıcı tetiği iptal etti";
                DetachLocked();
                finished_published_ = true;
                remove = true;
                app_logger->info("OCT bot {}: tetik iptal", id_);
            }
            else if (halted_ || !core_)
            {
                // İşlem görmüş bot "done" kapanır: K/Z listede ve toplamda kalsın (canceled listelenmez)
                const bool traded = restored_pos_ != 0 || restored_realized_ != 0 || restored_entry_avg_ != 0;
                status_ = traded ? BotStatus::Done : BotStatus::Canceled;
                reason_ = "Kullanıcı kapattı (engine restart sonrası; emirler elle yönetilmeli)";
                DetachLocked();
                finished_published_ = true;
                remove = true;
                app_logger->info("OCT bot {}: halted bot kapatıldı", id_);
            }
            else
            {
                core_->RequestClose(Clock::now());
                DrainSimLocked(Clock::now());
                AfterCoreLocked();
                app_logger->info("OCT bot {}: kapatma isteği", id_);
            }
        }
        MarkPublish();
    }
    DSGateway::instance().send_object(shared_from_this());
    if (remove)
        BotStore::Instance().RemoveBot(id_);
}

std::string OctBot::GetStatus() const
{
    std::lock_guard<std::mutex> lk(mutex_);
    return status_;
}

void OctBot::DetachLocked()
{
    if (subscribed_ && book_)
        book_->Unsubscribe(shared_from_this());
    subscribed_ = false;
    if (index_subscribed_ && index_)
        index_->RemoveListener(this);
    index_subscribed_ = false;
}

// Giriş emrini gönderip bracket'i başlatır (doğrudan tıklama ya da tetik). Hata metni boşsa başladı.
std::string OctBot::StartCoreLocked()
{
    oct::Params p;
    p.buy = params_.side == "B";
    p.market = params_.entry == "market";
    p.qty = params_.qty;
    p.tp_ticks = params_.tp_ticks;
    p.sl_ticks = params_.sl_ticks;
    p.cancel_ticks = params_.cancel_ticks;
    core_ = std::make_unique<oct::Core>(p, MakeActionsLocked());
    const auto err = core_->Start(last_bid_, last_ask_, continuous_);
    if (!err.empty())
        return err;
    status_ = BotStatus::Running;
    app_logger->info("OCT bot {}{}: {} {} {} {} kontrat, TP {} / SL {} kademe", id_, params_.dry_run ? " [dry-run]" : "",
                     params_.symbol, params_.side == "B" ? "AL" : "SAT", params_.entry, params_.qty, params_.tp_ticks, params_.sl_ticks);
    DrainSimLocked(Clock::now());
    AfterCoreLocked();
    return {};
}

// Vadelinin o anki fiyatında 1 kademenin puan karşılığı (0: hesaplanamadı)
double OctBot::FutTickPointsLocked() const
{
    if (!book_)
        return 0;
    const uint32_t raw = last_bid_ && last_ask_ ? last_bid_ / 2 + last_ask_ / 2 : (last_bid_ ? last_bid_ : last_ask_);
    if (raw == 0)
        return 0;
    const uint32_t up = book_->ShiftTicks(raw, 1);
    const double mult = book_->PriceMultiplier();
    return up > raw && mult > 0 ? (up - raw) / mult : 0;
}

// Tetik bekliyorsa endeks örneğini alır; koşul oluşursa yönü belirleyip girişi açar (tek seferlik)
void OctBot::EvalTriggerLocked(Clock::time_point now)
{
    if (!armed_ || !index_)
        return;
    const IndexSnapshot s = index_->Snapshot();
    idx_bid_ = s.bid;
    idx_ask_ = s.ask;
    idx_valid_ = s.valid && s.missing_bid == 0 && s.missing_ask == 0;
    const double tick = FutTickPointsLocked();
    trig_threshold_ = tick * params_.trigger_ticks;
    // Vadeli sürekli işlemde değilken geçmiş tutulmaz (seans geçişinde sahte hareket olmasın)
    const int dir = trigger_.Push(now, idx_bid_, idx_ask_, idx_valid_ && continuous_ && tick > 0, trig_threshold_);
    if (trigger_.Up() > max_up_ || trigger_.Down() > max_down_)
    {
        max_up_ = std::max(max_up_, trigger_.Up());
        max_down_ = std::max(max_down_, trigger_.Down());
        MarkPublish();
    }
    if (dir == 0)
        return;

    armed_ = false;
    triggered_ = true;
    fired_move_ = dir > 0 ? trigger_.Up() : trigger_.Down();
    fired_idx_ = dir > 0 ? idx_bid_ : idx_ask_;
    fired_at_ms_ = NowMs();
    if (index_subscribed_)
        index_->RemoveListener(this);
    index_subscribed_ = false;
    params_.side = dir > 0 ? "B" : "S";
    params_.entry = "market";
    app_logger->info("OCT bot {}{}: TETİK {} — endeks {} {:.2f} puan ({} ms, eşik {:.2f}), endeks bid/ask {:.2f}/{:.2f}, vadeli {}/{}",
                     id_, params_.dry_run ? " [dry-run]" : "", dir > 0 ? "AL" : "SAT", dir > 0 ? "yukarı" : "aşağı", fired_move_,
                     params_.trigger_window_ms, trig_threshold_, idx_bid_, idx_ask_, last_bid_, last_ask_);
    const auto err = StartCoreLocked();
    if (!err.empty())
    {
        status_ = BotStatus::Canceled;
        reason_ = "Tetiklendi ama giriş açılamadı: " + err;
        DetachLocked();
        app_logger->warn("OCT bot {}: {}", id_, reason_);
    }
    MarkPublish();
}

// ---------------------------------------------------------------- Çekirdek bağlantısı

oct::Actions OctBot::MakeActionsLocked()
{
    oct::Actions a;
    a.send = [this](oct::Role r, bool buy, int64_t qty, uint32_t px) { return SendLocked(r, buy, qty, px); };
    a.replace = [this](oct::Role r, uint32_t px, int64_t total) { return ReplaceLocked(r, px, total); };
    a.cancel = [this](oct::Role r) { return CancelLocked(r); };
    a.shift_ticks = [this](uint32_t px, int n) -> uint32_t { return book_ ? book_->ShiftTicks(px, n) : 0; };
    // Ortalama ham (raw) birimde gelir
    a.nearest_tick = [this](double raw) -> uint32_t
    {
        if (!book_ || !(raw > 0))
            return 0;
        const double real = raw / book_->PriceMultiplier();
        return book_->ToInt(book_->AdjustPriceToNearestTick(real));
    };
    a.log = [this](const std::string &s) { app_logger->info("OCT bot {}{}: {}", id_, params_.dry_run ? " [dry-run]" : "", s); };
    return a;
}

uint32_t OctBot::NextOrderNoLocked()
{
    if (order_seq_ + 1 >= kMaxOrderNo)
        return 0;
    return ++order_seq_;
}

bool OctBot::SendLocked(oct::Role r, bool buy, int64_t qty, uint32_t px)
{
    const int i = static_cast<int>(r);
    if (params_.dry_run)
    {
        sim_[i] = SimOrder{true, buy, qty, px, 0};
        sim_events_.push_back({SimKind::Accepted, r, 0, 0});
        return true;
    }
    OuchClient *client = account_ ? account_->GetVIOPClient() : nullptr;
    if (!client)
    {
        reason_ = "VİOP OUCH bağlantısı yok";
        return false;
    }
    const uint32_t no = NextOrderNoLocked();
    if (no == 0)
    {
        reason_ = "Emir numarası sınırına ulaşıldı";
        return false;
    }
    const auto token = OrderTokenManager::GenerateBotToken(kJobType, 'V', id_, no);
    try
    {
        auto order = client->SendOrder(static_cast<uint32_t>(book_->OrderBookID), id_, qty, px, token, buy ? "B" : "S", book_->Sym,
                                       kCustomerInfo, kTifDay, book_->PriceMultiplier(), book_->ContractSize);
        if (!order)
            throw std::runtime_error("emir oluşturulamadı");
        orders_[i] = order;
        return true;
    }
    catch (const std::exception &e)
    {
        reason_ = std::string(RoleName(r)) + " emri gönderilemedi: " + e.what();
        app_logger->error("OCT bot {}: {}", id_, reason_);
        return false;
    }
}

bool OctBot::ReplaceLocked(oct::Role r, uint32_t px, int64_t total_qty)
{
    const int i = static_cast<int>(r);
    if (params_.dry_run)
    {
        if (!sim_[i].active)
            return false;
        sim_[i].px = px;
        sim_[i].leaves = std::max<int64_t>(0, total_qty - sim_[i].filled);
        sim_events_.push_back({SimKind::Replaced, r, 0, px});
        return true;
    }
    auto &o = orders_[i];
    OuchClient *client = account_ ? account_->GetVIOPClient() : nullptr;
    if (!o || !client)
        return false;
    const uint32_t no = NextOrderNoLocked();
    if (no == 0)
        return false;
    const auto token = OrderTokenManager::GenerateBotToken(kJobType, 'V', id_, no);
    try
    {
        // Miktar emrin toplam miktarı (dolan kısım borsada bundan düşer)
        client->ReplaceOrder(o->OrderToken, token, px, total_qty);
        return true;
    }
    catch (const std::exception &e)
    {
        app_logger->error("OCT bot {}: {} emri düzeltilemedi: {}", id_, RoleName(r), e.what());
        return false;
    }
}

bool OctBot::CancelLocked(oct::Role r)
{
    const int i = static_cast<int>(r);
    if (params_.dry_run)
    {
        sim_[i].active = false;
        sim_events_.push_back({SimKind::Canceled, r, 0, 0});
        return true;
    }
    auto &o = orders_[i];
    OuchClient *client = account_ ? account_->GetVIOPClient() : nullptr;
    if (!o || !client)
        return false;
    try
    {
        client->CancelOrderByToken(o->OrderToken);
        return true;
    }
    catch (const std::exception &e)
    {
        app_logger->error("OCT bot {}: {} emri iptal edilemedi: {}", id_, RoleName(r), e.what());
        return false;
    }
}

// dry-run: karşı fiyat emrin fiyatına geldiyse emir kendi fiyatından tamamen dolmuş sayılır
void OctBot::SimMatchLocked()
{
    if (!params_.dry_run || !continuous_)
        return;
    for (int i = 0; i < 2; ++i)
    {
        auto &s = sim_[i];
        if (!s.active || s.leaves <= 0)
            continue;
        const bool hit = s.buy ? (last_ask_ != 0 && last_ask_ <= s.px) : (last_bid_ != 0 && last_bid_ >= s.px);
        if (!hit)
            continue;
        sim_events_.push_back({SimKind::Fill, static_cast<oct::Role>(i), s.leaves, s.px});
        s.filled += s.leaves;
        s.active = false;
        s.leaves = 0;
    }
}

void OctBot::DrainSimLocked(Clock::time_point now)
{
    if (!core_)
        return;
    for (int guard = 0; guard < 64 && !sim_events_.empty(); ++guard)
    {
        const SimEvent e = sim_events_.front();
        sim_events_.pop_front();
        switch (e.kind)
        {
        case SimKind::Accepted: core_->OnAccepted(e.role); break;
        case SimKind::Replaced: core_->OnReplaced(e.role, e.px, now); break;
        case SimKind::Canceled: core_->OnCanceled(e.role, now); break;
        case SimKind::Fill:
            app_logger->info("OCT bot {} [dry-run]: {} dolumu {} @ {}", id_, RoleName(e.role), e.qty, book_ ? book_->ToDouble(e.px) : e.px);
            core_->OnFill(e.role, e.qty, static_cast<double>(e.px), now);
            break;
        }
        if (sim_events_.empty())
            SimMatchLocked(); // yeni emir hemen karşıya geçiyorsa
    }
}

// Çekirdekten sonra: bitmiş emirlerin referanslarını bırak, bot bitti mi bak
void OctBot::AfterCoreLocked()
{
    if (!core_)
        return;
    const oct::OrderState *st[2] = {&core_->Entry(), &core_->Exit()};
    for (int i = 0; i < 2; ++i)
        if (!st[i]->live && !st[i]->Busy())
        {
            orders_[i].reset();
            sim_[i].active = false;
        }
    MarkPublish();
    if (core_->Finished() && status_ == BotStatus::Running)
    {
        status_ = core_->GetPhase() == oct::Phase::Done ? BotStatus::Done : BotStatus::Canceled;
        reason_ = core_->Reason();
        DetachLocked();
        app_logger->info("OCT bot {}: {} — {}", id_, status_, reason_);
    }
}

std::optional<oct::Role> OctBot::RoleOf(const exch_order *o) const
{
    for (int i = 0; i < 2; ++i)
        if (orders_[i] && orders_[i].get() == o)
            return static_cast<oct::Role>(i);
    return std::nullopt;
}

// ---------------------------------------------------------------- Kitap / zamanlayıcı

void OctBot::NotifyOrderBookUpdate(uint64_t order_book_id, uint8_t change_type)
{
    if (change_type != 0)
        return;
    std::unique_lock<std::mutex> lk(mutex_, std::try_to_lock);
    if (!lk.owns_lock() || !book_)
        return; // meşgul: Tick (≤ 1 ms) yeniden değerlendirir
    if (order_book_id != book_->OrderBookID)
    {
        // Endeks bileşeni değişti (endeks dinleyicisi)
        if (armed_)
        {
            last_bid_ = book_->RawBid();
            last_ask_ = book_->RawAsk();
            EvalTriggerLocked(Clock::now());
            if (!armed_)
                MarkPublish();
        }
        return;
    }
    const uint32_t b = book_->RawBid(), a = book_->RawAsk();
    if (b == last_bid_ && a == last_ask_)
        return;
    last_bid_ = b;
    last_ask_ = a;
    MarkPublish();
    if (!core_ || core_->Finished())
        return;
    const auto now = Clock::now();
    SimMatchLocked();
    DrainSimLocked(now);
    core_->OnQuote(last_bid_, last_ask_, continuous_, now);
    DrainSimLocked(now);
    AfterCoreLocked();
}

void OctBot::Tick()
{
    bool publish = false, remove = false;
    {
        std::lock_guard<std::mutex> lk(mutex_);
        if (finished_published_)
            return;
        const auto now = Clock::now();
        if (armed_ && book_)
        {
            last_bid_ = book_->RawBid();
            last_ask_ = book_->RawAsk();
            EvalTriggerLocked(now);
        }
        if (book_ && core_ && !core_->Finished())
        {
            last_bid_ = book_->RawBid();
            last_ask_ = book_->RawAsk();
            SimMatchLocked();
            DrainSimLocked(now);
            core_->OnQuote(last_bid_, last_ask_, continuous_, now);
            DrainSimLocked(now);
            AfterCoreLocked();
        }
        if (status_ == BotStatus::Done || status_ == BotStatus::Canceled)
        {
            finished_published_ = true;
            publish = remove = true;
        }
        else
        {
            const auto since = now - last_publish_;
            if ((publish_dirty_ && since >= std::chrono::milliseconds(250)) || since >= std::chrono::seconds(5))
            {
                publish_dirty_ = false;
                last_publish_ = now;
                publish = true;
            }
        }
    }
    if (publish)
        DSGateway::instance().send_object(shared_from_this());
    if (remove)
        BotStore::Instance().RemoveBot(id_);
}

void OctBot::HandleBookStateChanged(int64_t bookID, const std::string &newState)
{
    std::lock_guard<std::mutex> lk(mutex_);
    if (book_ && static_cast<int64_t>(book_->OrderBookID) == bookID)
    {
        continuous_ = newState == kFutContinuous;
        MarkPublish();
    }
}

// ---------------------------------------------------------------- OUCH yanıtları

void OctBot::HandleAccepted(const OrderTokenInfo, std::shared_ptr<exch_order> order)
{
    std::lock_guard<std::mutex> lk(mutex_);
    if (!core_)
        return;
    if (auto r = RoleOf(order.get()))
    {
        core_->OnAccepted(*r);
        AfterCoreLocked();
    }
}

void OctBot::HandleExecution(const OrderTokenInfo &, const std::shared_ptr<exch_order> &order,
                             const std::shared_ptr<exch_execution> &tx)
{
    std::lock_guard<std::mutex> lk(mutex_);
    auto r = RoleOf(order.get());
    if (!core_ || !r)
    {
        app_logger->warn("OCT bot {}: takipte olmayan emrin gerçekleşmesi: {} {} adet", id_, order->OrderToken, tx->Quantity);
        return;
    }
    if (!seen_matches_.insert(tx->MatchID).second)
        return; // tekrar (replay)
    core_->OnFill(*r, static_cast<int64_t>(tx->Quantity), static_cast<double>(tx->Price), Clock::now());
    AfterCoreLocked();
}

void OctBot::HandleReplaced(const OrderTokenInfo, std::shared_ptr<exch_order> order)
{
    std::lock_guard<std::mutex> lk(mutex_);
    if (!core_)
        return;
    if (auto r = RoleOf(order.get()))
    {
        core_->OnReplaced(*r, order->Price, Clock::now());
        AfterCoreLocked();
    }
}

void OctBot::HandleReplaceRejected(const OrderTokenInfo, std::shared_ptr<exch_order> order)
{
    std::lock_guard<std::mutex> lk(mutex_);
    if (!core_)
        return;
    if (auto r = RoleOf(order.get()))
    {
        core_->OnReplaceRejected(*r, Clock::now());
        AfterCoreLocked();
    }
}

void OctBot::HandleCanceled(const OrderTokenInfo, std::shared_ptr<exch_order> order)
{
    std::lock_guard<std::mutex> lk(mutex_);
    if (!core_)
        return;
    if (auto r = RoleOf(order.get()))
    {
        core_->OnCanceled(*r, Clock::now());
        AfterCoreLocked();
    }
}

void OctBot::HandleOrderRejected(const OrderTokenInfo, std::shared_ptr<exch_order> order)
{
    std::lock_guard<std::mutex> lk(mutex_);
    if (!core_)
        return;
    if (auto r = RoleOf(order.get()))
    {
        core_->OnRejected(*r, "(" + std::to_string(order->CancelReason) + ") " + order->Description, Clock::now());
        AfterCoreLocked();
    }
}

// ---------------------------------------------------------------- Rapor

nlohmann::json OctBot::Report() const
{
    std::lock_guard<std::mutex> lk(mutex_);
    return ReportLocked();
}

nlohmann::json OctBot::ReportLocked() const
{
    nlohmann::json r;
    const double mult = book_ ? book_->PriceMultiplier() : 1.0;
    const double cs = book_ && book_->ContractSize > 0 ? book_->ContractSize : 1.0;
    auto px = [&](uint32_t raw) { return raw && mult > 0 ? nlohmann::json(raw / mult) : nlohmann::json(nullptr); };
    auto order = [&](const oct::OrderState &o)
    {
        return nlohmann::json{{"live", o.live}, {"buy", o.buy},       {"qty", o.qty},
                              {"leaves", o.leaves}, {"filled", o.filled}, {"px", px(o.px)},
                              {"pending", o.Busy()}};
    };

    r["reason"] = core_ && !core_->Reason().empty() ? core_->Reason() : reason_;
    r["dry_run"] = params_.dry_run;
    r["halted"] = halted_;
    r["symbol"] = params_.symbol;
    r["continuous"] = continuous_;
    r["bid"] = px(last_bid_);
    r["ask"] = px(last_ask_);

    int64_t pos = restored_pos_;
    double avg = restored_avg_; // geri kurulumda gerçek fiyat (DB) — dry-run raporunda da gerçek fiyat
    if (core_)
    {
        pos = core_->Position();
        avg = mult > 0 ? core_->AvgPrice() / mult : 0;
        r["phase"] = oct::PhaseName(core_->GetPhase());
        r["tp"] = px(core_->TpPrice());
        r["sl"] = px(core_->SlPrice());
        r["entry"] = order(core_->Entry());
        r["exit"] = order(core_->Exit());
        r["exit_failures"] = core_->ExitFailures();
        r["realized_pnl"] = mult > 0 ? core_->Realized() / mult * cs : 0;
        r["entry_avg"] = core_->EntryAvg() > 0 && mult > 0 ? nlohmann::json(core_->EntryAvg() / mult) : nlohmann::json(nullptr);
        r["exit_avg"] = core_->ExitAvg() > 0 && mult > 0 ? nlohmann::json(core_->ExitAvg() / mult) : nlohmann::json(nullptr);
    }
    else
    {
        r["phase"] = armed_ ? "armed" : halted_ ? "halted" : "new";
        r["tp"] = nullptr;
        r["sl"] = nullptr;
        r["entry"] = nullptr;
        r["exit"] = nullptr;
        r["realized_pnl"] = restored_realized_;
        r["entry_avg"] = restored_entry_avg_ > 0 ? nlohmann::json(restored_entry_avg_) : nlohmann::json(nullptr);
        r["exit_avg"] = restored_exit_avg_ > 0 ? nlohmann::json(restored_exit_avg_) : nlohmann::json(nullptr);
    }
    r["pos"] = pos;
    r["avg"] = pos != 0 ? nlohmann::json(avg) : nlohmann::json(nullptr);
    // Gerçekleşmemiş K/Z: kapatma fiyatıyla (long → alış, short → satış)
    const uint32_t mark_raw = pos > 0 ? last_bid_ : last_ask_;
    r["unrealized_pnl"] = pos != 0 && mark_raw && mult > 0 ? nlohmann::json((mark_raw / mult - avg) * static_cast<double>(pos) * cs)
                                                           : nlohmann::json(nullptr);
    if (!params_.trigger_index.empty())
    {
        const double tick = trig_threshold_ > 0 && params_.trigger_ticks > 0 ? trig_threshold_ / params_.trigger_ticks : 0;
        r["trigger"] = {{"index", params_.trigger_index},
                        {"ticks", params_.trigger_ticks},
                        {"window_ms", params_.trigger_window_ms},
                        {"armed", armed_},
                        {"fired", triggered_},
                        {"threshold", trig_threshold_},
                        {"idx_bid", idx_bid_ > 0 ? nlohmann::json(idx_bid_) : nlohmann::json(nullptr)},
                        {"idx_ask", idx_ask_ > 0 ? nlohmann::json(idx_ask_) : nlohmann::json(nullptr)},
                        {"idx_valid", idx_valid_},
                        // kurulumdan beri en büyük hareket, vadeli kademesi cinsinden
                        {"max_up_ticks", tick > 0 ? max_up_ / tick : 0.0},
                        {"max_down_ticks", tick > 0 ? max_down_ / tick : 0.0},
                        {"fired_move", triggered_ ? nlohmann::json(fired_move_) : nlohmann::json(nullptr)},
                        {"fired_idx", triggered_ ? nlohmann::json(fired_idx_) : nlohmann::json(nullptr)},
                        {"fired_at", triggered_ ? nlohmann::json(fired_at_ms_) : nlohmann::json(nullptr)}};
    }
    r["order_seq"] = order_seq_;
    r["updated"] = NowMs();
    return r;
}

std::vector<uint8_t> OctBot::serialize() const
{
    std::string status, params, report;
    {
        std::lock_guard<std::mutex> lk(mutex_);
        status = status_;
        params = params_valid_ ? params_.to_string() : "{}";
        report = ReportLocked().dump();
    }
    flatbuffers::FlatBufferBuilder fb(1024);
    auto job = spreadgw::CreateJob(fb, id_, fb.CreateString(kTypeName), account_id_, fb.CreateString(owner_), fb.CreateString(name_),
                                   fb.CreateString(status), fb.CreateString(params), fb.CreateString(report));
    spreadgw::EnvelopeBuilder env(fb);
    env.add_timestamp(NowMs());
    env.add_content_type(spreadgw::MessageContent_Job);
    env.add_content(job.Union());
    fb.Finish(env.Finish());
    return std::vector<uint8_t>(fb.GetBufferPointer(), fb.GetBufferPointer() + fb.GetSize());
}
