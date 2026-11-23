#include "FRABot.h"
#include "PairStore.hpp"
#include "DSGateway.hpp"

#include <algorithm>
#include <cmath>

namespace
{
constexpr const char *kContinuousState = "VIOP_SUREKLI_MZYD";

// Borsaya giden cagrilar baglanti kopukken exception atabiliyor (OuchClient::SendOrder).
// Bu exception'in order book notify dongusune sizmasini engelliyoruz.
template <typename F>
bool guarded_exch_call(long bot_id, const char *what, F &&fn)
{
    try
    {
        fn();
        return true;
    }
    catch (const std::exception &ex)
    {
        app_logger->error("FRABot: Bot ID: {} - {} basarisiz: {}", bot_id, what, ex.what());
    }
    catch (...)
    {
        app_logger->error("FRABot: Bot ID: {} - {} basarisiz (bilinmeyen hata)", bot_id, what);
    }
    return false;
}
} // namespace

FRABot::FRABot()
{
}

FRABot::~FRABot()
{
}

void FRABot::Create(const long id, const long account_id, const std::string &name, const std::string &owner, const std::string &parameter_str, const std::string &report_str)
{
    id_ = id;
    accountID_ = account_id;
    name_ = name;
    owner_ = owner;
    status_ = BotStatus::Stopped;
    parameter_ = std::make_shared<fra_parameter>(parameter_str);
    report_ = std::make_shared<fra_report>(report_str);

    if (parameter_->far_current_pos() != 0)
        report_->set_far_current_pos(parameter_->far_current_pos());
    if (parameter_->near_current_pos() != 0)
        report_->set_near_current_pos(parameter_->near_current_pos());

    // order_seq yeni bir alan; eski raporlarda yok. Token tekrarini onlemek
    // icin en az eski sayac (trade_count) kadar ileriden basliyoruz.
    if (report_->order_seq() < report_->trade_count())
        report_->set_order_seq(report_->trade_count());

    SeedPositionTrackers();
}

// Rapordaki / parametredeki pozisyonu pozisyon takipcilerine yukler.
// Bu yapilmazsa ilk gerceklesmede takipci kendi (sifir) degerini rapora geri
// yazip disaridan verilen pozisyonu sessizce siliyordu.
void FRABot::SeedPositionTrackers()
{
    pos_tracker_far_.seedOpenPosition(report_->far_current_pos(), report_->far_avg_price());
    pos_tracker_near_.seedOpenPosition(report_->near_current_pos(), report_->near_avg_price());
}

void FRABot::Update(const std::string &status, const std::string &parameter_str)
{
    std::unique_lock<std::shared_mutex> lock(_mutex);

    if (!status.empty())
    {
        if (status == BotStatusRequest::Pause)
        {
            // Duraklatirken acik emirleri piyasada birakmiyoruz, ama aboneligi
            // koruyoruz ki Resume ile kaldigi yerden devam edebilsin.
            CancelOpenFarOrders();
            status_ = BotStatus::Paused;
            halted_by_state_ = false;
        }
        else if (status == BotStatusRequest::Stop)
        {
            StopLocked(true);
        }
        else if (status == BotStatusRequest::Resume)
        {
            // Stop sonrasi aboneligimiz kalkmis olabilir; o durumda yeniden kur.
            if (!subscribed_)
                StartLocked();
            else
                status_ = BotStatus::Running;
            halted_by_state_ = false;
        }
        else if (status == BotStatusRequest::Start)
        {
            StartLocked();
        }
    }

    if (!parameter_str.empty())
        parameter_ = std::make_shared<fra_parameter>(parameter_str);

    // Manuel pozisyon duzeltmesi hem rapora hem pozisyon takipcisine islenmeli.
    if (parameter_->far_current_pos() != 0)
    {
        report_->set_far_current_pos(parameter_->far_current_pos());
        pos_tracker_far_.seedOpenPosition(parameter_->far_current_pos(), report_->far_avg_price());
    }

    if (parameter_->near_current_pos() != 0)
    {
        report_->set_near_current_pos(parameter_->near_current_pos());
        pos_tracker_near_.seedOpenPosition(parameter_->near_current_pos(), report_->near_avg_price());
    }

    DSGateway::instance().send_object(shared_from_this());
}

void FRABot::ClearFarBuy()
{
    far_buy_order = nullptr;
    buy_replacing = false;
    report_->set_buy_order_price(0.0);
}

void FRABot::ClearFarSell()
{
    far_sell_order = nullptr;
    sell_replacing = false;
    report_->set_sell_order_price(0.0);
}

