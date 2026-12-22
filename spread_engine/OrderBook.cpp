#include "OrderBook.hpp"
#include <flatbuffers/flatbuffers.h>
#include <chrono>
#include <algorithm>
#include <iostream>
#include "spreads/BaseTicket.hpp"
#include "ForeksFeed.hpp"
#include "PriceLimitStore.hpp"
#include "postgredb.hpp"
#include "sp_common.hpp"
 
void DepthLine::Reset()
{
    Qty = 0;
    OrderCount = 0;
}

OrderBook::OrderBook(uint32_t bookID, uint32_t decimalInPrice)
    : OrderBookID(bookID), DecimalInPrice(decimalInPrice)
{
    priceMultiplier = std::pow(10.0, DecimalInPrice);
}

OrderBook::OrderBook(const IMOrderBookDir &orderBookDir)
{
    OrderBookID = orderBookDir.OrderBookID;
    Sym = orderBookDir.getSymbol();
    Product = orderBookDir.Product;
    DecimalInPrice = orderBookDir.NoDecimalInPrice;
    priceMultiplier = std::pow(10.0, DecimalInPrice);
    PartitionName = orderBookDir.PartitionName;
    ExpireDate = orderBookDir.ExpireDate;
  
    buyOrders.reserve(50000);
    sellOrders.reserve(50000);
 
    SetCeiling();
    auto security = ForeksFeed::GetInstance().Get(Sym);
    if (security)
    {
        ContractSize = static_cast<int32_t>(std::round(security->multiplier));
    }
}

OrderBook::OrderBook() : OrderBookID(0), DecimalInPrice(2)
{
    priceMultiplier = std::pow(10.0, DecimalInPrice);
}

double OrderBook::PriceMultiplier() const
{
    return priceMultiplier;
}

double OrderBook::Bid() const
{
    return ToDouble(_bid);
}

double OrderBook::Ask() const
{
    return ToDouble(_ask);
}

uint32_t OrderBook::RawBid() const
{
    return _bid;
}

uint32_t OrderBook::RawAsk() const
{
    return _ask;
}

std::string OrderBook::getState()
{
    return trim(State);
}

std::optional<double> OrderBook::BidAt(size_t level) const
{
    auto *lvl = ladder_.bidAt(static_cast<int>(level));
    if (!lvl)
        return std::nullopt;
    return ToDouble(lvl->price);
}

std::optional<double> OrderBook::AskAt(size_t level) const
{
    auto *lvl = ladder_.askAt(static_cast<int>(level));
    if (!lvl)
        return std::nullopt;
    return ToDouble(lvl->price);
}

std::optional<uint32_t> OrderBook::RawBidAt(size_t level) const
{
    auto *lvl = ladder_.bidAt(static_cast<int>(level));
    if (!lvl)
        return std::nullopt;
    return lvl->price;
}

std::optional<uint32_t> OrderBook::RawAskAt(size_t level) const
{
    auto *lvl = ladder_.askAt(static_cast<int>(level));
    if (!lvl)
        return std::nullopt;
    return lvl->price;
}

void OrderBook::InitializeLadder()
{
    if (tickSizeTableInt.empty())
        return;

    std::vector<TickEntry> table;
    for (const auto &entry : tickSizeTableInt)
    {
        TickEntry te;
        te.from = entry.PriceFrom;
        te.to = entry.PriceTo;
        te.tick = entry.TickSize;
        table.push_back(te);
    }

    // Taban günlük limit dosyasından gelir; dosyada yoksa eski yöntemle tavandan türetilir
    // (tavan = önceki kapanış * 1.10, taban = önceki kapanış * 0.90 varsayımı).
    int64_t raw_floor = raw_floor_price_;
    if (raw_floor == 0)
    {
        raw_floor = static_cast<int64_t>(std::round((raw_ceiling_price_ / 1.10) * 0.90));
        app_logger->warn("No lower price limit for symbol: {}, derived from ceiling", Sym);
    }
    raw_floor = ToInt(AdjustPriceToNearestTick(ToDouble(raw_floor)));
    ladder_.init(raw_floor, raw_ceiling_price_, table);
    // Batch nesnesini (re)oluştur — ladder boyutuyla hizalı
    ladder_batch_ = std::make_shared<LadderDeltaBatch>(OrderBookID, Sym, &ladder_,
        [this]() { return static_cast<int64_t>(ToInt(GetVWAP())); });
    ladder_batch_->resize(ladder_.size());

    // Ladder kurulmadan önce gelmiş bir abonelik varsa şimdi uygula
    if (TakeLadderSubscribePending())
    {
        ladder_batch_->sendSnapshotAndSubscribe();
        app_logger->info("LadderSubscribe: bekleyen abonelik uygulandı: {} ({})", Sym, OrderBookID);
    }
}

