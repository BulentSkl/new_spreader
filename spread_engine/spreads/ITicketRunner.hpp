#pragma once
#include <memory>
#include <string>
#include <mutex>
#include <chrono>
#include <atomic>
#include <algorithm>
#include <spreads/enums.hpp>
#include "ouch_client/exch_order.hpp"
#include "spreads/OrderTokenManager.hpp"
#include "ouch_client/OMOrderRejected.hpp"
#include "ouch_client/OMOrderAccepted.hpp"
#include "ouch_client/OMOrderRejected.hpp"
#include "DSGateway.hpp"
#include "AccountManager.hpp"
#include "OrderBookObserver.h"
class BaseTicket; // forward declaration

enum class RunnerSide
{
    Unknown = 0,
    Buy,
    Sell
};

class ITicketRunner : public IOrderBookObserver
{
private:
    std::shared_ptr<Account> account_;
public:
    virtual ~ITicketRunner() = default;

    virtual long GetTicketID() const = 0;
    virtual void SetTicketID(long ticketId) = 0;
    virtual std::shared_ptr<BaseTicket> GetTicket() const = 0;
    virtual void SetTicket(std::shared_ptr<BaseTicket> ticket) = 0;
    virtual bool IsDone() const = 0;
    virtual void SetDone() = 0;
    virtual void DoSpread() = 0;
    virtual void Cancel(const std::string &reason = "") = 0;

    virtual void HandleAccepted(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) = 0;
    virtual void HandleCanceled(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) = 0;
    virtual void HandleExecution(const OrderTokenInfo &tokinfo, const std::shared_ptr<exch_order> &order, const std::shared_ptr<exch_execution> &transaction) = 0;
    virtual void HandleReplaced(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) = 0;
    virtual void HandleReplaceRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) = 0;
    virtual void HandleOrderRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) = 0;

    virtual void NotifyOrderBookUpdate(uint64_t order_book_id, uint8_t change_type) = 0;

    virtual void Run(bool only_sizes_changed = false) = 0;

    void SetAccount(std::shared_ptr<Account> _account) {account_ = _account;}
    // const&: uye donduruluyor, kopyalamaya gerek yok. Her cagri bir
    // refcount cifti yakiyordu.
    const std::shared_ptr<Account> &GetAccount() const {return account_;}
};