void FRABot::CancelOpenFarOrders()
{
    if (far_buy_order && far_buy_order->LeavesQty > 0)
        guarded_exch_call(GetID(), "far buy iptali", [&]
                          { account_->GetVIOPClient()->CancelOrderByToken(far_buy_order->OrigOrderToken); });

    if (far_sell_order && far_sell_order->LeavesQty > 0)
        guarded_exch_call(GetID(), "far sell iptali", [&]
                          { account_->GetVIOPClient()->CancelOrderByToken(far_sell_order->OrigOrderToken); });
}

void FRABot::CancelHedgeOrders()
{
    for (auto &h : near_orders_)
    {
        if (!h.order || h.order->LeavesQty <= 0 || h.cancel_sent)
            continue;

        h.cancel_sent = guarded_exch_call(GetID(), "hedge emri iptali", [&]
                                          { account_->GetVIOPClient()->CancelOrderByToken(h.order->OrigOrderToken); });
    }
}

// unsubscribe=false: order book notify dongusunun *icinden* cagrildiginda
// abone listesini degistirmemek icin kullanilir.
void FRABot::StopLocked(bool unsubscribe)
{
    if (status_ == BotStatus::Stopped)
        return;

    app_logger->info("FRABot: Stopping bot ID: {}", GetID());

    if (unsubscribe && subscribed_)
    {
        auto self = shared_from_this();
        if (far_order_book_)
            far_order_book_->Unsubscribe(self);
        if (near_order_book_)
            near_order_book_->Unsubscribe(self);
        subscribed_ = false;
    }

    CancelOpenFarOrders();

    const long far_pos = pos_tracker_far_.getOpenQuantity();
    const long near_pos = pos_tracker_near_.getOpenQuantity();
    if (far_pos + near_pos != 0)
        app_logger->error("FRABot: Bot ID: {} hedge'lenmemis pozisyonla duruyor. Far: {}, Near: {}",
                          GetID(), far_pos, near_pos);

    CancelHedgeOrders();

    // Pointer'lari birakmiyoruz: iptal teyitleri (HandleCanceled) hala
    // bu emirlerle eslesmeli.
    status_ = BotStatus::Stopped;
    halted_by_state_ = false;
    app_logger->info("FRABot: Stopped bot ID: {}", GetID());
    DSGateway::instance().send_object(shared_from_this());
}

// Calismayi durdurur ama aboneligi korur; notify dongusu icinden guvenli.
void FRABot::HaltLocked(const char *reason, bool resumable)
{
    if (status_ != BotStatus::Running)
        return;

    app_logger->warn("FRABot: Bot ID: {} duraklatiliyor: {}", GetID(), reason);
    CancelOpenFarOrders();
    status_ = BotStatus::Paused;
    halted_by_state_ = resumable;
    DSGateway::instance().send_object(shared_from_this());
}

void FRABot::Stop()
{
    std::unique_lock<std::shared_mutex> lock(_mutex);
    StopLocked(true);
}

void FRABot::Cancel()
{
    std::unique_lock<std::shared_mutex> lock(_mutex);
    StopLocked(true);
    status_ = BotStatus::Canceled;
    DSGateway::instance().send_object(shared_from_this());
}

long FRABot::GetID() const
{
    return id_;
}

long FRABot::GetAccountID() const
{
    return accountID_;
}

BotType FRABot::GetType() const
{
    return BotType::FRA;
}

std::string FRABot::GetName() const
{
    return name_;
}

std::string FRABot::GetOwner() const
{
    return owner_;
}

std::string FRABot::GetStatus() const
{
    std::shared_lock<std::shared_mutex> lock(_mutex);
    return status_;
}

const std::shared_ptr<Account> &FRABot::GetAccount() const
{
    return account_;
}

std::shared_ptr<fra_parameter> FRABot::GetParameter() const
{
    return parameter_;
}

std::shared_ptr<fra_report> FRABot::GetReport() const
{
    return report_;
}

// trade_count kullanici tarafindaki islem sayaci; token sirasi ayri tutuluyor
// ki replace'ler islem adedini sisirmesin. order_seq rapora yazildigi icin
// restart sonrasi da artarak devam eder (token tekrari olmaz).
std::string FRABot::NextOrderToken(char direction)
{
    const long seq = report_->order_seq() + 1;
    report_->set_order_seq(seq);
    return OrderTokenManager::GenerateBotToken('F', direction, GetID(), static_cast<uint32_t>(seq));
}

double FRABot::FloorToTick(double price)
{
    const double step = far_order_book_->GetPriceStep(price);
    if (step <= 0)
        return price;
    const double ticks = std::floor(price / step + 1e-9);
    return far_order_book_->ToDouble(far_order_book_->ToInt(ticks * step));
}

