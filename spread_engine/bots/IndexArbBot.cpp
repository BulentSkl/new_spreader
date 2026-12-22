#include "IndexArbBot.h"

#include <cmath>

#include <flatbuffers/flatbuffers.h>
#include <spreadgw_generated.h>

#include "AccountManager.hpp"
#include "DSGateway.hpp"
#include "OrderBookStore.hpp"
#include "bots/BotStore.hpp"
#include "postgredb.hpp"
#include "sp_common.hpp"
#include "spreads/OrderTokenManager.hpp"

namespace
{
constexpr const char *kFutContinuous = "VIOP_SUREKLI_MZYD";
constexpr const char *kStockContinuous = "P_SUREKLI_ISLEM";
constexpr uint8_t kTifIOC = 3;
constexpr uint32_t kMaxOrderNo = 0x5000; // üstü OuchClient'ın yeniden fiyatlama token'larına ayrılmış
constexpr auto kOrderTimeout = std::chrono::seconds(10);

std::string StripE(const std::string &sym)
{
    return sym.size() > 2 && sym.compare(sym.size() - 2, 2, ".E") == 0 ? sym.substr(0, sym.size() - 2) : sym;
}

nlohmann::json NumOrNull(double v)
{
    return std::isfinite(v) ? nlohmann::json(v) : nlohmann::json(nullptr);
}

int64_t NowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}
} // namespace

// ---------------------------------------------------------------- Position

void IndexArbBot::Position::Fill(int64_t signed_qty, double price, double mult)
{
    if (signed_qty == 0)
        return;
    if (qty == 0 || (qty > 0) == (signed_qty > 0))
    {
        const double a = std::llabs(qty), b = std::llabs(signed_qty);
        avg = (a * avg + b * price) / (a + b);
        qty += signed_qty;
        return;
    }
    const int64_t closing = std::min(std::llabs(qty), std::llabs(signed_qty));
    realized += static_cast<double>(closing) * (price - avg) * (qty > 0 ? 1 : -1) * mult;
    const int64_t before = qty;
    qty += signed_qty;
    if (qty == 0)
        avg = 0;
    else if ((before > 0) != (qty > 0))
        avg = price; // yön değişti (bot bunu üretmez; yine de tutarlı kalsın)
}

// ---------------------------------------------------------------- Oluşturma / geri kurma

void IndexArbBot::Create(const long id, const long account_id, const std::string &name, const std::string &owner,
                         const std::string &parameter_str, const std::string &report_str)
{
    std::lock_guard<std::mutex> lk(mutex_);
    id_ = id;
    account_id_ = account_id;
    name_ = name;
    owner_ = owner;
    initial_report_ = report_str;
    const auto err = idx_parameter::Parse(parameter_str, params_);
    params_valid_ = err.empty();
    if (!params_valid_)
    {
        reason_ = err;
        app_logger->error("IDX bot {}: {}", id_, err);
    }
}

