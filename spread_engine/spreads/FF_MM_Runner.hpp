#pragma once
#include "spreads/BaseTicket.hpp"
#include <memory>
#include <string>
#include <mutex>
#include <chrono>
#include <atomic>
#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include <sstream>
#include <iostream>
#include <vector>
#include <list>
#include <fstream>
#include <filesystem>
#include <cassert>
#include <spreads/enums.hpp>
#include "ouch_client/exch_order.hpp"
#include "ouch_client/exch_execution.hpp"
#include <spreads/ITicketRunner.hpp>

class FF_MM_Runner : public std::enable_shared_from_this<ITicketRunner>, public ITicketRunner, public IOrderBookObserver
{
public:
    static constexpr int ON_BOOK = 1;
    static constexpr int NOT_ON_BOOK = 2;

private:
    long ticketID_;
    std::shared_ptr<BaseTicket> ticket_;
    std::atomic<bool> done_{false};
    MMStates state_{MMStates::WaitingSpread};
    mutable std::mutex locker_;
    std::atomic<bool> isRunningNow_{false};
    mutable std::mutex exec_locker_;
    RunnerSide runnerSide_{RunnerSide::Unknown};
    int spot_ord_count = 0;
    int fut_ord_count = 0;
    long total_sent_qty = 0;

public:
    explicit FF_MM_Runner(std::shared_ptr<BaseTicket> ticket);

    // ITicketRunner interface
    long GetTicketID() const override { return ticketID_; }
    void SetTicketID(long ticketId) override { ticketID_ = ticketId; }
    std::shared_ptr<BaseTicket> GetTicket() const override { return ticket_; }
    void SetTicket(std::shared_ptr<BaseTicket> ticket) override { ticket_ = ticket; }
    bool IsDone() const override { return done_.load(); }
    void SetDone() override;
    void Cancel(const std::string &reason = "") override;

    void DoSpread() override;
    void Run(bool only_sizes_changed = false) override;

    void HandleAccepted(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;
    void HandleCanceled(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;
    void HandleExecution(const OrderTokenInfo &tokinfo, const std::shared_ptr<exch_order> &order, const std::shared_ptr<exch_execution> &transaction) override;
    void HandleReplaced(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;
    void HandleReplaceRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;
    void HandleOrderRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;

    void NotifyOrderBookUpdate(uint64_t order_book_id, uint8_t update_type) override;

private:
    void SendOrders(std::shared_ptr<BaseTicket> ticket,
                    OrderBook *nearOrderBook,
                    OrderBook *farOrderBook);

    bool HasPendingOrders() const;
    bool CanSendNewOrders() const;
};