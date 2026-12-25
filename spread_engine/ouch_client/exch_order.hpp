#pragma once

#include <string>
#include <vector>
#include <algorithm>
#include <mutex>
#include <chrono>
#include <memory>
#include "ouch_client/exch_execution.hpp"
#include "spreadgw_generated.h"

class exch_order : public IGatewaySerializable
{
private:
    // Yalnızca aynı execution'ın (MatchID) iki kez sayılmasını önlemek için
    // tutuluyor — exch_execution nesnelerinin kendisi artık saklanmıyor.
    // Toplamlar (CumQty / TotalAmount) inkremental olarak güncellendiği için
    // listeye ihtiyaç yok; bkz. BaseTicket::CalcStatus.
    // Bir order için fill sayısı azdır, o yüzden hash map yerine düz dizi +
    // lineer arama: hashing yok, allocation yok, cache-dostu.
    // İlk kInlineMatchIds tanesi nesnenin içinde; taşma (>kInlineMatchIds fill)
    // nadir, o zaman vector devreye girer.
    static constexpr size_t kInlineMatchIds = 8;
    uint64_t seen_match_ids_[kInlineMatchIds];
    std::vector<uint64_t> seen_overflow_;
    uint8_t seen_count_ = 0;
    // MatchID'ler normal koşulda artan sırada gelir (exchange sequence).
    // last_match_id_'den büyük bir ID geldiğinde tekrar olamayacağı kesin
    // olduğundan seen_match_ids_ hiç taranmaz — tarama yalnızca gerçekten
    // şüpheli (küçük/eşit) bir ID geldiğinde, yani retransmit/duplicate
    // ihtimali olan nadir durumda çalışır.
    uint64_t last_match_id_ = 0;
    mutable std::mutex executions_mutex; // Thread safety için

    // MatchID'yi kayıtlara ekler. Çağıran executions_mutex'i tutuyor olmalı.
    void RecordMatchId(uint64_t match_id)
    {
        if (seen_count_ < kInlineMatchIds)
            seen_match_ids_[seen_count_++] = match_id;
        else
            seen_overflow_.push_back(match_id);
    }

    // Çağıran executions_mutex'i tutuyor olmalı.
    bool SeenMatchId(uint64_t match_id) const
    {
        const uint8_t n = seen_count_ < kInlineMatchIds ? seen_count_ : kInlineMatchIds;
        for (uint8_t i = 0; i < n; ++i)
            if (seen_match_ids_[i] == match_id)
                return true;
        return std::find(seen_overflow_.begin(), seen_overflow_.end(), match_id) !=
               seen_overflow_.end();
    }

public:
    // Properties
    uint32_t OrderBookID;
    std::string Symbol;
    std::string OrderToken;
    std::string OrigOrderToken;
    int64_t TicketID;
    int64_t AccountID;
    int64_t PairID;
    std::string AlgoRef;
    std::string Side;
    char WireSide = 0; // OUCH'a gönderilen ham taraf karakteri (B/S/T/E) - short sell reprice retry için
    std::string ClientAccount;
    std::string Channel;
    int64_t OrderID;
    int64_t Quantity;
    int64_t CumQty;
    int64_t TotalAmount = 0; // Σ(fill fiyatı × fill miktarı) — ortalama fiyat için
    int64_t LeavesQty;
    uint32_t Price;
    int64_t TimeInForce;
    int64_t OrderState;
    std::string OrderStatus;
    std::string Description;
    int CancelReason;
    int32_t ContractSize = 1;
    int32_t PriceMultiplier = 1; // Fiyat çarpanı, varsayılan 1
    uint64_t TimeStamp;

    // std::shared_ptr<NQSymbol> OrderSymbol;
    // std::shared_ptr<ITicketRunner> Runner;

    // Constructor
    exch_order()
        : OrderBookID(0), TicketID(0), Quantity(0), CumQty(0), LeavesQty(0), Price(0), TimeInForce(0), OrderState(0),
          CancelReason(0), TimeStamp(0)
    {
        // Kasıtlı olarak burada hiçbir allocation yok — bkz. seen_match_ids_.
        // seen_match_ids_ da bilerek sıfırlanmıyor; hangi elemanların geçerli
        // olduğunu seen_count_ söylüyor.
    }

    // Copy constructor
    // Burada other'in mutex'i KILITLENMEZ: operator= zaten her iki mutex'i
    // std::lock ile birlikte aliyor. Onceden burada alinan kilit, recursive
    // olmayan mutex'in operator= icinde ikinci kez kilitlenmesine, yani
    // deadlock'a yol aciyordu. Insa edilmekte olan nesne henuz baska bir
    // thread'e gorunur olmadigi icin *this tarafinda da kilide gerek yok.
    exch_order(const exch_order &other)
    {
        *this = other;
    }