void OrderBook::AddTickSizeEntry(IMTickSizeTableEntry entry)
{
    tickSizeTableDbl.push_back({entry.TickSize / priceMultiplier,
                                entry.PriceFrom / priceMultiplier,
                                entry.PriceTo / priceMultiplier});

    tickSizeTableInt.push_back({entry.TickSize,
                                entry.PriceFrom,
                                entry.PriceTo});
}

void OrderBook::PrintTickSizeTable()
{
    for (auto ent : tickSizeTableDbl)
    {
        std::cout << "From: " << ent.PriceFrom << " To: " << ent.PriceTo << " Step: " << ent.TickSize << std::endl;
    }
}

void OrderBook::SaveTickSizesToDB()
{
    if (tickSizeTableInt.empty()) return;

    std::vector<std::tuple<int32_t, int32_t, int64_t>> entries;
    entries.reserve(tickSizeTableInt.size());
    for (const auto& e : tickSizeTableInt)
        entries.emplace_back(static_cast<int32_t>(e.PriceFrom),
                             static_cast<int32_t>(e.PriceTo),
                             static_cast<int64_t>(e.TickSize));

    PostgreDB::getInstance().upsertTickSizes(static_cast<int>(OrderBookID), std::move(entries));
}
/*double OrderBook::AdjustPriceToNearestTick(double price)
{
    double prcStep = GetPriceStep(price);
    if (prcStep == 0)
        return price;
    double multiplier = std::round(price / prcStep);
    return multiplier * prcStep;
}*/

double OrderBook::AdjustPriceToNearestTick(double price)
{
    double prcStep = GetPriceStep(price);
    if (prcStep == 0)
        return price;

    double multiplier = std::round(price / prcStep);
    double result = multiplier * prcStep;

    result = std::round(result * priceMultiplier) / priceMultiplier;

    return result;
}

uint32_t OrderBook::ToInt(double price) const
{
    return static_cast<uint32_t>(std::round(price * priceMultiplier));
}

double OrderBook::ToDouble(uint32_t value) const
{
    return value / priceMultiplier;
}

 
void OrderBook::SetCeiling()
{
    double ceiling = PriceLimitStore::GetInstance().GetUpperLimit(Sym);
    if (ceiling == 0.0)
    {
        app_logger->warn("No price limit found for symbol: {}", Sym);
        return;
    }
    raw_ceiling_price_ = ToInt(ceiling);

    double floor = PriceLimitStore::GetInstance().GetLowerLimit(Sym);
    raw_floor_price_ = (floor > 0.0 && floor < ceiling) ? ToInt(floor) : 0;

    // Önceki gün fiyatı limit dosyasından (pay: referans, VİOP: son uzlaşma).
    // Dosyada yoksa InitPrevCloses() Postgres bültenlerinden doldurur.
    _prev_close = PriceLimitStore::GetInstance().GetReferencePrice(Sym);
}

uint32_t OrderBook::GetCeiling() const
{
    return raw_ceiling_price_;
}

uint32_t OrderBook::ShiftTicks(uint32_t raw_price, int n) const
{
    const int64_t p = ladder_.shiftPrice(raw_price, n);
    return p > 0 ? static_cast<uint32_t>(p) : 0;
}

double OrderBook::GetCeilingDouble() const
{
    return ToDouble(raw_ceiling_price_);
}

