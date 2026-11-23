#pragma once

#include "BaseBot.hpp"
#include <OrderBookObserver.h>
#include <bots/parameters/fra_parameter.hpp>
#include <bots/reports/fra_report.hpp>
#include <flatbuffers/flatbuffers.h>
#include <spreadgw_generated.h>
#include <OrderBookStore.hpp>
#include <sp_common.hpp>
#include <spreads/OrderTokenManager.hpp>
#include "bots/BotStore.hpp"
#include "ouch_client/exch_execution.hpp"
#include "SimpleTimer.hpp"
#include "pos_tracker.hpp"
#include <optional>

class FRABot : public BaseBotWithParameter<fra_parameter, fra_report>, public std::enable_shared_from_this<FRABot>, public IOrderBookObserver, public IGatewaySerializable
{
private:
  // Yakin vadede acik olan hedge emri. Dolmayan hedge'i yeniden fiyatlayabilmek
  // icin iptal gonderip gondermedigimizi de tutuyoruz.
  struct HedgeOrder
  {
    std::shared_ptr<exch_order> order;
    bool cancel_sent = false;
  };

  long id_ = 0;
  long accountID_ = 0;
  std::string name_;
  std::string owner_;
  std::string status_ = BotStatus::Stopped;
  std::shared_ptr<Account> account_;
  std::shared_ptr<fra_parameter> parameter_;
  std::shared_ptr<fra_report> report_;

  std::shared_ptr<OrderBook> near_order_book_;
  std::shared_ptr<OrderBook> far_order_book_;

  std::shared_ptr<exch_order> far_buy_order;
  std::shared_ptr<exch_order> far_sell_order;

  // Yakin vadedeki tum canli hedge emirleri. Tek bir pointer tutmak,
  // ust uste gelen gerceklesmelerde onceki hedge emrini kaybettiriyordu.
  std::vector<HedgeOrder> near_orders_;

  mutable std::shared_mutex _mutex;

  SimpleTimer far_timer_;

  long algo_max_qty_ = 0;

  bool allow_new_buy_order = true;
  bool allow_new_sell_order = true;

  bool sell_replacing = false;
  bool buy_replacing = false;

  // Order book durumu sureklidan cikti diye durduysak, geri donunce
  // kendiliginden devam edebilmek icin isaretliyoruz.
  bool halted_by_state_ = false;
  bool subscribed_ = false;

  std::atomic<bool> buy_close_mode_ = {false};
  std::atomic<bool> sell_close_mode_ = {false};
  PositionTracker pos_tracker_near_;
  PositionTracker pos_tracker_far_;

  void calc_current_spread();

  // Kilit *cagiran tarafindan* alinmis olmali
  void StartLocked();
  void StopLocked(bool unsubscribe);
  void HaltLocked(const char *reason, bool resumable);
  void CancelOpenFarOrders();
  void CancelHedgeOrders();
  void ClearFarBuy();
  void ClearFarSell();

  void PruneNearOrders();
  long PendingNearQty() const;
  void SyncHedge();
  void RepriceHedgeOrders();
  void SeedPositionTrackers();

  std::string NextOrderToken(char direction);
  double FloorToTick(double price);
  double CeilToTick(double price);

public:
  FRABot();
  ~FRABot();

  void Create(const long id, const long account_id, const std::string &name, const std::string &owner, const std::string &parameter_str, const std::string &report_str) override;
  void Update(const std::string &status, const std::string &parameter_str) override;

  void Cancel();
  long GetID() const override;
  long GetAccountID() const override;
  BotType GetType() const override;
  std::string GetName() const override;
  std::string GetOwner() const override;
  std::string GetStatus() const override;
  const std::shared_ptr<Account> &GetAccount() const override;
  std::shared_ptr<fra_parameter> GetParameter() const override;
  std::shared_ptr<fra_report> GetReport() const override;

  void HandleAccepted(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;
  void HandleCanceled(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;
  void HandleExecution(const OrderTokenInfo &tokinfo, const std::shared_ptr<exch_order> &order, const std::shared_ptr<exch_execution> &transaction) override;
  void HandleReplaced(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;
  void HandleReplaceRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;
  void HandleOrderRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;
  void NotifyOrderBookUpdate(uint64_t order_book_id, uint8_t change_type) override;
  void HandleBookStateChanged(int64_t bookID, const std::string &newState) override;

  std::optional<uint32_t> find_best_price_for_replace_buy();
  std::optional<uint32_t> find_best_price_for_replace_sell();

  std::vector<uint8_t> serialize() const override;

  void CalcReport();
  bool send_buy_order();
  bool send_sell_order();
  void try_replace_far_buy_order();
  void try_replace_far_sell_order();
  void Start() override;
  void Stop() override;
};