    // Assignment operator
    exch_order &operator=(const exch_order &other)
    {
        if (this != &other)
        {
            std::lock(executions_mutex, other.executions_mutex);
            std::lock_guard<std::mutex> lock1(executions_mutex, std::adopt_lock);
            std::lock_guard<std::mutex> lock2(other.executions_mutex, std::adopt_lock);

            OrderBookID = other.OrderBookID;
            Symbol = other.Symbol;
            OrderToken = other.OrderToken;
            OrigOrderToken = other.OrigOrderToken;
            TicketID = other.TicketID;
            PairID = other.PairID;
            AccountID = other.AccountID;
            AlgoRef = other.AlgoRef;
            Side = other.Side;
            WireSide = other.WireSide;
            ClientAccount = other.ClientAccount;
            OrderID = other.OrderID;
            Quantity = other.Quantity;
            CumQty = other.CumQty;
            LeavesQty = other.LeavesQty;
            Price = other.Price;
            TimeInForce = other.TimeInForce;
            OrderState = other.OrderState;
            OrderStatus = other.OrderStatus;
            Description = other.Description;
            CancelReason = other.CancelReason;
            ContractSize = other.ContractSize;
            PriceMultiplier = other.PriceMultiplier;
            Channel = other.Channel;
            TimeStamp = other.TimeStamp;
            //  OrderSymbol = other.OrderSymbol;
            //  Runner = other.Runner;
            TotalAmount = other.TotalAmount;
            std::copy_n(other.seen_match_ids_, kInlineMatchIds, seen_match_ids_);
            seen_overflow_ = other.seen_overflow_;
            seen_count_ = other.seen_count_;
            last_match_id_ = other.last_match_id_;
        }
        return *this;
    }

    // Move constructor
    // Copy constructor ile ayni gerekce: kilitlemeyi operator= yapiyor.
    exch_order(exch_order &&other) noexcept
    {
        *this = std::move(other);
    }

    // Move assignment operator
    exch_order &operator=(exch_order &&other) noexcept
    {
        if (this != &other)
        {
            std::lock(executions_mutex, other.executions_mutex);
            std::lock_guard<std::mutex> lock1(executions_mutex, std::adopt_lock);
            std::lock_guard<std::mutex> lock2(other.executions_mutex, std::adopt_lock);

            OrderBookID = other.OrderBookID;
            Symbol = std::move(other.Symbol);
            OrderToken = std::move(other.OrderToken);
            OrigOrderToken = std::move(other.OrigOrderToken);
            TicketID = other.TicketID;
            PairID = other.PairID;
            AccountID = other.AccountID;
            AlgoRef = std::move(other.AlgoRef);
            Side = std::move(other.Side);
            WireSide = other.WireSide;
            ClientAccount = std::move(other.ClientAccount);
            OrderID = std::move(other.OrderID);
            Quantity = other.Quantity;
            CumQty = other.CumQty;
            LeavesQty = other.LeavesQty;
            Price = other.Price;
            TimeInForce = other.TimeInForce;
            OrderState = other.OrderState;
            OrderStatus = std::move(other.OrderStatus);
            Description = std::move(other.Description);
            CancelReason = other.CancelReason;
            ContractSize = other.ContractSize;
            PriceMultiplier = other.PriceMultiplier;
            Channel = std::move(other.Channel);
            TimeStamp = other.TimeStamp;
            //    OrderSymbol = std::move(other.OrderSymbol);
            //     Runner = std::move(other.Runner);
            TotalAmount = other.TotalAmount;
            std::copy_n(other.seen_match_ids_, kInlineMatchIds, seen_match_ids_);
            seen_overflow_ = std::move(other.seen_overflow_);
            seen_count_ = other.seen_count_;
            last_match_id_ = other.last_match_id_;
        }
        return *this;
    }

    // Destructor
    virtual ~exch_order() = default;

    // Methods

    bool AddExecution(const std::shared_ptr<exch_execution> &execution)
    {
        std::lock_guard<std::mutex> lock(executions_mutex);

        // Hızlı yol: MatchID her zamankinden büyükse (normal, artan sıradaki
        // execution akışı) tekrar olması imkansız — seen_match_ids_ taranmaz.
        // Yalnızca küçük/eşit bir ID geldiğinde (retransmit/duplicate şüphesi)
        // yavaş yola (lineer arama) düşülür.
        bool is_duplicate = false;
        if (execution->MatchID <= last_match_id_)
            is_duplicate = SeenMatchId(execution->MatchID);
        else
            last_match_id_ = execution->MatchID;

        if (!is_duplicate)
        {
            RecordMatchId(execution->MatchID);

            int64_t qty = static_cast<int64_t>(execution->Quantity);
            CumQty += qty;
            LeavesQty -= qty;
            TotalAmount += qty * static_cast<int64_t>(execution->Price);

            if (LeavesQty == 0)
            {
                OrderStatus = "F";
            }
            else if (CumQty > 0)
            {
                OrderStatus = "A";
            }
            return true;
        }
        return false;
    }