bool OrderBook::AddOrderFromWire(const uint8_t *p)
{
    if (raw_ceiling_price_ == 0)
        return false;
    if (!ladder_.isInitialized())
        InitializeLadder();

    char side = p[16];
    uint64_t orderID = __builtin_bswap64(*reinterpret_cast<const uint64_t *>(p + 4));

    auto &orders = (side == 'B') ? buyOrders : sellOrders;
    auto [it, inserted] = orders.try_emplace(orderID); // Default ctor, sonra fill

    BookOrder &bo = it->second;
    bo.OrderID = orderID;
    bo.OrderBookPosition = 1;
    bo.RankSeqNum = __builtin_bswap32(*reinterpret_cast<const uint32_t *>(p + 17));
    bo.Qty = __builtin_bswap64(*reinterpret_cast<const uint64_t *>(p + 21));
    bo.Price = __builtin_bswap32(*reinterpret_cast<const uint32_t *>(p + 29));
    bo.RankingTime = __builtin_bswap64(*reinterpret_cast<const uint64_t *>(p + 36));

    uint32_t nanosec = __builtin_bswap32(*reinterpret_cast<const uint32_t *>(p));
    last_market_nanosec_ = nanosec;

    return updateDepth(side, bo.Price, bo.Qty, 1);
}

bool OrderBook::AddOrder(uint64_t orderID, uint32_t pos, char side, uint32_t price, int64_t qty, uint32_t rankingTime, uint32_t rankSeqNum, uint32_t nanosec)
{
    if (ladder_.isInitialized() == false)
    {
        InitializeLadder();
    }

   
    BookOrder order{orderID, pos, price, qty, rankingTime, rankSeqNum};
    auto &orders = (side == 'B') ? buyOrders : sellOrders;
    if (side == 'B')
        buyOrders.emplace(orderID, order);
    else
        sellOrders.emplace(orderID, order);

//    last_market_nanosec_ = nanosec;

    bool changed = updateDepth(side, price, qty, 1);

    return changed;
}

bool OrderBook::DeleteOrder(uint64_t orderID, char side)
{
    auto &orders = (side == 'B') ? buyOrders : sellOrders;
    auto it = orders.find(orderID);
    if (it != orders.end())
    {
        bool changed = updateDepth(side, it->second.Price, -it->second.Qty, -1);
        orders.erase(it);
        return changed;
    }
    return false;
}


bool OrderBook::DeleteOrderFromWire(const uint8_t *p)
{
    if (raw_ceiling_price_ == 0)
        return false;

    uint32_t nanosec = __builtin_bswap32(*reinterpret_cast<const uint32_t *>(p));
    uint64_t orderID = __builtin_bswap64(*reinterpret_cast<const uint64_t *>(p + 4));

    char side = p[16];

    auto &orders = (side == 'B') ? buyOrders : sellOrders;
    auto it = orders.find(orderID);
    if (it != orders.end())
    {
        last_market_nanosec_ = nanosec;

        bool changed = updateDepth(side, it->second.Price, -it->second.Qty, -1);

        orders.erase(it);

        return changed;
    }
    return false;
}


// bist de replace  yok.. delete + add gelecek
bool OrderBook::ReplaceOrder(char side, uint64_t orderID, uint32_t newPos, uint32_t price, int64_t newQty)
{
    
}

bool OrderBook::ExecuteOrder(char side, uint64_t orderID, int64_t qty)
{
    auto &orders = (side == 'B') ? buyOrders : sellOrders;
    auto it = orders.find(orderID);
    if (it != orders.end())
    {
        uint32_t price = it->second.Price;
        std::atomic_ref<uint32_t>(last_trade_price_raw_).store(price, std::memory_order_relaxed);
        vwap_notional_ += ToDouble(price) * qty;
        vwap_qty_ += qty;
        it->second.Qty -= qty;
        if (it->second.Qty <= 0)
        {
            orders.erase(it);
        }
        return updateDepth(side, price, -qty, 0);
    }
    return false;
}


bool OrderBook::ExecuteOrderFromWire(const uint8_t *p)
{
    if (raw_ceiling_price_ == 0)
        return false;

    uint32_t nanosec = __builtin_bswap32(*reinterpret_cast<const uint32_t *>(p));
    uint64_t orderID = __builtin_bswap64(*reinterpret_cast<const uint64_t *>(p + 4));

    char side = p[16];
    uint64_t quantity = __builtin_bswap64(*reinterpret_cast<const uint64_t *>(p + 17));

    last_market_nanosec_ = nanosec;
    auto &orders = (side == 'B') ? buyOrders : sellOrders;
    auto it = orders.find(orderID);
    if (it != orders.end())
    {
        uint32_t price = it->second.Price;
        std::atomic_ref<uint32_t>(last_trade_price_raw_).store(price, std::memory_order_relaxed);
        vwap_notional_ += ToDouble(price) * quantity;
        vwap_qty_ += quantity;

        int delta_count = 0;
        it->second.Qty -= quantity;
        if (it->second.Qty <= 0)
        {
            // Eğer gerçekleşen emir kendisi tracked ise, takipten çıkar
            // tracked_orders_.erase(orderID);
            delta_count = -1;
            orders.erase(it);
        }

        return updateDepth(side, price, -quantity, delta_count);
    }
    return false;
}