void IndexArbBot::RestoreState(const std::string &report_str)
{
    std::lock_guard<std::mutex> lk(mutex_);
    nlohmann::json r;
    try
    {
        r = nlohmann::json::parse(report_str.empty() ? "{}" : report_str);
    }
    catch (const std::exception &e)
    {
        app_logger->error("IDX bot {}: rapor okunamadı: {}", id_, e.what());
        r = nlohmann::json::object();
    }
    if (!r.is_object())
        r = nlohmann::json::object();

    auto &store = OrderBookStore::GetInstance();
    auto stock_for = [&](uint64_t book_id, const std::string &code) -> Stock &
    {
        auto &s = stocks_[book_id];
        if (s.book_id == 0)
        {
            s.book_id = book_id;
            s.book = store.GetBookByID(static_cast<uint32_t>(book_id));
            s.code = s.book ? StripE(s.book->Sym) : StripE(code);
        }
        return s;
    };

    batches_open_ = r.value("batches_open", int64_t{0});
    batches_close_ = r.value("batches_close", int64_t{0});
    order_seq_ = r.value("order_seq", 0u);
    seq_date_ = r.value("seq_date", 0u);

    if (params_.dry_run)
    {
        // Simülasyon defteri yalnızca raporda
        if (auto f = r.find("fut"); f != r.end() && f->is_object())
        {
            fut_.qty = f->value("qty", int64_t{0});
            fut_.avg = f->value("avg", 0.0);
            fut_.realized = f->value("realized", 0.0);
        }
        if (auto st = r.find("stocks"); st != r.end() && st->is_array())
            for (auto &x : *st)
            {
                const uint64_t bid = x.value("book_id", uint64_t{0});
                if (bid == 0 || x.value("qty", int64_t{0}) == 0)
                    continue;
                auto &s = stock_for(bid, x.value("code", std::string{}));
                s.pos.qty = x.value("qty", int64_t{0});
                s.pos.avg = x.value("avg", 0.0);
                s.pos.realized = x.value("realized", 0.0);
            }
    }
    else
    {
        // Gerçek defter: botun bütün gerçekleşmeleri (kaynak bist_executions)
        bool ok = false;
        const auto execs = PostgreDB::getInstance().getBotExecutions(id_, kTokenPrefix, ok);
        if (!ok)
        {
            restore_failed_ = true;
            reason_ = "Gerçekleşmeler DB'den okunamadı; pozisyon bilinmiyor, bot başlatılamaz";
            app_logger->error("IDX bot {}: {}", id_, reason_);
        }
        std::unordered_set<std::string> seen;
        for (const auto &e : execs)
        {
            if (e.token.size() < 3 || e.qty <= 0 || !seen.insert(e.token + "|" + e.matchid).second)
                continue;
            const bool buy = !e.side.empty() && e.side[0] == 'B';
            const int64_t sq = buy ? e.qty : -e.qty;
            if (e.token[2] == 'V')
                fut_.Fill(sq, e.price, params_.multiplier);
            else
                stock_for(static_cast<uint64_t>(e.orderbookid), e.symbol).pos.Fill(sq, e.price, 1.0);
        }
        app_logger->info("IDX bot {}: {} gerçekleşmeden defter kuruldu: vadeli {} kontrat", id_, seen.size(), fut_.qty);
    }

    // Yarım kalmış parti (hedefler mutlak: restart'tan sonra devam edilebilir)
    if (auto p = r.find("plan"); p != r.end() && p->is_object())
    {
        Plan plan;
        plan.open = p->value("open", true);
        plan.contracts = p->value("contracts", int64_t{0});
        plan.fut_target = p->value("fut_target", int64_t{0});
        plan.basis = p->value("basis", 0.0);
        if (auto t = p->find("targets"); t != p->end() && t->is_object())
            for (auto &[k, v] : t->items())
            {
                const uint64_t bid = std::stoull(k);
                stock_for(bid, "");
                plan.stock_target[bid] = v.get<int64_t>();
            }
        plan_ = std::move(plan);
    }

    // Token sayacı: bugün gönderilmiş emirlerin üstünden (rapor gecikmeli yazılmış olabilir)
    const uint32_t today = idxarb::TodayYmd();
    if (seq_date_ != today)
    {
        seq_date_ = today;
        order_seq_ = 0;
    }
    for (const auto &tok : PostgreDB::getInstance().getBotOrderTokensToday(id_, kTokenPrefix))
    {
        try
        {
            auto info = OrderTokenManager::ParseToken(tok);
            if (info.JobType == kJobType && info.TicketID == id_ % 10000000 && info.OrderNo < kMaxOrderNo)
                order_seq_ = std::max(order_seq_, info.OrderNo);
        }
        catch (const std::exception &)
        {
        }
    }
    if (order_seq_ > 0)
        order_seq_ += 16; // DB'ye yazılamadan kalmış emirler için boşluk
}

size_t IndexArbBot::RestoreAll()
{
    bool ok = false;
    const auto rows = PostgreDB::getInstance().getActiveBots(kTypeName, ok);
    if (!ok)
    {
        app_logger->error("IDX botları DB'den okunamadı");
        return 0;
    }
    size_t n = 0;
    for (const auto &row : rows)
    {
        if (BotStore::Instance().Exists(row.id))
            continue;
        auto bot = std::make_shared<IndexArbBot>();
        bot->Create(row.id, row.account_id, row.name, row.owner, row.parameters, row.report);
        bot->RestoreState(row.report);
        bot->SetStartRunning(false);
        BotStore::Instance().AddBot(bot);
        bot->Start();
        {
            std::lock_guard<std::mutex> lk(bot->mutex_);
            if (bot->reason_.empty())
                bot->reason_ = "Engine yeniden başlatıldı; kullanıcı onayı bekleniyor";
        }
        ++n;
        app_logger->info("IDX bot {} ({}) geri kuruldu (durdurulmuş)", row.id, row.name);
    }
    return n;
}

// ---------------------------------------------------------------- Bağlantılar