double FRABot::CeilToTick(double price)
{
    const double step = far_order_book_->GetPriceStep(price);
    if (step <= 0)
        return price;
    const double ticks = std::ceil(price / step - 1e-9);
    return far_order_book_->ToDouble(far_order_book_->ToInt(ticks * step));
}

void FRABot::HandleAccepted(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    std::unique_lock<std::shared_mutex> lock(_mutex);

    if (tokinfo.Market != 'F' || !far_order_book_)
        return;

    calc_current_spread();
    DSGateway::instance().send_object(shared_from_this());
}

void FRABot::HandleCanceled(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    std::unique_lock<std::shared_mutex> lock(_mutex);

    if (far_buy_order && far_buy_order->OrderID == order->OrderID)
    {
        app_logger->warn("FRABot: Bot ID: {} far buy emri iptal edildi. Token: {}", GetID(), far_buy_order->OrderToken);
        ClearFarBuy();
    }
    else if (far_sell_order && far_sell_order->OrderID == order->OrderID)
    {
        app_logger->warn("FRABot: Bot ID: {} far sell emri iptal edildi. Token: {}", GetID(), far_sell_order->OrderToken);
        ClearFarSell();
    }
    else
    {
        PruneNearOrders();
        // Iptal olan bir hedge emri varsa acik kalan risk yeniden hedge'lenmeli.
        SyncHedge();
    }

    calc_current_spread();
    DSGateway::instance().send_object(shared_from_this());
}

void FRABot::HandleExecution(const OrderTokenInfo &tokinfo, const std::shared_ptr<exch_order> &order, const std::shared_ptr<exch_execution> &transaction)
{
    std::unique_lock<std::shared_mutex> lock(_mutex);

    if (tokinfo.Market == 'F')
    {
        if (!far_order_book_)
            return;

        pos_tracker_far_.addExecution(transaction->Quantity,
                                      far_order_book_->ToDouble(transaction->Price), order->Side, transaction->TimeStamp);

        report_->set_far_current_pos(pos_tracker_far_.getOpenQuantity());
        report_->set_trade_count(report_->trade_count() + 1);

        if (order->LeavesQty == 0)
        {
            if (order->Side == "B")
                ClearFarBuy();
            else if (order->Side == "S")
                ClearFarSell();
        }

        // Yakin vade bacagini net pozisyona gore esitle.
        SyncHedge();

        // Limite deginca sadece pozisyonu buyuten tarafi cekiyoruz; karsi taraf
        // pozisyonu kapatmak icin piyasada kalmali.
        const long far_pos = report_->far_current_pos();
        if (order->Side == "B" && far_pos > 0 && far_pos >= parameter_->max_position())
        {
            if (far_buy_order && far_buy_order->LeavesQty > 0)
                guarded_exch_call(GetID(), "far buy iptali (max pozisyon)", [&]
                                  { account_->GetVIOPClient()->CancelOrderByToken(far_buy_order->OrigOrderToken); });
            app_logger->warn("FRABot: Bot ID: {} max pozisyon limitine ulasti. Far pos: {}", GetID(), far_pos);
            buy_close_mode_ = true;
        }
        else if (order->Side == "S" && far_pos < 0 && std::abs(far_pos) >= parameter_->max_position())
        {
            if (far_sell_order && far_sell_order->LeavesQty > 0)
                guarded_exch_call(GetID(), "far sell iptali (max pozisyon)", [&]
                                  { account_->GetVIOPClient()->CancelOrderByToken(far_sell_order->OrigOrderToken); });
            app_logger->warn("FRABot: Bot ID: {} max pozisyon limitine ulasti. Far pos: {}", GetID(), far_pos);
            sell_close_mode_ = true;
        }
    }
    else if (tokinfo.Market == 'N')
    {
        if (!near_order_book_)
            return;

        pos_tracker_near_.addExecution(transaction->Quantity,
                                       near_order_book_->ToDouble(transaction->Price), order->Side, transaction->TimeStamp);
        report_->set_near_current_pos(pos_tracker_near_.getOpenQuantity());

        PruneNearOrders();
        // Kismi dolan hedge'in kalani icin tekrar dene.
        SyncHedge();
    }

    CalcReport();

    if (buy_close_mode_ && report_->far_current_pos() <= 0)
        buy_close_mode_ = false;

    if (sell_close_mode_ && report_->far_current_pos() >= 0)
        sell_close_mode_ = false;

    DSGateway::instance().send_object(shared_from_this());
}

void FRABot::HandleReplaced(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    std::unique_lock<std::shared_mutex> lock(_mutex);

    if (order->Side == "B")
        buy_replacing = false;
    else if (order->Side == "S")
        sell_replacing = false;

    calc_current_spread();
    DSGateway::instance().send_object(shared_from_this());
}