void OrderBook::Clear()
{
    buyOrders.clear();
    sellOrders.clear();
    vwap_notional_ = 0.0;
    vwap_qty_ = 0;

    ladder_.clear();
    _bid = 0;
    _ask = 0;
    BidSize = 0;
    AskSize = 0;
    p_Bid = 0;
    p_Ask = 0;
    p_BidSize = 0;
    p_AskSize = 0;
}

std::vector<uint8_t> OrderBook::serialize() const
{
    flatbuffers::FlatBufferBuilder fbbuilder(1024);
    auto symstr = fbbuilder.CreateString(Sym);
    auto md_offset = spreadgw::CreateMarketData(
        fbbuilder,
        OrderBookID,
        symstr,
        to_scaled(Bid()),
        to_scaled(Ask()),
        BidSize,
        AskSize);

    spreadgw::EnvelopeBuilder env_builder(fbbuilder);
    env_builder.add_id(1);
    env_builder.add_timestamp(std::chrono::duration_cast<std::chrono::milliseconds>(
                                  std::chrono::system_clock::now().time_since_epoch())
                                  .count());
    env_builder.add_content_type(spreadgw::MessageContent_MarketData);
    env_builder.add_content(md_offset.Union());
    auto envelope_offset = env_builder.Finish();

    fbbuilder.Finish(envelope_offset);
    const uint8_t *buf = fbbuilder.GetBufferPointer();
    size_t size = fbbuilder.GetSize();
    return std::vector<uint8_t>(buf, buf + size);
}

void OrderBook::Subscribe(std::shared_ptr<IOrderBookObserver> runner)
{
    if (!runner)
        return;

    std::lock_guard<std::mutex> lock(ticketRunnersMutex);
    const auto &current = *subscribers;
    if (std::find(current.begin(), current.end(), runner) != current.end())
        return; // ayni observer iki kez abone olmasin

    auto next = std::make_shared<SubscriberList>(current);
    next->push_back(std::move(runner));
    subscribers = std::move(next);
}

void OrderBook::Unsubscribe(std::shared_ptr<IOrderBookObserver> runner)
{
    if (!runner)
        return;

    std::lock_guard<std::mutex> lock(ticketRunnersMutex);
    const auto &current = *subscribers;
    if (std::find(current.begin(), current.end(), runner) == current.end())
        return;

    auto next = std::make_shared<SubscriberList>(current);
    next->erase(std::remove(next->begin(), next->end(), runner), next->end());
    subscribers = std::move(next);
}

void OrderBook::NotifyBidAskChanged(uint64_t order_book_id, bool only_sizes_changed)
{
    // Snapshot'i kilit altinda aliyoruz, callback'leri kilit disinda cagiriyoruz:
    // observer icinden Unsubscribe cagrilirsa ne iterator bozulur ne de deadlock olur.
    std::shared_ptr<const SubscriberList> snapshot;
    {
        std::lock_guard<std::mutex> lock(ticketRunnersMutex);
        snapshot = subscribers;
    }

    for (const auto &r : *snapshot)
    {
        // std::cout << "NotifyBidAskChanged: " << Sym << ", Bid:" << tmp << std::endl;
        if (r)
        {
            //   std::cout << r->GetTicketID() << " . Run()" << std::endl;
            // r->Run(only_sizes_changed);
            // Bir observer'in attigi exception (orn. baglanti kopukken SendOrder)
            // diger abonelerin bu tick'i kacirmasina sebep olmamali.
            try
            {
                r->NotifyOrderBookUpdate(order_book_id, only_sizes_changed ? 1 : 0);
            }
            catch (const std::exception &ex)
            {
                app_logger->error("OrderBook {}: observer NotifyOrderBookUpdate hatasi: {}", Sym, ex.what());
            }
            catch (...)
            {
                app_logger->error("OrderBook {}: observer NotifyOrderBookUpdate bilinmeyen hata", Sym);
            }
        }
    }
}