bool IndexArbBot::AttachLocked()
{
    if (!params_valid_)
        return false;

    if (!sender_)
    {
        account_ = AccountManager::GetInstance().GetAccountById(account_id_);
        if (!account_ && !params_.dry_run)
        {
            reason_ = "Hesap bulunamadı: " + std::to_string(account_id_);
            return false;
        }
        if (!params_.dry_run && (!account_->GetVIOPClient() || !account_->GetPAYClient()))
        {
            reason_ = "Hesabın VİOP ve pay OUCH bağlantılarının ikisi de açık olmalı";
            return false;
        }
    }

    auto fut = OrderBookStore::GetInstance().GetBookBySymbol(params_.future);
    if (!fut)
    {
        reason_ = "Vadeli kontrat bulunamadı: " + params_.future;
        return false;
    }
    auto idx = IndexStore::Instance().Get(params_.index);
    if (!idx)
    {
        reason_ = "Endeks tanımı bulunamadı: " + params_.index;
        return false;
    }

    if (fut_book_ != fut || index_ != idx)
        DetachLocked();
    fut_book_ = fut;
    index_ = idx;

    if (!subscribed_)
    {
        auto self = shared_from_this();
        fut_book_->Subscribe(self);
        index_->AddListener(self);
        subscribed_ = true;
    }
    fut_continuous_ = fut_book_->getState() == kFutContinuous;
    if (fut_book_->ContractSize > 1 && std::abs(fut_book_->ContractSize - params_.multiplier) > 1e-9)
        app_logger->warn("IDX bot {}: {} kontrat büyüklüğü {} ≠ parametre çarpanı {}", id_, params_.future,
                         fut_book_->ContractSize, params_.multiplier);

    RefreshCompositionLocked(true);
    expiry_checked_date_ = 0;
    UpdateExpiryLocked();
    return true;
}

void IndexArbBot::DetachLocked()
{
    if (!subscribed_)
        return;
    if (fut_book_)
        fut_book_->Unsubscribe(shared_from_this());
    if (index_)
        index_->RemoveListener(this);
    subscribed_ = false;
}

void IndexArbBot::RefreshCompositionLocked(bool force)
{
    if (!index_)
        return;
    if (!force && index_->ConfigVersion() == comp_version_)
        return;
    // Parti sürerken hedefler değişmesin; parti bitince uygulanır
    if (!force && (plan_ || !inflight_.empty()))
        return;

    double div = 0;
    uint64_t ver = 0;
    const auto comps = index_->Components(div, ver);
    for (auto &[_, s] : stocks_)
        s.shares = 0;
    for (const auto &c : comps)
    {
        auto &s = stocks_[c.book->OrderBookID];
        if (s.book_id == 0)
        {
            s.book_id = c.book->OrderBookID;
            s.code = c.code;
        }
        if (!s.book)
        {
            s.book = c.book;
            s.continuous = s.book->getState() == kStockContinuous;
        }
        s.shares = c.shares;
    }
    for (auto &[_, s] : stocks_)
        if (s.book && !s.continuous)
            s.continuous = s.book->getState() == kStockContinuous;

    // Endekste olmayan ve elde de olmayan (plan hedefi de olmayan) hisseleri at
    std::erase_if(stocks_, [&](const auto &kv)
                  { return kv.second.shares == 0 && kv.second.pos.qty == 0 &&
                           !(plan_ && plan_->stock_target.contains(kv.first)); });
    divisor_ = div;
    comp_version_ = ver;
}

void IndexArbBot::UpdateExpiryLocked()
{
    const uint32_t today = idxarb::TodayYmd();
    if (today == expiry_checked_date_)
        return;
    expiry_checked_date_ = today;
    const uint32_t exp = fut_book_ ? fut_book_->ExpireDate : 0;
    days_to_expiry_ = exp ? idxarb::BusinessDaysUntil(today, exp) : INT32_MIN;
    const bool was = auto_close_only_;
    auto_close_only_ = days_to_expiry_ != INT32_MIN && days_to_expiry_ <= params_.close_only_days;
    if (auto_close_only_ != was)
    {
        app_logger->info("IDX bot {}: vadeye {} iş günü, otomatik close-only {}", id_, days_to_expiry_,
                         auto_close_only_ ? "açık" : "kapalı");
        MarkPublish();
    }
    if (!exp)
        app_logger->warn("IDX bot {}: {} vade tarihi bilinmiyor; otomatik close-only çalışmaz", id_, params_.future);
}

// ---------------------------------------------------------------- Komutlar

void IndexArbBot::Start()
{
    {
        std::lock_guard<std::mutex> lk(mutex_);
        const bool attached = AttachLocked();
        if (start_running_ && attached && !restore_failed_)
        {
            status_ = BotStatus::Running;
            reason_.clear();
        }
        else
            status_ = BotStatus::Paused;
        start_running_ = false;
        MarkPublish();
        app_logger->info("IDX bot {} ({}): {} {} / {}, durum {}{}", id_, name_, params_.dry_run ? "[dry-run]" : "",
                         params_.index, params_.future, status_, reason_.empty() ? "" : " — " + reason_);
    }
    DSGateway::instance().send_object(shared_from_this());
}