void FRABot::HandleReplaceRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    std::unique_lock<std::shared_mutex> lock(_mutex);

    if (order->Side == "B")
        buy_replacing = false;
    else if (order->Side == "S")
        sell_replacing = false;
}

void FRABot::HandleOrderRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    std::unique_lock<std::shared_mutex> lock(_mutex);

    app_logger->warn("FRABot: Order Rejected for Bot ID: {}, Token: {}, Reason: {}", GetID(), order->OrderToken, order->Description);

    // Reddedilen emrin pointer'i temizlenmezse o taraf bir daha emir
    // gonderemez (far_*_order nullptr olmadigi icin) ve replace de edilemez.
    // Red halinde OrderID henuz atanmadigi icin token uzerinden esliyoruz.
    if (far_buy_order && far_buy_order->OrderToken == order->OrderToken)
    {
        ClearFarBuy();
    }
    else if (far_sell_order && far_sell_order->OrderToken == order->OrderToken)
    {
        ClearFarSell();
    }
    else
    {
        PruneNearOrders();
        const long far_pos = pos_tracker_far_.getOpenQuantity();
        const long near_pos = pos_tracker_near_.getOpenQuantity();
        if (far_pos + near_pos != 0)
            app_logger->error("FRABot: Bot ID: {} hedge emri reddedildi, acik risk var. Far: {}, Near: {}",
                              GetID(), far_pos, near_pos);
        SyncHedge();
    }

    calc_current_spread();
    DSGateway::instance().send_object(shared_from_this());
}

void FRABot::calc_current_spread()
{
    if (!far_order_book_ || !near_order_book_)
        return;

    uint32_t my_buy_order_price = 0;
    uint32_t my_sell_order_price = 0;
    long my_buy_spread = 0;
    long my_sell_spread = 0;

    const double near_bid = near_order_book_->Bid();
    const double near_ask = near_order_book_->Ask();

    if (far_buy_order && far_buy_order->LeavesQty > 0)
    {
        my_buy_order_price = far_buy_order->Price;
        my_buy_spread = (long)std::round((far_order_book_->ToDouble(my_buy_order_price) - near_bid) * 100);
    }
    if (far_sell_order && far_sell_order->LeavesQty > 0)
    {
        my_sell_order_price = far_sell_order->Price;
        my_sell_spread = (long)std::round((far_order_book_->ToDouble(my_sell_order_price) - near_ask) * 100);
    }

    report_->set_buy_order_price(far_order_book_->ToDouble(my_buy_order_price));
    report_->set_sell_order_price(far_order_book_->ToDouble(my_sell_order_price));

    report_->set_buy_order_spread(my_buy_spread);
    report_->set_sell_order_spread(my_sell_spread);
}

// ---------------------------------------------------------------------------
// Hedge (yakin vade) bacagi
// ---------------------------------------------------------------------------

void FRABot::PruneNearOrders()
{
    near_orders_.erase(std::remove_if(near_orders_.begin(), near_orders_.end(),
                                      [](const HedgeOrder &h)
                                      { return !h.order || h.order->LeavesQty <= 0; }),
                       near_orders_.end());
}

// Canli hedge emirlerinin net bekleyen miktari (alis +, satis -)
long FRABot::PendingNearQty() const
{
    long pending = 0;
    for (const auto &h : near_orders_)
    {
        if (!h.order || h.order->LeavesQty <= 0)
            continue;
        pending += (h.order->Side == "B") ? h.order->LeavesQty : -h.order->LeavesQty;
    }
    return pending;
}

// Far pozisyonunu notrleyecek kalan hedge miktarini hesaplayip gonderir.
// Net calistigi icin kismi dolan / iptal olan / reddedilen hedge'leri
// kendiliginden telafi eder.
void FRABot::SyncHedge()
{
    if (!near_order_book_ || !account_)
        return;

    // Durdurulmus bot yeni emir gondermemeli. (Stop, hedge emirlerini iptal
    // ediyor; iptal teyidi HandleCanceled -> SyncHedge zincirini tetikliyor.)
    if (status_ == BotStatus::Stopped || status_ == BotStatus::Canceled || status_ == BotStatus::Done)
        return;

    const long far_pos = pos_tracker_far_.getOpenQuantity();
    const long near_pos = pos_tracker_near_.getOpenQuantity();
    const long residual = -far_pos - near_pos - PendingNearQty();

    if (residual == 0)
        return;

    const bool buy = residual > 0;
    const uint32_t price = buy ? near_order_book_->RawAsk() : near_order_book_->RawBid();
    if (price == 0)
    {
        app_logger->error("FRABot: Bot ID: {} hedge gonderilemiyor, yakin vadede karsi taraf bos. Acik risk: {}",
                          GetID(), residual);
        return;
    }

    const long qty = std::abs(residual);
    const auto token = NextOrderToken('N');

    std::shared_ptr<exch_order> ord;
    guarded_exch_call(GetID(), "hedge emri gonderimi", [&]
                      { ord = account_->GetVIOPClient()->SendOrder(
                            near_order_book_->OrderBookID,
                            GetID(),
                            qty,
                            price,
                            token,
                            buy ? "B" : "S",
                            near_order_book_->Sym,
                            "", // customer info
                            0,  // time in force
                            near_order_book_->PriceMultiplier(),
                            near_order_book_->ContractSize); });

    if (ord)
        near_orders_.push_back(HedgeOrder{ord, false});
    else
        app_logger->error("FRABot: Bot ID: {} hedge emri gonderilemedi, acik risk: {}", GetID(), residual);
}

