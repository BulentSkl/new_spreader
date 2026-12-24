#include "spreads/BaseTicket.hpp"
#include "spreads/MM_Runner.hpp"
#include "spreads/LM_Runner_v2.hpp"
#include "spreads/FF_LM_Runner.hpp"
#include "spreads/FF_MM_Runner.hpp"
#include "PairStore.hpp"

// BaseTicket Implementation
BaseTicket::BaseTicket()
    : ticketID_(0), quantity_(0), cumQty_(0), leavesQty_(0),
      spread_(0.0), avgSpread_(0.0), spotOK_(false), futureOK_(false),
      execType_(ExecutionType::Market), accountID_(-1),
      checkingReplace_(false), locked_(false), isFutureLimitSent_(false),
      timeStamp_(std::chrono::system_clock::now()),
      futExecReceiveTime_(std::chrono::system_clock::time_point::min()),
      spotSentTime_(std::chrono::system_clock::time_point::min()),
      spotAcceptTime_(std::chrono::system_clock::time_point::min()),
      lastLogTime_(std::chrono::system_clock::time_point::min())
{

    // Initialize collections with some capacity for performance
    futureOrders_.reserve(50);
    spotOrders_.reserve(50);
}
bool BaseTicket::AttachBooks()
{
    auto pairDef = PairStore::GetInstance().GetPairByID(pairID_);
    if (!pairDef)
    {
        app_logger->error("AttachBooks: pairDef not found for pairID {} (ticket {})", pairID_, ticketID_);
        return false;
    }

    SetPairType(pairDef->PairType);

    futureOrderBook_ = OrderBookStore::GetInstance().GetBookByID(pairDef->FutureOBookID);
    spotOrderBook_ = OrderBookStore::GetInstance().GetBookByID(pairDef->SpotOBookID);

    auto fut = futureOrderBook_.lock();
    auto spot = spotOrderBook_.lock();
    futureBookRaw_ = fut.get();
    spotBookRaw_ = spot.get();

    if (!fut || !spot)
    {
        app_logger->error("AttachBooks: order book not found for pairID {} (ticket {})", pairID_, ticketID_);
        return false;
    }
    return true;
}

void BaseTicket::CreateRunner()
{
    std::shared_ptr<BaseTicket> self;
    try
    {
        self = shared_from_this();
    }
    catch (const std::bad_weak_ptr &)
    {
        std::cerr << "[BUG] BaseTicket::CreateRunner called on raw (non-shared) pointer!" << std::endl;
        std::terminate(); // ya da assert(false)
    }

    // std::cout << "Creating runner for ticket: " << ticketID_ << "side_:" << side_ << ":" << static_cast<int>(execType_) << std::endl;
    auto pairDef = PairStore::GetInstance().GetPairByID(pairID_);
    if (!pairDef)
    {
        std::cerr << "[FATAL] pairDef is nullptr for pairID = " << pairID_ << ", ticketID = " << ticketID_ << std::endl;
        return;
    }

    SetPairType(pairDef->PairType);

    if (execType_ == ExecutionType::Market)
    {
        if (GetPairType() == PairType::spot_future)
            runner_ = std::make_shared<MM_Runner>(self);
        else if (GetPairType() == PairType::future_future)
            runner_ = std::make_shared<FF_MM_Runner>(self);

        futureOrderBook_ = OrderBookStore::GetInstance().GetBookByID(pairDef->FutureOBookID);
        spotOrderBook_ = OrderBookStore::GetInstance().GetBookByID(pairDef->SpotOBookID);
        futureBookRaw_ = futureOrderBook_.lock().get();
        spotBookRaw_ = spotOrderBook_.lock().get();

        if (spotOrderBook_.lock() && futureOrderBook_.lock())
        {
            futureOrderBook_.lock()->Subscribe(static_cast<std::shared_ptr<IOrderBookObserver>>(runner_));
            spotOrderBook_.lock()->Subscribe(static_cast<std::shared_ptr<IOrderBookObserver>>(runner_));
        }
        else
        {
            std::cerr << "Future or Spot OrderBook not found for PairID: " << pairID_ << std::endl;
        }
    }
    else if (execType_ == ExecutionType::Limit)
    {
        if (GetPairType() == PairType::spot_future)
            runner_ = std::make_shared<LM_Runner_v2>(self);
        else if (GetPairType() == PairType::future_future)
            runner_ = std::make_shared<FF_LM_Runner>(self);

        futureOrderBook_ = OrderBookStore::GetInstance().GetBookByID(pairDef->FutureOBookID);
        spotOrderBook_ = OrderBookStore::GetInstance().GetBookByID(pairDef->SpotOBookID);
        futureBookRaw_ = futureOrderBook_.lock().get();
        spotBookRaw_ = spotOrderBook_.lock().get();

        if (spotOrderBook_.lock() && futureOrderBook_.lock())
        {
            futureOrderBook_.lock()->Subscribe(static_cast<std::shared_ptr<IOrderBookObserver>>(runner_));
            spotOrderBook_.lock()->Subscribe(static_cast<std::shared_ptr<IOrderBookObserver>>(runner_));
        }
        else
        {
            std::cerr << "Future or Spot OrderBook not found for PairID: " << pairID_ << std::endl;
        }
    }

    if (runner_)
    {
        auto acc = AccountManager::GetInstance().GetAccountById(accountID_);
        if (!acc)
        {
            std::cerr << "[ERROR] Account ID not found: " << accountID_ << std::endl;
        }
        runner_->SetAccount(acc);
    }
}