void IndexArbBot::Stop()
{
    std::lock_guard<std::mutex> lk(mutex_);
    DetachLocked();
    if (status_ != BotStatus::Canceled)
        status_ = BotStatus::Paused;
}

void IndexArbBot::ApplyParamsLocked(const std::string &parameter_str)
{
    idx_parameter p;
    const auto err = idx_parameter::Parse(parameter_str, p);
    if (!err.empty())
    {
        reason_ = err;
        return;
    }
    const bool busy = !FlatLocked() || plan_ || !inflight_.empty();
    const bool identity_changed = p.future != params_.future || p.index != params_.index ||
                                  p.dry_run != params_.dry_run || p.multiplier != params_.multiplier;
    if (busy && params_valid_ && identity_changed)
    {
        reason_ = "Pozisyon veya süren parti varken vadeli, endeks, dry-run ve çarpan değiştirilemez";
        return;
    }
    params_ = p;
    params_valid_ = true;
    expiry_checked_date_ = 0;
    if (identity_changed)
    {
        DetachLocked();
        if (!AttachLocked())
            status_ = BotStatus::Paused;
    }
    else
        UpdateExpiryLocked();
    app_logger->info("IDX bot {}: parametreler güncellendi: {}", id_, params_.to_string());
}

void IndexArbBot::Update(const std::string &status, const std::string &parameter_str)
{
    bool remove = false;
    {
        std::lock_guard<std::mutex> lk(mutex_);
        if (status_ == BotStatus::Canceled)
            return;
        reason_.clear();
        if (!parameter_str.empty())
            ApplyParamsLocked(parameter_str);

        if (status == BotStatusRequest::Start || status == BotStatusRequest::Resume)
        {
            if (restore_failed_)
                reason_ = "Defter geri kurulamadı; bot başlatılamaz";
            else if (!params_valid_)
                reason_ = reason_.empty() ? "Parametreler geçersiz" : reason_;
            else if (AttachLocked())
            {
                status_ = BotStatus::Running;
                if (plan_)
                    plan_->rounds = 0; // yarım partiye kaldığı yerden devam
                app_logger->info("IDX bot {}: çalışıyor", id_);
            }
        }
        else if (status == BotStatusRequest::Pause || status == BotStatusRequest::Stop)
        {
            status_ = BotStatus::Paused;
            app_logger->info("IDX bot {}: durduruldu", id_);
        }
        else if (status == BotStatusRequest::Cancel)
        {
            if (FlatLocked() && !plan_ && inflight_.empty())
            {
                status_ = BotStatus::Canceled;
                DetachLocked();
                remove = true;
                app_logger->info("IDX bot {}: iptal edildi", id_);
            }
            else
                reason_ = "Açık pozisyon veya süren parti varken bot iptal edilemez";
        }
        MarkPublish();
    }
    DSGateway::instance().send_object(shared_from_this());
    if (remove) // BotStore kilidi bot kilidi altında alınmaz (HandleBookStateChange tersini yapıyor)
        BotStore::Instance().RemoveBot(id_);
}

std::string IndexArbBot::GetStatus() const
{
    std::lock_guard<std::mutex> lk(mutex_);
    return status_;
}

void IndexArbBot::PauseLocked(const std::string &reason)
{
    if (status_ == BotStatus::Running)
        status_ = BotStatus::Paused;
    reason_ = reason;
    app_logger->warn("IDX bot {}: duraklatıldı: {}", id_, reason);
    MarkPublish();
}

bool IndexArbBot::FlatLocked() const
{
    if (fut_.qty != 0)
        return false;
    for (const auto &[_, s] : stocks_)
        if (s.pos.qty != 0)
            return false;
    return true;
}

// ---------------------------------------------------------------- Strateji

void IndexArbBot::NotifyOrderBookUpdate(uint64_t, uint8_t change_type)
{
    if (change_type != 0)
        return;
    std::unique_lock<std::mutex> lk(mutex_, std::try_to_lock);
    if (!lk.owns_lock())
        return; // meşgul: ana döngü Tick'i (≤ 1 ms) yeniden değerlendirir
    EvaluateLocked(Clock::now());
}