// Dolmayan hedge emri piyasa kacinca kuyrukta bayat kaliyor. Iptal ediyoruz;
// iptal teyidi gelince SyncHedge kalan riski guncel fiyattan yeniden gonderir.
void FRABot::RepriceHedgeOrders()
{
    if (!near_order_book_)
        return;

    for (auto &h : near_orders_)
    {
        if (!h.order || h.order->LeavesQty <= 0 || h.cancel_sent)
            continue;

        const uint32_t touch = (h.order->Side == "B") ? near_order_book_->RawAsk() : near_order_book_->RawBid();
        if (touch == 0 || h.order->Price == touch)
            continue;

        h.cancel_sent = guarded_exch_call(GetID(), "bayat hedge emri iptali", [&]
                                          { account_->GetVIOPClient()->CancelOrderByToken(h.order->OrigOrderToken); });
    }
}

// ---------------------------------------------------------------------------

void FRABot::NotifyOrderBookUpdate(uint64_t order_book_id, uint8_t change_type)
{
    std::unique_lock<std::shared_mutex> lock(_mutex);

    if (status_ != BotStatus::Running)
        return;

    if (!near_order_book_ || !far_order_book_ || !account_)
        return;

    if (near_order_book_->getState() != kContinuousState || far_order_book_->getState() != kContinuousState)
        return;

    const double near_bid = near_order_book_->Bid();
    const double near_ask = near_order_book_->Ask();
    const double far_bid = far_order_book_->Bid();
    const double far_ask = far_order_book_->Ask();

    // Tamamen bos defter: gecici, beklemek yeterli.
    if ((near_bid <= 0 && near_ask <= 0) || (far_bid <= 0 && far_ask <= 0))
        return;

    // Tek tarafli defter (tavan/taban): spread hesaplanamaz. Acik emirleri
    // cekip bu tick'i atliyoruz; defter iki tarafli olunca kendiliginden
    // devam ediyoruz. Botu durdurmuyoruz ve ozellikle Unsubscribe ETMIYORUZ -
    // notify dongusunun icindeyken abone listesini degistirmek UB'ydi.
    if (near_bid <= 0 || near_ask <= 0 || far_bid <= 0 || far_ask <= 0)
    {
        if ((far_buy_order && far_buy_order->LeavesQty > 0) ||
            (far_sell_order && far_sell_order->LeavesQty > 0))
        {
            app_logger->warn("FRABot: Bot ID: {} order book tek tarafli, acik emirler cekiliyor", GetID());
            CancelOpenFarOrders();
        }
        return;
    }

    PruneNearOrders();
    SyncHedge();          // once acik riski kapat
    RepriceHedgeOrders(); // dolmayan hedge'i piyasaya yaklastir

    // send_* yeni emir gonderdiyse ayni tick icinde replace denemiyoruz.
    const bool sent_buy = (far_buy_order == nullptr) ? send_buy_order() : false;
    const bool sent_sell = (far_sell_order == nullptr) ? send_sell_order() : false;

    // Yalnizca yakin vade guncellenince degil, uzak vade kaydiginda da
    // yeniden fiyatliyoruz; aksi halde emir bayat fiyatta kaliyordu.
    if (!sent_buy && far_buy_order && far_buy_order->LeavesQty > 0)
        try_replace_far_buy_order();

    if (!sent_sell && far_sell_order && far_sell_order->LeavesQty > 0)
        try_replace_far_sell_order();

    calc_current_spread();
    DSGateway::instance().send_object(shared_from_this());
}

