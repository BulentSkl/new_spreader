#pragma once

#include <string>
#include <nlohmann/json.hpp>

class fra_report
{
private:
  long trade_count_ = 0;
  long far_current_pos_ = 0;
  long near_current_pos_ = 0;
  double open_spread_ = 0.0;
  long current_spread_ = 0;
  double buy_order_price_ = 0.0;
  double sell_order_price_ = 0.0;
  double pl_tl_ = 0.0;
  long buy_order_spread_ = 0;
  long sell_order_spread_ = 0;
  // Restart sonrasi pozisyon takibinin dogru devam edebilmesi icin saklanir
  double far_avg_price_ = 0.0;
  double near_avg_price_ = 0.0;
  // Emir token sirasi: trade_count'tan ayri tutulur, restart'ta token
  // tekrarini onlemek icin kalici olmasi gerekir
  long order_seq_ = 0;

public:
  fra_report(const std::string &report_str)
  {
    nlohmann::json j = nlohmann::json::parse(report_str);
    trade_count_ = j.value("trade_count", 0L);
    open_spread_ = j.value("open_spread", 0.0);
    far_current_pos_ = j.value("far_current_pos", 0L);
    near_current_pos_ = j.value("near_current_pos", 0L);
    current_spread_ = j.value("current_spread", 0L);
    buy_order_price_ = j.value("buy_order_price", 0.0);
    sell_order_price_ = j.value("sell_order_price", 0.0);
    buy_order_spread_ = j.value("buy_order_spread", 0);
    sell_order_spread_ = j.value("sell_order_spread", 0);
    pl_tl_ = j.value("pl_tl", 0.0);
    far_avg_price_ = j.value("far_avg_price", 0.0);
    near_avg_price_ = j.value("near_avg_price", 0.0);
    order_seq_ = j.value("order_seq", 0L);
  }

  long trade_count() const { return trade_count_; }
  long far_current_pos() const { return far_current_pos_; }
  long near_current_pos() const { return near_current_pos_; }
  double open_spread() const { return open_spread_; }
  double pl_tl() const { return pl_tl_; }
  long current_spread() const { return current_spread_; }
  double buy_order_price() const { return buy_order_price_; }
  double sell_order_price() const { return sell_order_price_; }
  void set_trade_count(long count) { trade_count_ = count; }
  void set_far_current_pos(long pos) { far_current_pos_ = pos; }
  void set_near_current_pos(long pos) { near_current_pos_ = pos; }
  void set_open_spread(double spread) { open_spread_ = spread; }
  void set_current_spread(long spread) { current_spread_ = spread; }
  void set_buy_order_price(double price)
  {
    if (price == 0.0)
      buy_order_spread_ = 0;
    buy_order_price_ = price;
  }
  void set_sell_order_price(double price)
  {
    if (price == 0.0)
      sell_order_spread_ = 0;
    sell_order_price_ = price;
  }
  void set_buy_order_spread(long spread) { buy_order_spread_ = spread; }
  void set_sell_order_spread(long spread) { sell_order_spread_ = spread; }
  
  void set_pl_tl(double pl) { pl_tl_ = pl; }

  double far_avg_price() const { return far_avg_price_; }
  double near_avg_price() const { return near_avg_price_; }
  long order_seq() const { return order_seq_; }
  void set_far_avg_price(double price) { far_avg_price_ = price; }
  void set_near_avg_price(double price) { near_avg_price_ = price; }
  void set_order_seq(long seq) { order_seq_ = seq; }

  std::string to_string() const
  {
    nlohmann::json j;

    j["trade_count"] = trade_count_;
    j["far_current_pos"] = far_current_pos_;
    j["near_current_pos"] = near_current_pos_;
    j["open_spread"] = open_spread_;
    j["current_spread"] = current_spread_;
    j["buy_order_price"] = buy_order_price_;
    j["sell_order_price"] = sell_order_price_;
    j["pl_tl"] = pl_tl_;
    j["buy_order_spread"] = buy_order_spread_;
    j["sell_order_spread"] = sell_order_spread_;
    j["far_avg_price"] = far_avg_price_;
    j["near_avg_price"] = near_avg_price_;
    j["order_seq"] = order_seq_;
    return j.dump();
  }

  ~fra_report() = default;
};