void IndexArbBot::Tick()
{
    bool publish = false;
    {
        std::lock_guard<std::mutex> lk(mutex_);
        if (status_ == BotStatus::Canceled)
            return;
        const auto now = Clock::now();

        if (now - last_expiry_check_ >= std::chrono::seconds(1))
        {
            last_expiry_check_ = now;
            UpdateExpiryLocked();
        }

        for (auto &[_, f] : inflight_)
            if (!f.timeout_warned && now - f.sent >= kOrderTimeout)
            {
                f.timeout_warned = true;
                PauseLocked("Emre borsadan yanıt gelmedi: " + f.order->OrderToken);
            }

        EvaluateLocked(now);

        const auto since = now - last_publish_;
        if ((publish_dirty_ && since >= std::chrono::milliseconds(250)) ||
            (status_ == BotStatus::Running && since >= std::chrono::seconds(5)))
        {
            publish_dirty_ = false;
            last_publish_ = now;
            publish = true;
        }
    }
    if (publish)
        DSGateway::instance().send_object(shared_from_this());
}

void IndexArbBot::EvaluateLocked(Clock::time_point now)
{
    if (!params_valid_ || !index_ || !fut_book_)
        return;

    // Bazlar her zaman güncellenir (rapor/panel için)
    const IndexSnapshot snap = index_->Snapshot();
    const uint32_t fb_raw = fut_book_->RawBid(), fa_raw = fut_book_->RawAsk();
    const double fb = fb_raw ? fut_book_->ToDouble(fb_raw) : 0, fa = fa_raw ? fut_book_->ToDouble(fa_raw) : 0;
    last_index_bid_ = snap.bid;
    last_index_ask_ = snap.ask;
    last_fut_bid_ = fb;
    last_fut_ask_ = fa;
    // Tavandaki hisse alınamaz (limit_ask), tabandaki satılamaz (limit_bid): o yönde parti açılmaz
    last_open_basis_ = (snap.valid && fb > 0 && snap.missing_ask == 0 && snap.limit_ask == 0) ? fb - snap.ask : NAN;
    last_close_basis_ = (snap.valid && fa > 0 && snap.missing_bid == 0 && snap.limit_bid == 0) ? fa - snap.bid : NAN;

    if (status_ != BotStatus::Running || !inflight_.empty())
        return;
    if (plan_)
    {
        ContinuePlanLocked(now);
        return;
    }
    if (now - last_batch_end_ < std::chrono::milliseconds(params_.batch_interval_ms))
        return;

    RefreshCompositionLocked(false);
    if (!fut_continuous_ || !snap.valid || snap.divisor != divisor_ || index_->ConfigVersion() != comp_version_)
        return;
    for (const auto &[_, s] : stocks_)
        if ((s.shares > 0 || s.pos.qty > 0) && !s.continuous)
            return;

    const int64_t open_c = -fut_.qty; // açık short kontrat
    if (open_c > 0 && std::isfinite(last_close_basis_) && last_close_basis_ <= params_.close_basis)
    {
        const int64_t b = std::min(params_.batch_contracts, open_c);
        Plan p;
        p.open = false;
        p.contracts = b;
        p.fut_target = fut_.qty + b;
        p.basis = last_close_basis_;
        for (const auto &[id, s] : stocks_)
            if (s.pos.qty > 0)
                p.stock_target[id] = idxarb::CloseTarget(s.pos.qty, open_c, open_c - b);
        plan_ = std::move(p);
        app_logger->info("IDX bot {}: KAPANIŞ partisi {} kontrat, baz {:.2f} (vadeli ask {:.2f}, endeks bid {:.2f}), açık {}",
                         id_, b, last_close_basis_, fa, snap.bid, open_c);
    }
    else if (!CloseOnlyLocked() && open_c < params_.max_contracts && std::isfinite(last_open_basis_) &&
             last_open_basis_ >= params_.open_basis)
    {
        const int64_t b = std::min(params_.batch_contracts, params_.max_contracts - open_c);
        Plan p;
        p.open = true;
        p.contracts = b;
        p.fut_target = fut_.qty - b;
        p.basis = last_open_basis_;
        for (const auto &[id, s] : stocks_)
            if (s.shares > 0)
            {
                const int64_t t = idxarb::OpenTarget(s.pos.qty, s.shares, open_c, b, params_.multiplier, divisor_);
                if (t != s.pos.qty)
                    p.stock_target[id] = t;
            }
        plan_ = std::move(p);
        app_logger->info("IDX bot {}: AÇILIŞ partisi {} kontrat, baz {:.2f} (vadeli bid {:.2f}, endeks ask {:.2f}), açık {}",
                         id_, b, last_open_basis_, fb, snap.ask, open_c);
    }
    else
        return;

    MarkPublish();
    SendRoundLocked(now);
}