std::optional<uint32_t> FRABot::find_best_price_for_replace_sell()
{
    const double far_bid = far_order_book_->Bid();
    const double near_bid = near_order_book_->Bid();
    const double far_ask = far_order_book_->Ask();
    const double near_ask = near_order_book_->Ask();

    const double price_step = far_order_book_->GetPriceStep(far_ask);
    const double my_sell_price = far_order_book_->ToDouble(far_sell_order->Price);

    // Satis tarafi icin yuksek spread istiyoruz. Acik alis pozisyonu varsa
    // onceligimiz onu min_spread kariyla kapatmak; yoksa piyasa alis spread'i
    // referans aliniyor.
    const long market_buy_spread = (long)std::round((far_bid - near_bid) * 100);

    double ref_spread = static_cast<double>(market_buy_spread);
    if (report_->far_current_pos() > 0)
        ref_spread = report_->open_spread();

    // Inebilecegimiz en dusuk (hala karli) fiyat
    const double min_price = near_ask + ((ref_spread + parameter_->min_spread()) / 100.0);

    double new_price;
    if (my_sell_price <= far_ask)
    {
        // Zaten en iyi satisiz. Bir kademe daha inersek kendi fiyatimizi
        // kovalamis oluruz; yerimizde kaliyoruz.
        new_price = my_sell_price;
    }
    else
    {
        // Onumuzde daha iyi satis var, bir kademe iceri giriyoruz.
        new_price = far_ask - price_step;
    }

    if (new_price < min_price)
        new_price = min_price;

    // Satis tabaninda yukari yuvarliyoruz ki min_spread yarim kademe ihlal edilmesin.
    new_price = CeilToTick(new_price);

    if (new_price <= far_bid) // bid'i ezer -> emir iptal edilecek
        return std::nullopt;

    return far_order_book_->ToInt(new_price);
}

void FRABot::try_replace_far_sell_order()
{
    if (!far_sell_order || far_sell_order->LeavesQty <= 0 || sell_replacing)
        return;

    const auto new_price = find_best_price_for_replace_sell();
    if (!new_price)
    {
        guarded_exch_call(GetID(), "far sell iptali (bid ezilirdi)", [&]
                          { account_->GetVIOPClient()->CancelOrderByToken(far_sell_order->OrigOrderToken); });
        return;
    }

    if (*new_price == far_sell_order->Price)
        return;

    const auto replace_token = NextOrderToken('F');
    sell_replacing = true;
    if (!guarded_exch_call(GetID(), "far sell replace", [&]
                           { account_->GetVIOPClient()->ReplaceOrder(
                                 far_sell_order->OrderToken,
                                 replace_token,
                                 *new_price,
                                 far_sell_order->Quantity); }))
    {
        // Gonderilemediyse bayragi birakmazsak bu taraf bir daha fiyatlanmaz.
        sell_replacing = false;
    }
}

std::optional<uint32_t> FRABot::find_best_price_for_replace_buy()
{
    const double far_bid = far_order_book_->Bid();
    const double near_bid = near_order_book_->Bid();
    const double far_ask = far_order_book_->Ask();
    const double near_ask = near_order_book_->Ask();

    const double price_step = far_order_book_->GetPriceStep(far_bid);
    const double my_buy_price = far_order_book_->ToDouble(far_buy_order->Price);

    // Alis tarafi icin dusuk spread istiyoruz. Acik satis pozisyonu varsa
    // onceligimiz onu min_spread kariyla kapatmak.
    const long market_sell_spread = (long)std::round((far_ask - near_ask) * 100);

    double ref_spread = static_cast<double>(market_sell_spread);
    if (report_->far_current_pos() < 0)
        ref_spread = report_->open_spread();

    // Cikabilecegimiz en yuksek (hala karli) fiyat
    const double max_price = near_bid + ((ref_spread - parameter_->min_spread()) / 100.0);

    double new_price;
    if (my_buy_price >= far_bid)
    {
        // Zaten en iyi alisiz; kendi fiyatimizi yukari kovalamiyoruz.
        new_price = my_buy_price;
    }
    else
    {
        new_price = far_bid + price_step;
    }

    if (new_price > max_price)
        new_price = max_price;

    // Alis tavaninda asagi yuvarliyoruz ki min_spread ihlal edilmesin.
    new_price = FloorToTick(new_price);

    if (new_price >= far_ask) // ask'i ezer -> emir iptal edilecek
        return std::nullopt;

    return far_order_book_->ToInt(new_price);
}

void FRABot::try_replace_far_buy_order()
{
    if (!far_buy_order || far_buy_order->LeavesQty <= 0 || buy_replacing)
        return;

    const auto new_price = find_best_price_for_replace_buy();
    if (!new_price)
    {
        guarded_exch_call(GetID(), "far buy iptali (ask ezilirdi)", [&]
                          { account_->GetVIOPClient()->CancelOrderByToken(far_buy_order->OrigOrderToken); });
        return;
    }

    if (*new_price == far_buy_order->Price)
        return;

    const auto replace_token = NextOrderToken('F');
    buy_replacing = true;
    if (!guarded_exch_call(GetID(), "far buy replace", [&]
                           { account_->GetVIOPClient()->ReplaceOrder(
                                 far_buy_order->OrderToken,
                                 replace_token,
                                 *new_price,
                                 far_buy_order->Quantity); }))
    {
        buy_replacing = false;
    }
}