    // Borsa onayladigi Replace'in toplam miktarini isler (dolan kisim dahil).
    // Dolumlar onaydan once gelmis olabilir; kalan, CumQty'den yeniden turetilir.
    // Emirde kalan yoksa true doner.
    bool ApplyReplacedQuantity(int64_t total_qty)
    {
        std::lock_guard<std::mutex> lock(executions_mutex);

        Quantity = total_qty;
        LeavesQty = total_qty > CumQty ? total_qty - CumQty : 0;
        if (LeavesQty == 0)
            OrderStatus = "F";
        else if (CumQty > 0)
            OrderStatus = "A"; // eski miktara gore "F" olmus olabilir
        return LeavesQty == 0;
    }

    // Restart mutabakati icin: DB'den geri okunan bir gerceklesmeyi emrin
    // toplamlarina isler ve MatchID'sini "gorulmus" olarak isaretler.
    // AddExecution'dan farki LeavesQty'ye dokunmamasi - kalan miktar
    // bist_orders satirindan geliyor, buradan turetilmiyor. Boylece OUCH
    // replay'inde ayni MatchID tekrar gelirse AddExecution onu duplicate
    // sayip ikinci kez toplamaz.
    void RestoreExecution(uint64_t match_id, int64_t qty, int64_t raw_price)
    {
        std::lock_guard<std::mutex> lock(executions_mutex);

        if (match_id <= last_match_id_ && SeenMatchId(match_id))
            return;

        RecordMatchId(match_id);
        if (match_id > last_match_id_)
            last_match_id_ = match_id;

        CumQty += qty;
        TotalAmount += qty * raw_price;
    }

    std::vector<uint8_t> serialize() const override
    {
        flatbuffers::FlatBufferBuilder builder(1024);
        auto ordOffset = spreadgw::CreateExch_order(
            builder,
            OrderBookID,
            builder.CreateString(Symbol),
            builder.CreateString(OrderToken),
            builder.CreateString(OrigOrderToken),
            builder.CreateString(Channel),
            AccountID,
            TicketID,
            builder.CreateString(AlgoRef),
            builder.CreateString(Side),
            builder.CreateString(ClientAccount),
            OrderID,
            Quantity, CumQty, LeavesQty, Price, TimeInForce, OrderState,
            builder.CreateString(OrderStatus),
            builder.CreateString(Description),
            CancelReason,
            TimeStamp,
            TotalAmount);

        spreadgw::EnvelopeBuilder env_builder(builder);

        env_builder.add_timestamp(std::chrono::duration_cast<std::chrono::milliseconds>(
                                      std::chrono::system_clock::now().time_since_epoch())
                                      .count());
        env_builder.add_content_type(spreadgw::MessageContent_Exch_order);
        env_builder.add_content(ordOffset.Union());
        auto envelope_offset = env_builder.Finish();

        builder.Finish(envelope_offset);

        uint8_t *buf = builder.GetBufferPointer();
        size_t size = builder.GetSize();
        return std::vector<uint8_t>(buf, buf + size);
    }

    // Check if execution exists
    bool HasExecution(uint64_t matchID) const
    {
        std::lock_guard<std::mutex> lock(executions_mutex);
        return SeenMatchId(matchID);
    }

    // Ortalama gerceklesme fiyati, ham (borsa tick) cinsinden.
    // TotalAmount = S(fill fiyati x fill miktari) ve CumQty zaten
    // AddExecution icinde inkremental tutuluyor; burada yalnizca bolme var.
    // Hic gerceklesme yoksa 0 doner.
    double AvgExecPriceRaw() const
    {
        std::lock_guard<std::mutex> lock(executions_mutex);
        if (CumQty <= 0)
            return 0.0;
        return static_cast<double>(TotalAmount) / static_cast<double>(CumQty);
    }

    // Ortalama gerceklesme fiyati, gercek fiyat cinsinden (PriceMultiplier
    // uygulanmis). PriceMultiplier emir olusturulurken orderbook'tan
    // dolduruluyor (OuchClient::SendOrder / RestoreManager).
    double AvgExecPrice() const
    {
        const double raw = AvgExecPriceRaw();
        return PriceMultiplier > 0 ? raw / static_cast<double>(PriceMultiplier) : raw;
    }

    // Get execution count
    size_t GetExecutionCount() const
    {
        std::lock_guard<std::mutex> lock(executions_mutex);
        return seen_count_ + seen_overflow_.size();
    }
};
