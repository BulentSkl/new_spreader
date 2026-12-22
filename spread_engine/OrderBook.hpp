#pragma once

#include <unordered_map>
#include <map>
#include <vector>
#include <functional>
#include <cmath>
#include <atomic>
#include <mutex>
#include <optional>
#include <string>
#include <memory>

#include <IGatewaySerializable.hpp>
#include <spreadgw_generated.h>
#include <OrderBookObserver.h>
#include "spreads/ITicketRunner.hpp"

#include "ladder.hpp"
#include "itch_messages.hpp"
#include "utils.hpp"
#include "LadderDeltaBatch.hpp"

struct BookOrder
{
    uint64_t OrderID;
    uint32_t OrderBookPosition;
    uint32_t Price;
    int64_t Qty;
    uint64_t RankingTime;
    uint32_t RankSeqNum;
};

struct DepthLine
{
    uint32_t Price;
    int64_t Qty = 0;
    int32_t OrderCount = 0;

    void Reset();
};

struct TickSizeEntryDbl
{
    double TickSize;
    double PriceFrom;
    double PriceTo;
};

struct TickSizeEntryInt
{
    uint64_t TickSize;
    uint32_t PriceFrom;
    uint32_t PriceTo;
};

class BaseTicket;

class OrderBook : public std::enable_shared_from_this<OrderBook>, public IGatewaySerializable
{
public:
    std::string Sym;
    uint8_t Product;
    std::string MonthCode;
    std::string PartitionName;
    std::string State;

    bool Ready = false;
    int DecimalInPrice = 2;

    uint64_t OrderBookID = 0;
    int64_t BidSize = 0;
    int64_t AskSize = 0;
    int32_t ContractSize = 1;
    uint8_t ShortSellRestriction = 0;
    uint32_t ExpireDate = 0; // vadeli/opsiyon: YYYYMMDD (ITCH OrderBookDirectory), payda 0

    double PriceMultiplier() const;
    double Bid() const;
    double Ask() const;
    uint32_t RawBid() const;
    uint32_t RawAsk() const;
    std::string getState();
    std::optional<uint32_t> RawBidAt(size_t level) const;
    std::optional<uint32_t> RawAskAt(size_t level) const;
    std::optional<double> BidAt(size_t level) const;
    std::optional<double> AskAt(size_t level) const;

    explicit OrderBook(uint32_t bookID, uint32_t decimalInPrice);
    explicit OrderBook(const IMOrderBookDir &orderBookDir);
    explicit OrderBook();

    OrderBook(const OrderBook &) = delete;
    OrderBook &operator=(const OrderBook &) = delete;
    OrderBook(OrderBook &&) = default;
    OrderBook &operator=(OrderBook &&) = default;

    uint32_t ToInt(double price) const;
    double ToDouble(uint32_t price) const;
    void AddTickSizeEntry(IMTickSizeTableEntry entry);
    double AdjustPriceToNearestTick(double price);
    
    std::uint64_t GetQueuedQuantityAhead(uint64_t orderID, char side) const;
    bool AddOrder(uint64_t orderID, uint32_t pos, char side, uint32_t price, int64_t qty, uint32_t rankingTime, uint32_t rankSeqNum, uint32_t nanosec);
    bool DeleteOrder(uint64_t orderID, char side);
    bool ReplaceOrder(char side, uint64_t orderID, uint32_t newPos, uint32_t price, int64_t newQty);
    bool ExecuteOrder(char side, uint64_t orderID, int64_t qty);
    bool AddOrderFromWire(const uint8_t *p);  
    bool DeleteOrderFromWire(const uint8_t* p);
    bool ExecuteOrderFromWire(const uint8_t* p);
    void Clear();

    std::vector<uint8_t> serialize() const override;

    void Subscribe(std::shared_ptr<IOrderBookObserver> runner);
    void Unsubscribe(std::shared_ptr<IOrderBookObserver> runner);
    double GetPriceStep(double price);
    void PrintTickSizeTable();
 
    void SetPrevClose(double price);
    double GetPrevClose() const;

    // Partition thread'i yazar; endeks hesabı gibi başka thread'lerden de okunur.
    uint32_t GetLastTradePrice() const
    {
        return std::atomic_ref<uint32_t>(const_cast<uint32_t &>(last_trade_price_raw_)).load(std::memory_order_relaxed);
    }

    // İşlem bazlı VWAP: son Clear() (orderbook flush) sonrası gerçekleşen trade'lerden hesaplanır
    double GetVWAP() const { return vwap_qty_ > 0 ? vwap_notional_ / vwap_qty_ : 0.0; }

    void SaveTickSizesToDB();

    uint32_t GetCeiling() const;
    // Ham fiyatı n kademe kaydırır (n < 0: aşağı), taban–tavan ile sınırlı; 0: ladder yok / fiyat geçersiz
    uint32_t ShiftTicks(uint32_t raw_price, int n) const;
    double GetCeilingDouble() const;

    // Ladder delta streaming
    std::shared_ptr<LadderDeltaBatch> GetLadderBatch() const { return ladder_batch_; }
    // Ladder henüz kurulmamışken (ilk emir mesajı gelmeden) gelen abonelik: kurulunca uygulanır
    void SetLadderSubscribePending(bool v) { ladder_sub_pending_.store(v, std::memory_order_release); }
    bool TakeLadderSubscribePending() { return ladder_sub_pending_.exchange(false, std::memory_order_acq_rel); }

private:
    Ladder ladder_;
    std::shared_ptr<LadderDeltaBatch> ladder_batch_;
    std::atomic<bool> ladder_sub_pending_{false};
    std::unordered_map<uint64_t, BookOrder> buyOrders;
    std::unordered_map<uint64_t, BookOrder> sellOrders;

    std::vector<TickSizeEntryDbl> tickSizeTableDbl;
    std::vector<TickSizeEntryInt> tickSizeTableInt;
    TickSizeEntryDbl tickCacheDbl{};
    TickSizeEntryInt tickCacheInt{};
    uint32_t last_market_nanosec_ = 0;
    uint32_t _bid = 0;
    uint32_t _ask = 0;
    double p_Bid = 0, p_Ask = 0;
    int64_t p_BidSize = 0, p_AskSize = 0;
    double priceMultiplier = 1.0;
    uint8_t product;
    uint32_t raw_ceiling_price_ = 0;
    uint32_t raw_floor_price_ = 0; // günlük limit dosyasından; yoksa 0 (tavandan türetilir)
    uint8_t short_sell_restriction = 0;
    double _prev_close = 0;
    alignas(std::atomic_ref<uint32_t>::required_alignment) uint32_t last_trade_price_raw_ = 0;
    double vwap_notional_ = 0.0;
    int64_t vwap_qty_ = 0;

    // Abone listesi copy-on-write tutuluyor: Notify sirasinda bir observer
    // Subscribe/Unsubscribe cagirsa bile (orn. bot kendini durdurup
    // Unsubscribe ederse) iterasyon yaptigimiz snapshot degismez.
    using SubscriberList = std::vector<std::shared_ptr<IOrderBookObserver>>;
    std::mutex ticketRunnersMutex;
    std::shared_ptr<const SubscriberList> subscribers = std::make_shared<const SubscriberList>();

    void NotifyBidAskChanged(uint64_t order_book_id, bool only_sizes_changed);
    int64_t to_scaled(double val) const;
    double get_epsilon(int decimalInPrice);
    void InitializeLadder();
    void SetCeiling();

    bool updateDepth(char side, uint32_t price, int64_t qtyDelta, int countDelta);
};