bool FRABot::send_buy_order()
{
    // Emir ilk gonderilirken spread kontrol ediliyor, min spread saglanmiyorsa
    // emir gonderilmiyor. Sonraki spread kontrolleri replace'te yapiliyor.
    const long market_buy_spread = (long)std::round((far_order_book_->Bid() - near_order_book_->Bid()) * 100);
    const long market_sell_spread = (long)std::round((far_order_book_->Ask() - near_order_book_->Ask()) * 100);

    if (market_sell_spread - market_buy_spread < parameter_->min_spread())
        return false;

    const long limit_qty = parameter_->max_position() - report_->far_current_pos();

    allow_new_buy_order = !(limit_qty <= 0 ||
                            (parameter_->close_only() && report_->far_current_pos() >= 0) ||
                            buy_close_mode_);

    long order_qty = std::min(parameter_->max_order_qty(), limit_qty);
    if (algo_max_qty_ > 0)
        order_qty = std::min(order_qty, algo_max_qty_);

    if (order_qty <= 0 || !allow_new_buy_order)
        return false;

    const uint32_t price = far_order_book_->RawBid();
    if (price == 0)
        return false;

    const auto buy_token = NextOrderToken('F');
    std::shared_ptr<exch_order> ord;
    guarded_exch_call(GetID(), "far buy emri gonderimi", [&]
                      { ord = account_->GetVIOPClient()->SendOrder(
                            far_order_book_->OrderBookID,
                            GetID(),
                            order_qty,
                            price,
                            buy_token,
                            "B",
                            far_order_book_->Sym,
                            "", // customer info
                            0,  // time in force
                            far_order_book_->PriceMultiplier(),
                            far_order_book_->ContractSize); });

    if (!ord)
        return false;

    far_buy_order = ord;
    buy_replacing = false; // yeni emir, eski replace bayragi gecerli degil
    return true;
}

bool FRABot::send_sell_order()
{
    const long market_buy_spread = (long)std::round((far_order_book_->Bid() - near_order_book_->Bid()) * 100);
    const long market_sell_spread = (long)std::round((far_order_book_->Ask() - near_order_book_->Ask()) * 100);

    if (market_sell_spread - market_buy_spread < parameter_->min_spread())
        return false;

    const long limit_qty = parameter_->max_position() + report_->far_current_pos();

    allow_new_sell_order = !(limit_qty <= 0 ||
                             (parameter_->close_only() && report_->far_current_pos() <= 0) ||
                             sell_close_mode_);

    long order_qty = std::min(parameter_->max_order_qty(), limit_qty);
    if (algo_max_qty_ > 0)
        order_qty = std::min(order_qty, algo_max_qty_);

    if (order_qty <= 0 || !allow_new_sell_order)
        return false;

    const uint32_t price = far_order_book_->RawAsk();
    if (price == 0)
        return false;

    const auto sell_token = NextOrderToken('F');
    std::shared_ptr<exch_order> ord;
    guarded_exch_call(GetID(), "far sell emri gonderimi", [&]
                      { ord = account_->GetVIOPClient()->SendOrder(
                            far_order_book_->OrderBookID,
                            GetID(),
                            order_qty,
                            price,
                            sell_token,
                            "S",
                            far_order_book_->Sym,
                            "", // customer info
                            0,  // time in force
                            far_order_book_->PriceMultiplier(),
                            far_order_book_->ContractSize); });

    if (!ord)
        return false;

    far_sell_order = ord;
    sell_replacing = false;
    return true;
}

std::vector<uint8_t> FRABot::serialize() const
{
    // Gateway gonderim thread'i serialize'i sonradan cagiriyor; okurken
    // durumun degismedigine emin olmamiz gerek.
    std::shared_lock<std::shared_mutex> lock(_mutex);

    flatbuffers::FlatBufferBuilder builder;
    auto botOffset = spreadgw::CreateJob(
        builder,
        id_,
        builder.CreateString("FRA"),
        accountID_,
        builder.CreateString(owner_),
        builder.CreateString(name_),
        builder.CreateString(status_),                 // status
        builder.CreateString(parameter_->to_string()), // parameter
        builder.CreateString(report_->to_string()));   // report

    spreadgw::EnvelopeBuilder env_builder(builder);

    env_builder.add_timestamp(std::chrono::duration_cast<std::chrono::milliseconds>(
                                  std::chrono::system_clock::now().time_since_epoch())
                                  .count());
    env_builder.add_content_type(spreadgw::MessageContent_Job);
    env_builder.add_content(botOffset.Union());
    auto envelope_offset = env_builder.Finish();

    builder.Finish(envelope_offset);

    uint8_t *buf = builder.GetBufferPointer();
    size_t size = builder.GetSize();
    return std::vector<uint8_t>(buf, buf + size);
}

