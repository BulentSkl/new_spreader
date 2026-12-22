#pragma once

#include <string>
#include <spreads/enums.hpp>
#include "ouch_client/exch_order.hpp"
#include "ouch_client/exch_execution.hpp"
#include "spreads/OrderTokenManager.hpp"
#include "Account.hpp"

enum class BotType
{
    RVT = 1,
    FRA = 2,
    STB = 3,
    IDX = 4, // endeks arbitrajı (IndexArbBot)
    OCT = 5  // one-click bracket (OctBot)
};
struct BotStatusRequest {
    static constexpr const char* Cancel = "cancel";
    static constexpr const char* Pause  = "pause"; 
    static constexpr const char* Stop   = "stop";
    static constexpr const char* Resume  = "resume"; 
    static constexpr const char* Start  = "start";
};

struct BotStatus { 
    static constexpr const char* Canceled = "canceled";
    static constexpr const char* Paused   = "paused"; 
    static constexpr const char* Running  = "running";
    static constexpr const char* Stopped  = "stopped";
    static constexpr const char* Done     = "done";
};

class BaseBot
{
public:
    virtual ~BaseBot() = default;

    virtual void Create(const long id, const long account_id, const std::string &name, const std::string &owner, const std::string &parameter_str, const std::string &report_str) = 0;
    virtual void Update(const std::string &status, const std::string &parameter_str) = 0;
    
    virtual long GetID() const = 0;
    virtual BotType GetType() const = 0;
    virtual long GetAccountID() const = 0;
    virtual std::string GetStatus() const = 0;
    virtual std::string GetName() const = 0;
    virtual std::string GetOwner() const = 0;

    virtual void HandleAccepted(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) = 0;
    virtual void HandleCanceled(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) = 0;
    virtual void HandleExecution(const OrderTokenInfo &tokinfo, const std::shared_ptr<exch_order> &order, const std::shared_ptr<exch_execution> &transaction) = 0;
    virtual void HandleReplaced(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) = 0;
    virtual void HandleReplaceRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) = 0;
    virtual void HandleOrderRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) = 0;
    virtual void HandleBookStateChanged(int64_t bookID, const std::string& newState) = 0;
    virtual void Start() = 0;
    virtual void Stop() = 0;
    // Ana döngüden ~1 ms'de bir (zamanlayıcılar, yayın); varsayılan: bir şey yapmaz
    virtual void Tick() {}
};

template <typename T, typename K>
class BaseBotWithParameter : public BaseBot
{
public:
    virtual ~BaseBotWithParameter() = default;
    virtual const std::shared_ptr<Account> &GetAccount() const = 0;
    virtual std::shared_ptr<T> GetParameter() const = 0;
    virtual std::shared_ptr<K> GetReport() const = 0;
};