std::shared_ptr<exch_order> BaseTicket::AddOrUpdateOrder(bool isFuture, const std::shared_ptr<exch_order> &order)
{
    if (!order)
    {
        // LogMessage("Null order eklenmeye çalışıldı");
        //  std::cout << "AddOrUpdateOrder -> order parameter = null Ticket: " << std::to_string(ticketID_) << std::endl;
        return nullptr;
    }

    auto &orders = isFuture ? futureOrders_ : spotOrders_;
    auto &ordersMutex = isFuture ? futureOrdersMutex_ : spotOrdersMutex_;

    // Eskiden burada addOrUpdateLocker_ da aliniyordu; korudugu tek sey
    // futLimitOrder_/awaitingFutureLimitToken_ idi, oysa bu ikisi
    // Get/SetFutLimitOrder ve GetAwaitingFutureLimitToken uzerinden zaten
    // kilitsiz okunup yaziliyor - yani gercek bir koruma saglamiyordu, sadece
    // execution yolunda ikinci bir cekisme noktasi yaratiyordu.
    std::unique_lock<std::mutex> ordersLock(ordersMutex);

    // Ayni emir iki kez eklenmesin diye lineer tarama. Koleksiyon 1-5 elemanli
    // oldugu icin bu, hash'lemekten ucuz; ustelik zaten hicbir zaman isabet
    // etmiyor (token her cagride yeni uretiliyor).
    for (const auto &existing : orders)
    {
        if (existing->OrderToken == order->OrderToken)
        {
            if (!futLimitOrder_ && awaitingFutureLimitToken_ == order->OrderToken)
            {
                futLimitOrder_ = order;
            }
            return existing;
        }
    }
    orders.push_back(order);
    return order;
}

void BaseTicket::CalcStatus()
{
    double fut_totPx = 0.0;
    long fut_totQty = 0;
    double spot_totPx = 0.0;
    long spot_totQty = 0;
    long future_leaves = 0;
    long spot_leaves = 0;
    long future_cum_qty = 0;
    long spot_cum_qty = 0;

    // Calculate future totals
    {
        // std::cout << "BaseTicket::CalcStatus - Calculating ticket status..." << std::endl;
        std::lock_guard<std::mutex> lock(futureOrdersMutex_);
        for (size_t i = 0; i < futureOrders_.size();)
        {
            const auto &ord = futureOrders_[i];
            // LeavesQty == 0: emir dolmus, iptal edilmis ya da reddedilmis.
            // Borsa sequenced stream'inde emir kitaptan dustukten sonra o emre
            // ait yeni bir execution gelmez, yani bu degerler bir daha degismez.
            // Katkisini kalici toplama tasi ve map'ten cikar.
            if (ord->LeavesQty == 0)
            {
                retiredFutTotalAmount_ += ord->TotalAmount;
                retiredFutCumQty_ += ord->CumQty;
                // swap-remove: sirali tutmaya gerek yok, silinen yuvaya son
                // eleman geliyor ve ayni index'te islenmeye devam ediyor.
                if (i + 1 != futureOrders_.size())
                    futureOrders_[i] = std::move(futureOrders_.back());
                futureOrders_.pop_back();
                continue;
            }
            // Σ(price×qty) ve Σqty order üzerinde inkremental tutuluyor
            // (exch_order::AddExecution), execution listesini gezmeye gerek yok.
            fut_totPx += static_cast<double>(ord->TotalAmount);
            fut_totQty += static_cast<long>(ord->CumQty);
            future_leaves += ord->LeavesQty;
            future_cum_qty += ord->CumQty;
            ++i;
        }
        fut_totPx += static_cast<double>(retiredFutTotalAmount_);
        fut_totQty += static_cast<long>(retiredFutCumQty_);
        future_cum_qty += retiredFutCumQty_;
    }

    // Calculate spot totals
    {
        std::lock_guard<std::mutex> lock(spotOrdersMutex_);
        for (size_t i = 0; i < spotOrders_.size();)
        {
            const auto &ord = spotOrders_[i];
            if (ord->LeavesQty == 0)
            {
                retiredSpotTotalAmount_ += ord->TotalAmount;
                retiredSpotCumQty_ += ord->CumQty;
                if (i + 1 != spotOrders_.size())
                    spotOrders_[i] = std::move(spotOrders_.back());
                spotOrders_.pop_back();
                continue;
            }
            spot_totPx += static_cast<double>(ord->TotalAmount);
            spot_totQty += static_cast<long>(ord->CumQty);
            spot_leaves += ord->LeavesQty;
            spot_cum_qty += ord->CumQty;
            ++i;
        }
        spot_totPx += static_cast<double>(retiredSpotTotalAmount_);
        spot_totQty += static_cast<long>(retiredSpotCumQty_);
        spot_cum_qty += retiredSpotCumQty_;
    }

    if (spot_totPx > 0 && spot_totQty > 0 && fut_totPx > 0 && fut_totQty > 0)
    {
        double avgSpot = (spot_totPx / spot_totQty) / spotBookRaw_->PriceMultiplier();
        double avgFut = (fut_totPx / fut_totQty) / futureBookRaw_->PriceMultiplier();
        //  std::cout << "Future Totals - Price: " << fut_totPx << ", Qty: " << fut_totQty << "Avg:" << avgFut << std::endl;
        //  std::cout << "Spot Totals - Price: " << spot_totPx << ", Qty: " << spot_totQty << "Avg:" << avgSpot << std::endl;
        avgSpread_ = (avgFut - avgSpot) * 100.0;
        //  std::cout << "Avg Spread: " << avgSpread_ << std::endl;
    }

    cumQty_ = future_cum_qty;
    leavesQty_ = quantity_ - cumQty_;

    // Kapanmis ticket'a iptalden sonra gelen dolum (ornegin bekleyen spot bacagi) toplamlara
    // islenir ama ticket'i yeniden acmaz: kalan 0, durum aynen kalir.
    if (leavesQty_ > 0 && (status_ == "Canceled" || status_ == "Rejected"))
    {
        leavesQty_ = 0;
        return;
    }
    
    //  assert(future_leaves >= 0 && spot_leaves >= 0 && "kalan miktar negatif olamaz!");

    if (future_leaves == 0 && spot_leaves == 0)
    {
        // LM ticket ise ya da MM fakat IOC ise ilk ve tek emir gerceklesince is biter..
        // MM ve DAY ise miktar tamamlanincaya kadar devam.
        //    if (execType_ == ExecutionType::Limit || (execType_ == ExecutionType::Market && mm_tif == MM_TimeInForce::ioc))
        if ((execType_ == ExecutionType::Market && mm_tif == MM_TimeInForce::ioc))
        {
            status_ = "Filled";
            if (runner_)
            {
                runner_->SetDone();
            }
            leavesQty_ = 0;
        }
        else
        {
            if (leavesQty_ > 0)
                status_ = "Part.Fill";
            else
            {
                status_ = "Filled";
                if (runner_)
                {
                    runner_->SetDone();
                }
            }
        }
    }
    else if (spot_cum_qty > 0 && future_cum_qty > 0)
    {
        status_ = "Part.Fill";
    }
}