void FRABot::CalcReport()
{
    if (!far_order_book_ || !near_order_book_)
        return;

    report_->set_near_current_pos(pos_tracker_near_.getOpenQuantity());
    report_->set_far_current_pos(pos_tracker_far_.getOpenQuantity());

    // Restart sonrasi pozisyon takibinin devam edebilmesi icin ortalamalari da saklıyoruz.
    report_->set_far_avg_price(pos_tracker_far_.getOpenAvgPrice());
    report_->set_near_avg_price(pos_tracker_near_.getOpenAvgPrice());

    const double open_avg_spread = (pos_tracker_far_.getOpenAvgPrice() - pos_tracker_near_.getOpenAvgPrice()) * 100;
    report_->set_open_spread(open_avg_spread);

    const double far_pl = pos_tracker_far_.getTotalClosedPnL() * far_order_book_->ContractSize;
    const double near_pl = pos_tracker_near_.getTotalClosedPnL() * near_order_book_->ContractSize;
    report_->set_pl_tl(std::round((far_pl + near_pl) * 100.0) / 100.0);
}

void FRABot::StartLocked()
{
    if (status_ == BotStatus::Running)
        return;

    app_logger->info("FRABot: Starting Bot ID: {}", GetID());

    auto pairDef = PairStore::GetInstance().GetPairByID(parameter_->pair_id());
    if (!pairDef)
    {
        app_logger->error("FRABot: pairDef bulunamadi, pairID: {}", parameter_->pair_id());
        return;
    }

    account_ = AccountManager::GetInstance().GetAccountById(accountID_);
    if (!account_)
    {
        app_logger->error("FRABot: Account bulunamadi, id: {}", accountID_);
        return;
    }

    if (!account_->GetVIOPClient())
    {
        app_logger->error("FRABot: VIOP OUCH client kapali, account: {}", accountID_);
        return;
    }

    near_order_book_ = OrderBookStore::GetInstance().GetBookByID(pairDef->SpotOBookID);
    far_order_book_ = OrderBookStore::GetInstance().GetBookByID(pairDef->FutureOBookID);

    if (!near_order_book_ || !far_order_book_)
    {
        app_logger->error("FRABot: Near ({}) veya Far ({}) order book bulunamadi, PairID: {}",
                          pairDef->SpotOBookID, pairDef->FutureOBookID, parameter_->pair_id());
        return;
    }

    app_logger->info("FRABot: Bot ID: {} Near: {}, Far: {}", GetID(), near_order_book_->Sym, far_order_book_->Sym);

    if (!subscribed_)
    {
        auto self = std::static_pointer_cast<IOrderBookObserver>(shared_from_this());
        far_order_book_->Subscribe(self);
        near_order_book_->Subscribe(self);
        subscribed_ = true;
    }

    status_ = BotStatus::Running;
    halted_by_state_ = false;
    app_logger->info("FRABot: Started Bot ID: {}", GetID());
    DSGateway::instance().send_object(shared_from_this());
}

void FRABot::Start()
{
    std::unique_lock<std::shared_mutex> lock(_mutex);
    StartLocked();
}

void FRABot::HandleBookStateChanged(int64_t bookID, const std::string &newState)
{
    std::unique_lock<std::shared_mutex> lock(_mutex);

    // BotStore bu callback'i TUM botlara dagitiyor; henuz Start edilmemis
    // bir botta order book pointer'lari null olabilir.
    if (!near_order_book_ || !far_order_book_)
        return;

    if (static_cast<int64_t>(near_order_book_->OrderBookID) != bookID &&
        static_cast<int64_t>(far_order_book_->OrderBookID) != bookID)
        return;

    if (newState != kContinuousState)
    {
        // Sadece durdurmak yetmiyordu: acik emirler piyasada kaliyordu.
        HaltLocked("order book surekli muzayededen cikti", true);
        return;
    }

    // Seans geri geldi; durum degisikligi yuzunden durduysak devam ediyoruz.
    if (halted_by_state_ && status_ == BotStatus::Paused &&
        near_order_book_->getState() == kContinuousState &&
        far_order_book_->getState() == kContinuousState)
    {
        halted_by_state_ = false;
        status_ = BotStatus::Running;
        app_logger->info("FRABot: Bot ID: {} surekli muzayede geri geldi, devam ediyor", GetID());
        DSGateway::instance().send_object(shared_from_this());
    }
}
