#pragma once

#include "BaseBot.hpp"
#include <OrderBookObserver.h>
#include <bots/parameters/rvt_parameter.hpp>
#include <bots/reports/rvt_report.hpp>
#include <flatbuffers/flatbuffers.h>
#include <spreadgw_generated.h>
#include <OrderBookStore.hpp>
#include <sp_common.hpp>
#include <spreads/OrderTokenManager.hpp>
#include "bots/BotStore.hpp"
#include "ouch_client/exch_execution.hpp"

class RVTBot : public BaseBotWithParameter<rvt_parameter, rvt_report>, public std::enable_shared_from_this<RVTBot>, public IOrderBookObserver, public IGatewaySerializable
{
private:
  long id_;
  long accountID_;
  std::string name_;
  std::string owner_;
  std::string status_;
  std::shared_ptr<Account> account_;
  std::shared_ptr<rvt_parameter> parameter_;
  std::shared_ptr<rvt_report> report_;

  std::shared_ptr<OrderBook> left_order_book_;
  std::shared_ptr<OrderBook> right_order_book_;

  std::vector<std::shared_ptr<exch_execution>> left_executions_;
  std::vector<std::shared_ptr<exch_execution>> right_executions_;

  std::shared_ptr<exch_order> last_left_order;
  std::shared_ptr<exch_order> last_right_order;

  std::shared_mutex _mutex;

public:
  RVTBot();
  ~RVTBot();

  void Create(const long id, const long account_id, const std::string &name, const std::string &owner, const std::string &parameter_str, const std::string &report_str) override;
  void Update(const std::string &status, const std::string &parameter_str) override;

  long GetID() const override;
  long GetAccountID() const override;
  BotType GetType() const override;
  std::string GetName() const override;
  std::string GetOwner() const override;
  std::string GetStatus() const override;
  const std::shared_ptr<Account> &GetAccount() const override;
  std::shared_ptr<rvt_parameter> GetParameter() const override;
  std::shared_ptr<rvt_report> GetReport() const override;

  void HandleAccepted(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;
  void HandleCanceled(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;
  void HandleExecution(const OrderTokenInfo &tokinfo, const std::shared_ptr<exch_order> &order, const std::shared_ptr<exch_execution> &transaction) override;
  void HandleReplaced(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;
  void HandleReplaceRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;
  void HandleOrderRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;
  void NotifyOrderBookUpdate(uint64_t order_book_id, uint8_t change_type) override;
  void HandleBookStateChanged(int64_t bookID, const std::string &newState) override;

  std::vector<uint8_t> serialize() const override;

  void CalcReport();

  void Start() override;
  void Stop() override;
};
