#pragma once

#include <atomic>
#include <vector>
#include <string>
#include <memory>
#include <cstdint>
#include <functional>
#include <flatbuffers/flatbuffers.h>
#include <IGatewaySerializable.hpp>
#include <spreadgw_generated.h>
#include "ladder.hpp"
#include "DSGateway.hpp"

/*
 * Her OrderBook için tek bir instance yaratılır (subscribe anında).
 * Ladder seviyesi değişince dirty flag set edilir ve nesne DSGateway
 * kuyruğuna en fazla bir kez girer (in_queue_ atomic flag ile korunur).
 * serialize() sender thread'inden çağrılır; dirty bitleri drainler,
 * LadderDelta flatbuffer üretir, sonra in_queue_'yu sıfırlar.
 */
class LadderDeltaBatch : public IGatewaySerializable,
                         public std::enable_shared_from_this<LadderDeltaBatch>
{
public:
    LadderDeltaBatch(uint64_t book_id, std::string symbol, const Ladder *ladder,
                     std::function<int64_t()> vwap_getter = nullptr)
        : book_id_(book_id), symbol_(std::move(symbol)), ladder_(ladder),
          vwap_getter_(std::move(vwap_getter))
    {}

    // Ladder init tamamlandıktan sonra çağrılır
    void resize(int total_size)
    {
        size_   = total_size;
        dirty_bids_ = std::make_unique<std::atomic<uint8_t>[]>(total_size);
        dirty_asks_ = std::make_unique<std::atomic<uint8_t>[]>(total_size);
        for (int i = 0; i < total_size; ++i)
        {
            dirty_bids_[i].store(0, std::memory_order_relaxed);
            dirty_asks_[i].store(0, std::memory_order_relaxed);
        }
    }

    void subscribe()   { subscribed_.store(true,  std::memory_order_release); }
    void unsubscribe() { subscribed_.store(false, std::memory_order_release);
                         in_queue_.store(false,   std::memory_order_release); }

    bool is_subscribed() const { return subscribed_.load(std::memory_order_acquire); }

    // Önce snapshot gönder, sonra delta akışını aç (gateway snapshot'sız delta'yı yok sayar)
    void sendSnapshotAndSubscribe()
    {
        struct SnapshotPayload : IGatewaySerializable
        {
            explicit SnapshotPayload(std::vector<uint8_t> d) : data_(std::move(d)) {}
            std::vector<uint8_t> serialize() const override { return data_; }
            std::vector<uint8_t> data_;
        };
        DSGateway::instance().send_object(std::make_shared<SnapshotPayload>(serializeSnapshot()));
        subscribe();
    }

    // Market data thread'inden çağrılır — lock-free
    inline void markBidDirty(int idx)
    {
        if (!subscribed_.load(std::memory_order_relaxed)) return;
        dirty_bids_[idx].store(1, std::memory_order_relaxed);
        tryEnqueue();
    }

    inline void markAskDirty(int idx)
    {
        if (!subscribed_.load(std::memory_order_relaxed)) return;
        dirty_asks_[idx].store(1, std::memory_order_relaxed);
        tryEnqueue();
    }

    // Sender thread'inden çağrılır — delta gönderir
    std::vector<uint8_t> serialize() const override
    {
        flatbuffers::FlatBufferBuilder fbb(4096);
        std::vector<flatbuffers::Offset<spreadgw::LadderLevel>> levels;

        for (int i = 0; i < size_; ++i)
        {
            if (dirty_bids_[i].exchange(0, std::memory_order_relaxed))
            {
                const Level &lv = ladder_->bidLevelAt(i);
                int64_t price = lv.price ? lv.price : ladder_->priceAtIndex(i);
                levels.push_back(spreadgw::CreateLadderLevel(fbb, price, lv.qty, lv.count, 0));
            }
            if (dirty_asks_[i].exchange(0, std::memory_order_relaxed))
            {
                const Level &lv = ladder_->askLevelAt(i);
                int64_t price = lv.price ? lv.price : ladder_->priceAtIndex(i);
                levels.push_back(spreadgw::CreateLadderLevel(fbb, price, lv.qty, lv.count, 1));
            }
        }

        // in_queue_ sıfırla — dirty drain'den SONRA
        in_queue_.store(false, std::memory_order_release);

        auto delta = spreadgw::CreateLadderDelta(fbb,
            static_cast<int64_t>(book_id_),
            fbb.CreateVector(levels),
            vwap_getter_ ? vwap_getter_() : 0);

        fbb.Finish(spreadgw::CreateEnvelope(fbb, 0, 0,
            spreadgw::MessageContent_LadderDelta, delta.Union()));

        return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
    }

    // Subscribe anında çağrılır — tüm dolu seviyeleri taşır
    std::vector<uint8_t> serializeSnapshot() const
    {
        flatbuffers::FlatBufferBuilder fbb(65536);
        std::vector<flatbuffers::Offset<spreadgw::LadderLevel>> levels;

        for (int i = 0; i < size_; ++i)
        {
            const Level &bid = ladder_->bidLevelAt(i);
            if (!bid.empty())
            {
                int64_t price = bid.price ? bid.price : ladder_->priceAtIndex(i);
                levels.push_back(spreadgw::CreateLadderLevel(fbb, price, bid.qty, bid.count, 0));
            }
            const Level &ask = ladder_->askLevelAt(i);
            if (!ask.empty())
            {
                int64_t price = ask.price ? ask.price : ladder_->priceAtIndex(i);
                levels.push_back(spreadgw::CreateLadderLevel(fbb, price, ask.qty, ask.count, 1));
            }
        }

        int64_t upper_limit = size_ > 0 ? ladder_->priceAtIndex(size_ - 1) : 0;
        int64_t lower_limit = size_ > 0 ? ladder_->priceAtIndex(0) : 0;

        auto snap = spreadgw::CreateLadderSnapshot(fbb,
            static_cast<int64_t>(book_id_),
            fbb.CreateString(symbol_),
            fbb.CreateVector(levels),
            upper_limit,
            lower_limit,
            vwap_getter_ ? vwap_getter_() : 0);

        fbb.Finish(spreadgw::CreateEnvelope(fbb, 0, 0,
            spreadgw::MessageContent_LadderSnapshot, snap.Union()));

        return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
    }

private:
    inline void tryEnqueue()
    {
        if (!in_queue_.exchange(true, std::memory_order_acq_rel))
            DSGateway::instance().send_object(shared_from_this());
    }

    uint64_t      book_id_;
    std::string   symbol_;
    const Ladder *ladder_;   // non-owning
    std::function<int64_t()> vwap_getter_;

    int size_ = 0;
    mutable std::unique_ptr<std::atomic<uint8_t>[]> dirty_bids_;
    mutable std::unique_ptr<std::atomic<uint8_t>[]> dirty_asks_;

    mutable std::atomic<bool> in_queue_{false};
    std::atomic<bool>         subscribed_{false};
};