int64_t OrderBook::to_scaled(double val) const
{
    return static_cast<int64_t>(val * 1000);
}

double OrderBook::get_epsilon(int decimalInPrice)
{
    return std::pow(10.0, -decimalInPrice - 2);
}

 
void OrderBook::SetPrevClose(double price)
{
    _prev_close = price;
}

double OrderBook::GetPrevClose() const
{
    return _prev_close;
}

double OrderBook::GetPriceStep(double price)
{
    if (price >= tickCacheDbl.PriceFrom && price <= tickCacheDbl.PriceTo)
        return tickCacheDbl.TickSize;

    for (const auto &entry : tickSizeTableDbl)
    {
        if (price >= entry.PriceFrom && price <= entry.PriceTo)
        {
            tickCacheDbl = entry;
            return entry.TickSize;
        }
    }

    return 0.01;
}

std::uint64_t OrderBook::GetQueuedQuantityAhead(uint64_t orderID, char side) const
{
    const auto &orders = (side == 'B') ? buyOrders : sellOrders;

    // Hedef emri bul
    auto targetIt = orders.find(orderID);
    if (targetIt == orders.end())
    {
        return -1; // Emir bulunamadı
    }

    const BookOrder &targetOrder = targetIt->second;
    uint32_t targetPrice = targetOrder.Price;
    uint32_t targetRankingTime = targetOrder.RankingTime;
    uint32_t targetRankSeqNum = targetOrder.RankSeqNum;
    uint64_t quantityAhead = 0;

    // Aynı fiyattaki tüm emirleri kontrol et
    for (const auto &[orderId, order] : orders)
    {
        // Sadece aynı fiyat seviyesindeki emirlere bak
        if (order.Price == targetPrice)
        {
            // RankingTime'ı daha küçük olan (daha önce gelen) emirlerin miktarını topla
            if (order.RankingTime < targetRankingTime)
            {
                quantityAhead += order.Qty;
            }
            // Eğer RankingTime eşitse, RankSeqNum'a bak
            else if (order.RankingTime == targetRankingTime &&
                     order.RankSeqNum < targetRankSeqNum)
            {
                quantityAhead += order.Qty;
            }
        }
    }

    return quantityAhead;
}

bool OrderBook::updateDepth(char side, uint32_t price, int64_t qtyDelta, int countDelta)
{
    bool priceChanged = false;
    bool sizeChanged = false;

    if (side == 'B')
    {
        int idx = ladder_.updateBid(price, qtyDelta, countDelta);
        if (idx >= 0 && ladder_batch_)
            ladder_batch_->markBidDirty(idx);
    }
    else
    {
        int idx = ladder_.updateAsk(price, qtyDelta, countDelta);
        if (idx >= 0 && ladder_batch_)
            ladder_batch_->markAskDirty(idx);
    }

       auto *bestBid = ladder_.bestBidLevel();
    if (bestBid)
    {
        _bid = bestBid->price;
        BidSize = bestBid->qty;
    }
    else
    {
        _bid = 0;
        BidSize = 0;
    }

    auto *bestAsk = ladder_.bestAskLevel();
    if (bestAsk)
    {
        _ask = bestAsk->price;
        AskSize = bestAsk->qty;
    }
    else
    {
        _ask = 0;
        AskSize = 0;
    }

    if (Ready)
    {
        //    if (p_Ask != Ask())
        //      std::cout << Sym << " pask " << p_Ask << " new ask " << Ask() << std::endl;
        priceChanged = (p_Bid != Bid() || p_Ask != Ask());
        sizeChanged = (p_BidSize != BidSize || p_AskSize != AskSize);
        p_Bid = Bid();
        p_Ask = Ask();
        p_BidSize = BidSize;
        p_AskSize = AskSize;
        
         if (priceChanged &&Bid() > 0 && Ask() > 0 && Bid() > Ask() && Sym == "F_ASELS0826")
        {
            std::cout << "OrderBook::updateDepth: Bid > Ask for " << Sym << ", Bid: " << Bid() << ", Ask: " << Ask() << std::endl;
        }   
    }

    if (priceChanged)
    {
        NotifyBidAskChanged(OrderBookID, false);
        DSGateway::instance().send_object(shared_from_this());       
    }
    else if (sizeChanged && Product == 5)
        NotifyBidAskChanged(OrderBookID, true);

    return priceChanged;
}