bool IndexArbBot::PlanCompleteLocked() const
{
    if (fut_.qty != plan_->fut_target)
        return false;
    for (const auto &[id, t] : plan_->stock_target)
    {
        auto it = stocks_.find(id);
        const int64_t q = it != stocks_.end() ? it->second.pos.qty : 0;
        if (q != t)
            return false;
    }
    return true;
}

void IndexArbBot::ContinuePlanLocked(Clock::time_point now)
{
    if (PlanCompleteLocked())
    {
        app_logger->info("IDX bot {}: {} partisi tamamlandı ({} tur); vadeli {} kontrat", id_,
                         plan_->open ? "açılış" : "kapanış", plan_->rounds, fut_.qty);
        (plan_->open ? batches_open_ : batches_close_)++;
        plan_.reset();
        last_batch_end_ = now;
        MarkPublish();
        return;
    }
    if (now - plan_->last_round < std::chrono::milliseconds(params_.retry_delay_ms))
        return;
    if (plan_->rounds > params_.max_retries)
    {
        PauseLocked("Parti " + std::to_string(plan_->rounds) + " turda tamamlanamadı; bacaklar dengesiz olabilir");
        return;
    }
    SendRoundLocked(now);
}

void IndexArbBot::SendRoundLocked(Clock::time_point now)
{
    plan_->rounds++;
    plan_->last_round = now;

    std::vector<OrderReq> reqs;
    const int64_t fd = plan_->fut_target - fut_.qty;
    if (fd != 0)
    {
        // Vadeli hiçbir zaman long'a dönmez ve maks pozisyonu aşmaz (hedef zaten bu aralıkta)
        if (fut_continuous_)
            reqs.push_back({true, fut_book_->OrderBookID, fut_book_, fd > 0, std::llabs(fd)});
    }
    for (const auto &[id, t] : plan_->stock_target)
    {
        auto it = stocks_.find(id);
        if (it == stocks_.end())
            continue;
        const Stock &s = it->second;
        int64_t d = t - s.pos.qty;
        if (d < 0)
            d = -std::min(-d, s.pos.qty); // eldekinden fazlası asla satılmaz
        if (d == 0 || !s.book || !s.continuous)
            continue;
        reqs.push_back({false, id, s.book, d > 0, std::llabs(d)});
    }

    for (const auto &r : reqs)
        if (!SendOneLocked(r))
            break;
    MarkPublish();
}

bool IndexArbBot::SendOneLocked(const OrderReq &r)
{
    const uint32_t touch = r.buy ? r.book->RawAsk() : r.book->RawBid();
    if (touch == 0)
        return true; // karşı taraf boş: bu turda atla
    const uint32_t px = r.book->ShiftTicks(touch, r.buy ? params_.ticks : -params_.ticks);
    if (px == 0)
    {
        app_logger->warn("IDX bot {}: {} fiyat kademesi hesaplanamadı (ladder yok?)", id_, r.book->Sym);
        return true;
    }

    if (params_.dry_run)
    {
        ApplyFillLocked(r.fut, r.book_id, r.buy, r.qty, r.book->ToDouble(touch));
        app_logger->info("IDX bot {} [dry-run]: {} {} {} @ {} (limit {})", id_, r.buy ? "AL" : "SAT", r.qty, r.book->Sym,
                         r.book->ToDouble(touch), r.book->ToDouble(px));
        return true;
    }

    OuchClient *client = sender_ || !account_ ? nullptr : (r.fut ? account_->GetVIOPClient() : account_->GetPAYClient());
    if (!client && !sender_)
    {
        PauseLocked(std::string(r.fut ? "VİOP" : "Pay") + " OUCH bağlantısı yok");
        return false;
    }
    const uint32_t no = NextOrderNoLocked();
    if (no == 0)
        return false;
    const auto token = OrderTokenManager::GenerateBotToken(kJobType, r.fut ? 'V' : 'S', id_, no);
    try
    {
        auto order = sender_ ? sender_(*r.book, r.fut, r.buy, r.qty, px, token)
                             : client->SendOrder(static_cast<uint32_t>(r.book->OrderBookID), id_, r.qty, px, token,
                                                 r.buy ? "B" : "S", r.book->Sym, "", kTifIOC, r.book->PriceMultiplier(),
                                                 r.book->ContractSize);
        if (!order)
            throw std::runtime_error("emir oluşturulamadı");
        InFlight f;
        f.order = order;
        f.fut = r.fut;
        f.book_id = r.book_id;
        f.buy = r.buy;
        f.qty = r.qty;
        f.sent = Clock::now();
        inflight_.emplace(order.get(), std::move(f));
        return true;
    }
    catch (const std::exception &e)
    {
        PauseLocked(std::string("Emir gönderilemedi (") + r.book->Sym + "): " + e.what());
        return false;
    }
}

