#pragma once
#include <memory>
#include <string>
#include <mutex>
#include <chrono>
#include <atomic>
#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include "ankerl/unordered_dense.h"
#include <sstream>
#include <iostream>
#include <vector>
#include <list>
#include <fstream>
#include <filesystem>
#include <cassert>
#include "spreads/enums.hpp"
#include "ouch_client/exch_order.hpp"
#include "ouch_client/exch_execution.hpp"
#include "spreads/ITicketRunner.hpp"
#include "spreadgw_generated.h"
#include "OrderBookStore.hpp"

#include <Account.hpp>
#include <AccountManager.hpp>

// Forward declarations

class OrderBook;

enum class MM_TimeInForce
{
    day = 0, // miktar tamamlanana kadar gönder
    ioc = 1  // gönderebildiğin kadarını gönder gerisi iptal
};

enum class PairType
{
    spot_future = 0,
    future_future = 1
};

// BaseTicket class
class BaseTicket : public std::enable_shared_from_this<BaseTicket>,
                   public IGatewaySerializable
{

private:
    // Core properties
    int64_t ticketID_;
    std::string ticker_;
    long pairID_;

    std::string side_;
    long quantity_;
    long cumQty_;
    long leavesQty_;
    long maxFutBuyQty_ = 0;
    long maxFutSellQty_ = 0;
    long passive_order_risk_ = 0;
    long at_market_open_ = 0;
    long short_sell_ = 0;
    double spread_;
    double avgSpread_;
    long userContractSize_ = 0;
    std::chrono::system_clock::time_point timeStamp_;
    std::string status_;
    std::string prevStatus_;
    std::string owner_;
    std::string reason_;
    long accountID_;
    std::shared_ptr<Account> account;

    bool spotOK_;
    bool futureOK_;
    bool is_ready_ = false;
    std::weak_ptr<OrderBook> spotOrderBook_;
    std::weak_ptr<OrderBook> futureOrderBook_;

    // Ayni kitaplarin ham pointer'lari. OrderBookStore singleton'i her kitabi
    // all_books icinde omur boyu shared_ptr olarak tutuyor, AddBook mevcut bir
    // kaydin uzerine yazmiyor ve Clear() hicbir yerden cagrilmiyor - yani bir
    // OrderBook glimpse'ten sonra ne siliniyor ne de degistiriliyor. Dolayisiyla
    // bu pointer'lar asla dangle etmez ve weak_ptr::lock() gereksiz: lock()
    // kontrol blogunda atomic CAS yapip bir shared_ptr uretiyor, sonra onu
    // yikiyor - ustelik kitap kontrol bloklari market data thread'i tarafindan
    // surekli dokunuldugu icin bu atomikler cekismeli.
    OrderBook *spotBookRaw_ = nullptr;
    OrderBook *futureBookRaw_ = nullptr;

    ExecutionType execType_;
    std::string execParams_;
    MM_TimeInForce mm_tif = MM_TimeInForce::ioc;
    PairType pair_type = PairType::spot_future;

    bool checkingReplace_;

    std::chrono::system_clock::time_point futExecReceiveTime_;
    std::chrono::system_clock::time_point spotSentTime_;
    std::chrono::system_clock::time_point spotAcceptTime_;

    bool locked_;
    std::shared_ptr<exch_order> futLimitOrder_;
    bool isFutureLimitSent_;
    std::string awaitingFutureLimitToken_;
    std::shared_ptr<ITicketRunner> runner_;

    // Thread-safe collections
    // Yalnizca CANLI (LeavesQty > 0) emirler tutulur. Terminal hale gelen emirler
    // CalcStatus icinde map'ten cikarilir ve katkilari asagidaki kalici
    // toplamlara tasinir; boylece CalcStatus O(toplam emir) yerine
    // O(canli emir) calisir. Olculdu: seans ilerledikce 4200 cycle'a
    // tirmaniyordu, cunku map'ler hic kucultulmuyordu.
    // Duz vector: emirler token'dan HIC aranmiyor (tek lookup, AddOrUpdateOrder
    // icindeki dedupe idi ve SendOrder'dan yeni donmus benzersiz bir token'a
    // bakiyordu, yani hicbir zaman isabet etmiyor). Terminal emirler CalcStatus
    // icinde cikarildigi icin bu koleksiyonlar minik kaliyor: future <=1,
    // spot birkac tane. Bu boyutta hash tablosu net zarar - string anahtar,
    // hash hesabi, bucket dizisi, hepsi bosuna.
    //
    // Not: "ayni anda tek future emri" invaryanti runner'larin state machine'i
    // tarafindan saglaniyor, veri yapisi tarafindan degil. Bu yuzden tek
    // pointer degil vector: invaryant ileride gevserse vector yine dogru
    // calisir, tek pointer emir kaybederdi.
    std::vector<std::shared_ptr<exch_order>> futureOrders_;
    std::vector<std::shared_ptr<exch_order>> spotOrders_;
    mutable std::mutex futureOrdersMutex_;
    mutable std::mutex spotOrdersMutex_;

    // Map'ten cikarilmis (terminal) emirlerin birikmis katkilari.
    // LeavesQty katkilari tanim geregi 0 oldugu icin tutulmuyor.
    // futureOrdersMutex_ / spotOrdersMutex_ ile korunur.
    int64_t retiredFutTotalAmount_ = 0;
    int64_t retiredFutCumQty_ = 0;
    int64_t retiredSpotTotalAmount_ = 0;
    int64_t retiredSpotCumQty_ = 0;

    ankerl::unordered_dense::set<uint64_t> matchIds_;

    std::ostringstream logBuilder_;
    std::chrono::system_clock::time_point lastLogTime_;

public:
    static constexpr int ON_BOOK = 1;
    static constexpr int NOT_ON_BOOK = 2;

    BaseTicket();
    ~BaseTicket() = default;

    // Copy constructor and assignment operator
    BaseTicket(const BaseTicket &) = delete;
    BaseTicket &operator=(const BaseTicket &) = delete;

    // Move constructor and assignment operator
    BaseTicket(BaseTicket &&) = default;
    BaseTicket &operator=(BaseTicket &&) = default;

    // Getters
    long GetTicketID() const { return ticketID_; }
    long GetAccountID() const { return accountID_; }
    const std::string &GetTicker() const { return ticker_; }
    const long GetPairID() const { return pairID_; }
    const std::string &GetSide() const { return side_; }
    long GetQuantity() const { return quantity_; }
    long GetCumQty() const { return cumQty_; }
    long GetLeavesQty() const { return leavesQty_; }
    double GetSpread() const { return spread_; }
    double GetAvgSpread() const { return avgSpread_; }
    MM_TimeInForce GetMMTimeInForce() const { return mm_tif; }

    std::chrono::system_clock::time_point GetTimeStamp() const { return timeStamp_; }
    const std::string &GetStatus() const { return status_; }
    const std::string &GetPrevStatus() const { return prevStatus_; }
    const std::string &GetOwner() const { return owner_; }
    const std::string &GetReason() const { return reason_; }
    bool IsSpotOK() const { return spotOK_; }
    bool IsFutureOK() const { return futureOK_; }
    ExecutionType GetExecType() const { return execType_; }
    std::weak_ptr<OrderBook> GetSpotOrderBook() const { return spotOrderBook_; }
    std::weak_ptr<OrderBook> GetFutureOrderBook() const { return futureOrderBook_; }

    // Sicak yol icin: lock() yok, refcount atomigi yok. Bkz. spotBookRaw_.
    OrderBook *GetSpotBook() const { return spotBookRaw_; }
    OrderBook *GetFutureBook() const { return futureBookRaw_; }
    bool GetPOR() const { return passive_order_risk_; }
    bool GetAtMarketOpen() const { return at_market_open_; }
    bool IsShortSell() const { return short_sell_; }
    bool IsCheckingReplace() const { return checkingReplace_; }
    long GetUserContractSize() const {return userContractSize_;}
    std::chrono::system_clock::time_point GetFutExecReceiveTime() const { return futExecReceiveTime_; }
    std::chrono::system_clock::time_point GetSpotSentTime() const { return spotSentTime_; }
    std::chrono::system_clock::time_point GetSpotAcceptTime() const { return spotAcceptTime_; }
    long GetMaxFutBuyQty() const { return maxFutBuyQty_; }
    long GetMaxFutSellQty() const { return maxFutSellQty_; }
    PairType GetPairType() const {return pair_type;}
    void SetReady(bool ready) { is_ready_ = ready; }
    const std::string &GetExecParams() const { return execParams_; }
    bool IsLocked() const { return locked_; }
    std::shared_ptr<exch_order> GetFutLimitOrder() const { return futLimitOrder_; }
    bool IsFutureLimitSent() const { return isFutureLimitSent_; }
    const std::string &GetAwaitingFutureLimitToken() const { return awaitingFutureLimitToken_; }
    std::shared_ptr<ITicketRunner> GetRunner() const { return runner_; }
    void ProcessBookState(int64_t bookID, const std::string& newState);
    bool IsReady() const { return is_ready_; }  
    // Setters
    void SetExecParams(const std::string &exec_params)
    {
        std::map<std::string, std::string> params = parseKeyValueString(exec_params);

        for (const auto &[key, value] : params)
        {
            if (key == "mmtif") // MM TimeInForce
            {
                if (value == "0")
                    mm_tif = MM_TimeInForce::day;
                if (value == "1")
                    mm_tif = MM_TimeInForce::ioc;
            }
            else if (key == "mbfq") // Maks Viop pasif emir alis miktar
            {
                maxFutBuyQty_ = std::stol(value);
            }
            else if (key == "msfq") // Maks Viop pasif emir satis miktar
            {
                maxFutSellQty_ = std::stol(value);
            }
            else if (key == "por") // pasif order risk enable/disable
            {
                passive_order_risk_ = std::stol(value);
            }
            else if (key == "amo") // at market open enable/disable
            {
                at_market_open_ = std::stol(value);
            }
            else if (key == "ss") // short sell enable/disable
            {
                short_sell_ = std::stol(value);
            }
            else if (key == "cs") //user contract size
            {
                userContractSize_ = std::stol(value);
            }
        }
    }

    void SetTicketID(long ticketId) { ticketID_ = ticketId; }
    void SetAccountID(long accountId) { accountID_ = accountId; }
    void SetTicker(const std::string &ticker) { ticker_ = ticker; }
    void SetPairID(const long &pairID) { pairID_ = pairID; }
    void SetSide(const std::string &side) { side_ = side; }
    void SetQuantity(long quantity) { quantity_ = quantity; }
    void SetCumQty(long cumQty) { cumQty_ = cumQty; }
    void SetLeavesQty(long leavesQty) { leavesQty_ = leavesQty; }
    void SetSpread(double spread) { spread_ = spread; }
    void SetAvgSpread(double avgSpread) { avgSpread_ = avgSpread; }
    void SetTimeStamp(std::chrono::system_clock::time_point timeStamp) { timeStamp_ = timeStamp; }
    void SetStatus(const std::string &status) { status_ = status; }
    void SetPrevStatus(const std::string &prevStatus) { prevStatus_ = prevStatus; }
    void SetOwner(const std::string &owner) { owner_ = owner; }
    void SetReason(const std::string &reason) { reason_ = reason; }
    void SetSpotOK(bool spotOk) { spotOK_ = spotOk; }
    void SetFutureOK(bool futureOk) { futureOK_ = futureOk; }
    void SetExecType(ExecutionType execType) { execType_ = execType; }

    void SetCheckingReplace(bool checkingReplace) { checkingReplace_ = checkingReplace; }
    void SetFutExecReceiveTime(std::chrono::system_clock::time_point time) { futExecReceiveTime_ = time; }
    void SetSpotSentTime(std::chrono::system_clock::time_point time) { spotSentTime_ = time; }
    void SetSpotAcceptTime(std::chrono::system_clock::time_point time) { spotAcceptTime_ = time; }

    void SetLocked(bool locked) { locked_ = locked; }
    void SetFutLimitOrder(std::shared_ptr<exch_order> order) { futLimitOrder_ = order; }
    void SetFutureLimitSent(bool sent) { isFutureLimitSent_ = sent; }
    void SetAwaitingFutureLimitToken(const std::string &token) { awaitingFutureLimitToken_ = token; }
    void SetRunner(std::shared_ptr<ITicketRunner> runner) { runner_ = runner; }
    // Methods
    std::shared_ptr<exch_order> AddOrUpdateOrder(bool isFuture, const std::shared_ptr<exch_order> &order);
    void CalcStatus();
    std::vector<std::shared_ptr<exch_order>> GetWorkingFutures() const;
    std::vector<std::shared_ptr<exch_order>> GetWorkingSpots() const;

    // "Calisan emir var mi?" sorusunun allocation'siz hali. Cagiranlarin cogu
    // listenin kendisini degil yalnizca bos olup olmadigini kullaniyordu;
    // GetWorking*() ise kilit altinda bir vector kurup shared_ptr'leri
    // kopyaliyor (her biri atomic refcount), sonra da yikiyordu. Bu, execution
    // yolundaki AddOrUpdateOrder ile ayni mutex'te gereksiz cekismeye yol
    // aciyordu.
    bool HasWorkingFutures() const;
    bool HasWorkingSpots() const;
    void ReplaceOrderToken(bool isFuture, const uint64_t &orderID, const std::string &orderToken);
    void ProcSpotRejected(const std::string &token);
    std::string ToString() const;

    void CreateRunner();

    // Kitap pointer'larini ve pair tipini baglar, runner OLUSTURMAZ ve
    // order book'a abone OLMAZ. Restart mutabakatinda kullaniliyor:
    // CalcStatus'un ortalama fiyat hesabi spotBookRaw_/futureBookRaw_'a
    // bagli, ama geri kurulan ticket'in piyasa verisiyle tetiklenmesi
    // istenmiyor - bkz. ReconcileRunner.
    // Kitaplar bulunamazsa false doner.
    bool AttachBooks();


    void Run(bool only_sizes_changed = false)
    {
        if (runner_)
            runner_->Run(only_sizes_changed);
    }

    void SaveStatus()
    {
        prevStatus_ = status_;
    }

    void RestoreStatus()
    {
        status_ = prevStatus_;
    }

    std::map<std::string, std::string> parseKeyValueString(const std::string &input)
    {
        std::map<std::string, std::string> result;
        std::stringstream ss(input);
        std::string pair;

        while (std::getline(ss, pair, ';'))
        {
            size_t pos = pair.find(':');
            if (pos != std::string::npos)
            {
                std::string key = pair.substr(0, pos);
                std::string value = pair.substr(pos + 1);
                result[key] = value;
            }
        }

        return result;
    }

    bool AddMatchID(uint64_t match_id)
    {
        auto it = matchIds_.find(match_id);
        if (it != matchIds_.end())
        {
            return false;
        }

        matchIds_.insert(match_id);
        return true;
    }

    std::vector<uint8_t> serialize() const override
    {
        flatbuffers::FlatBufferBuilder builder(1024);
        auto ticketOffset = spreadgw::CreateTicketChanged(
            builder,
            ticketID_,
            accountID_,
            pairID_,
            builder.CreateString(side_),
            quantity_,
            cumQty_,
            leavesQty_,
            spread_,
            avgSpread_,
            std::chrono::duration_cast<std::chrono::milliseconds>(timeStamp_.time_since_epoch()).count(),
            builder.CreateString(status_),
            builder.CreateString(owner_),
            builder.CreateString(reason_),
            static_cast<int>(execType_),
            spotOK_,
            futureOK_);

        spreadgw::EnvelopeBuilder env_builder(builder);

        env_builder.add_timestamp(std::chrono::duration_cast<std::chrono::milliseconds>(
                                      std::chrono::system_clock::now().time_since_epoch())
                                      .count());
        env_builder.add_content_type(spreadgw::MessageContent_TicketChanged);
        env_builder.add_content(ticketOffset.Union());
        auto envelope_offset = env_builder.Finish();

        builder.Finish(envelope_offset);

        uint8_t *buf = builder.GetBufferPointer();
        size_t size = builder.GetSize();
        return std::vector<uint8_t>(buf, buf + size);
    }

private:
    void SetPairType(int64_t _pair_type)
    {
        switch (_pair_type)
        {
        case 0:
            pair_type = PairType::spot_future;
            break;

        case 1:
            pair_type = PairType::future_future;
            break;

        default:
            break;
        }
    }

    static double GetMicrosecondsDifference(std::chrono::system_clock::time_point start,
                                            std::chrono::system_clock::time_point end);
    static std::string TimePointToString(std::chrono::system_clock::time_point tp);
};