std::vector<std::shared_ptr<exch_order>> BaseTicket::GetWorkingFutures() const
{
    std::lock_guard<std::mutex> lock(futureOrdersMutex_);
    std::vector<std::shared_ptr<exch_order>> result;

    for (const auto &order : futureOrders_)
    {
        if (order->LeavesQty > 0)
        {
            result.push_back(order);
        }
    }

    return result;
}

std::vector<std::shared_ptr<exch_order>> BaseTicket::GetWorkingSpots() const
{
    std::lock_guard<std::mutex> lock(spotOrdersMutex_);
    std::vector<std::shared_ptr<exch_order>> result;

    for (const auto &order : spotOrders_)
    {
        if (order->LeavesQty > 0)
        {
            result.push_back(order);
        }
    }

    return result;
}

bool BaseTicket::HasWorkingFutures() const
{
    std::lock_guard<std::mutex> lock(futureOrdersMutex_);
    for (const auto &order : futureOrders_)
        if (order->LeavesQty > 0)
            return true;
    return false;
}

bool BaseTicket::HasWorkingSpots() const
{
    std::lock_guard<std::mutex> lock(spotOrdersMutex_);
    for (const auto &order : spotOrders_)
        if (order->LeavesQty > 0)
            return true;
    return false;
}

void BaseTicket::ReplaceOrderToken(bool isFuture, const uint64_t &orderID, const std::string &orderToken)
{
    auto &orders = isFuture ? futureOrders_ : spotOrders_;
    auto &ordersMutex = isFuture ? futureOrdersMutex_ : spotOrdersMutex_;

    std::lock_guard<std::mutex> lock(ordersMutex);

    for (auto &ord : orders)
    {
        if (ord->OrderID == orderID)
        {
            //            LogMessage("Token replaced... old: " + ord->GetOrderToken + "  new: " + orderToken);
            ord->OrderToken = orderToken;
            break;
        }
    }
}

void BaseTicket::ProcSpotRejected(const std::string &token)
{
    status_ = "Imbalanced";
    leavesQty_ = 0;
    if (runner_)
    {
        runner_->SetDone();
    }
}

void BaseTicket::ProcessBookState(int64_t bookID, const std::string &newState)
{
    if (newState == "P_SUREKLI_ISLEM")
    {
        if (GetStatus() == "Waiting M.O.")
        {
            SetStatus("New");
            is_ready_ = true;
            DSGateway::instance().send_object(shared_from_this());
        }
    }
    else
    {
        if (is_ready_ && !runner_->IsDone())
        {
            runner_->Cancel("Book state changed to " + newState);
            DSGateway::instance().send_object(shared_from_this());
        }
    }
}