uint32_t IndexArbBot::NextOrderNoLocked()
{
    const uint32_t today = idxarb::TodayYmd();
    if (seq_date_ != today)
    {
        seq_date_ = today;
        order_seq_ = 0;
    }
    if (order_seq_ + 1 >= kMaxOrderNo)
    {
        PauseLocked("Günlük emir numarası sınırına ulaşıldı");
        return 0;
    }
    return ++order_seq_;
}

void IndexArbBot::ApplyFillLocked(bool fut, uint64_t book_id, bool buy, int64_t qty, double price)
{
    const int64_t sq = buy ? qty : -qty;
    if (fut)
    {
        fut_.Fill(sq, price, params_.multiplier);
        return;
    }
    auto it = stocks_.find(book_id);
    if (it == stocks_.end())
    {
        auto &s = stocks_[book_id];
        s.book_id = book_id;
        s.book = OrderBookStore::GetInstance().GetBookByID(static_cast<uint32_t>(book_id));
        s.code = s.book ? StripE(s.book->Sym) : std::to_string(book_id);
        it = stocks_.find(book_id);
    }
    it->second.pos.Fill(sq, price, 1.0);
    MarkPublish();
}

// ---------------------------------------------------------------- OUCH yanıtları

void IndexArbBot::HandleAccepted(const OrderTokenInfo, std::shared_ptr<exch_order>) {}

void IndexArbBot::HandleExecution(const OrderTokenInfo &, const std::shared_ptr<exch_order> &order,
                                  const std::shared_ptr<exch_execution> &tx)
{
    std::lock_guard<std::mutex> lk(mutex_);
    auto it = inflight_.find(order.get());
    if (it == inflight_.end())
    {
        app_logger->warn("IDX bot {}: takipte olmayan emrin gerçekleşmesi yok sayıldı: {} {} adet", id_, order->OrderToken,
                         tx->Quantity);
        return;
    }
    InFlight &f = it->second;
    if (!f.matches.insert(tx->MatchID).second)
        return; // tekrar (replay)
    const int64_t q = static_cast<int64_t>(tx->Quantity);
    auto book = f.fut ? fut_book_ : (stocks_.contains(f.book_id) ? stocks_[f.book_id].book : nullptr);
    const double price = book ? book->ToDouble(tx->Price)
                              : tx->Price / (order->PriceMultiplier > 0 ? order->PriceMultiplier : 1.0);
    ApplyFillLocked(f.fut, f.book_id, f.buy, q, price);
    f.filled += q;
    if (f.filled >= f.qty)
        inflight_.erase(it);
    MarkPublish();
}

void IndexArbBot::HandleCanceled(const OrderTokenInfo, std::shared_ptr<exch_order> order)
{
    std::lock_guard<std::mutex> lk(mutex_);
    auto it = inflight_.find(order.get());
    if (it == inflight_.end())
        return;
    if (it->second.filled < it->second.qty)
        app_logger->info("IDX bot {}: IOC kalanı iptal: {} {}/{}", id_, order->Symbol, it->second.filled, it->second.qty);
    inflight_.erase(it);
}

void IndexArbBot::HandleOrderRejected(const OrderTokenInfo, std::shared_ptr<exch_order> order)
{
    std::lock_guard<std::mutex> lk(mutex_);
    auto it = inflight_.find(order.get());
    if (it != inflight_.end())
        inflight_.erase(it);
    PauseLocked("Emir reddedildi: " + order->Symbol + " (" + std::to_string(order->CancelReason) + ") " + order->Description);
}

void IndexArbBot::HandleBookStateChanged(int64_t bookID, const std::string &newState)
{
    std::lock_guard<std::mutex> lk(mutex_);
    if (fut_book_ && static_cast<int64_t>(fut_book_->OrderBookID) == bookID)
    {
        fut_continuous_ = newState == kFutContinuous;
        MarkPublish();
        return;
    }
    auto it = stocks_.find(static_cast<uint64_t>(bookID));
    if (it != stocks_.end())
        it->second.continuous = newState == kStockContinuous;
}

// ---------------------------------------------------------------- Rapor

nlohmann::json IndexArbBot::Report() const
{
    std::lock_guard<std::mutex> lk(mutex_);
    return ReportLocked();
}

nlohmann::json IndexArbBot::ReportLocked() const
{
    nlohmann::json r;
    r["reason"] = reason_;
    r["dry_run"] = params_.dry_run;
    r["open_contracts"] = -fut_.qty;
    r["fut"] = {{"symbol", params_.future}, {"qty", fut_.qty}, {"avg", fut_.avg}, {"realized", fut_.realized}};

    // Gerçekleşmemiş K/Z: pozisyonu şu an kapatma fiyatıyla (vadeli short → ask, hisse long → bid)
    double realized = fut_.realized, cost = 0, unrealized = 0;
    bool unrealized_ok = true;
    if (fut_.qty != 0)
    {
        const double mark = fut_.qty < 0 ? last_fut_ask_ : last_fut_bid_;
        if (mark > 0)
            unrealized += static_cast<double>(fut_.qty) * (mark - fut_.avg) * params_.multiplier;
        else
            unrealized_ok = false;
    }
    auto stocks = nlohmann::json::array();
    std::vector<const Stock *> sorted;
    for (const auto &[_, s] : stocks_)
        sorted.push_back(&s);
    std::sort(sorted.begin(), sorted.end(), [](auto *a, auto *b) { return a->code < b->code; });
    for (const Stock *s : sorted)
    {
        realized += s->pos.realized;
        cost += static_cast<double>(s->pos.qty) * s->pos.avg;
        const uint32_t bid_raw = s->book ? s->book->RawBid() : 0;
        const double bid = bid_raw ? s->book->ToDouble(bid_raw) : 0;
        if (s->pos.qty != 0)
        {
            if (bid > 0)
                unrealized += static_cast<double>(s->pos.qty) * (bid - s->pos.avg);
            else
                unrealized_ok = false;
        }
        if (s->pos.qty == 0 && s->pos.realized == 0 && !(plan_ && plan_->stock_target.contains(s->book_id)))
            continue;
        stocks.push_back({{"code", s->code},
                          {"book_id", s->book_id},
                          {"qty", s->pos.qty},
                          {"avg", s->pos.avg},
                          {"realized", s->pos.realized},
                          {"shares", s->shares},
                          {"bid", bid}});
    }
    r["stocks"] = std::move(stocks);
    r["basket_cost"] = cost;
    r["realized_pnl"] = realized;
    // Bir bacakta fiyat yoksa null (yanıltıcı değer gösterilmesin)
    r["unrealized_pnl"] = unrealized_ok ? nlohmann::json(unrealized) : nlohmann::json(nullptr);

    r["basis_open"] = NumOrNull(last_open_basis_);
    r["basis_close"] = NumOrNull(last_close_basis_);
    r["index_bid"] = last_index_bid_;
    r["index_ask"] = last_index_ask_;
    r["fut_bid"] = last_fut_bid_;
    r["fut_ask"] = last_fut_ask_;
    r["divisor"] = divisor_;

    r["close_only"] = CloseOnlyLocked();
    r["expire_date"] = fut_book_ ? fut_book_->ExpireDate : 0;
    r["days_to_expiry"] = days_to_expiry_ == INT32_MIN ? nlohmann::json(nullptr) : nlohmann::json(days_to_expiry_);
    r["fut_continuous"] = fut_continuous_;

    if (plan_)
    {
        nlohmann::json t = nlohmann::json::object();
        for (const auto &[id, v] : plan_->stock_target)
            t[std::to_string(id)] = v;
        r["plan"] = {{"open", plan_->open},     {"contracts", plan_->contracts}, {"fut_target", plan_->fut_target},
                     {"rounds", plan_->rounds}, {"basis", plan_->basis},         {"targets", std::move(t)}};
    }
    else
        r["plan"] = nullptr;
    r["inflight"] = inflight_.size();
    r["batches_open"] = batches_open_;
    r["batches_close"] = batches_close_;
    r["order_seq"] = order_seq_;
    r["seq_date"] = seq_date_;
    r["updated"] = NowMs();
    return r;
}

std::vector<uint8_t> IndexArbBot::serialize() const
{
    std::string status, params, report;
    {
        std::lock_guard<std::mutex> lk(mutex_);
        status = status_;
        params = params_valid_ ? params_.to_string() : "{}";
        report = ReportLocked().dump();
    }
    flatbuffers::FlatBufferBuilder fb(1024);
    auto job = spreadgw::CreateJob(fb, id_, fb.CreateString(kTypeName), account_id_, fb.CreateString(owner_),
                                   fb.CreateString(name_), fb.CreateString(status), fb.CreateString(params),
                                   fb.CreateString(report));
    spreadgw::EnvelopeBuilder env(fb);
    env.add_timestamp(NowMs());
    env.add_content_type(spreadgw::MessageContent_Job);
    env.add_content(job.Union());
    fb.Finish(env.Finish());
    return std::vector<uint8_t>(fb.GetBufferPointer(), fb.GetBufferPointer() + fb.GetSize());
}
