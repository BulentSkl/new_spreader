#pragma once

#include <string> 
#include <nlohmann/json.hpp>

class rvt_report
{
private:
  long left_cum_qty_ = 0;
  long right_cum_qty_ = 0;
  double avg_left_prc_ = 0.0;
  double avg_right_prc_ = 0.0;
  double avg_ratio_ = 0.0;
  long trade_count_ = 0;

public:
  rvt_report(const std::string &report_str)
  {

    nlohmann::json j = nlohmann::json::parse(report_str);

    left_cum_qty_ = j.value("left_cum_qty", 0L);
    right_cum_qty_ = j.value("right_cum_qty", 0L);
    trade_count_ = j.value("trade_count", 0L);
    avg_left_prc_ = j.value("avg_left_prc", 0.0);
    avg_right_prc_ = j.value("avg_right_prc", 0.0);
    avg_ratio_ = j.value("avg_ratio", 0.0);
  }

  long left_cum_qty() const { return left_cum_qty_; }
  long right_cum_qty() const { return right_cum_qty_; }
  long trade_count() const { return trade_count_; }
  double avg_left_prc() const { return avg_left_prc_; }
  double avg_right_prc() const { return avg_right_prc_; }
  double avg_ratio() const { return avg_ratio_; }

  void set_left_cum_qty(long qty) { left_cum_qty_ = qty; }
  void set_right_cum_qty(long qty) { right_cum_qty_ = qty; }
  void set_trade_count(long count) { trade_count_ = count; }
  void set_avg_left_prc(double prc) { avg_left_prc_ = prc; }
  void set_avg_right_prc(double prc) { avg_right_prc_ = prc; }
  void set_avg_ratio(double ratio)  {    avg_ratio_ = ratio;}

    std::string to_string() const
    {
      nlohmann::json j;
      j["left_cum_qty"] = left_cum_qty_;
      j["right_cum_qty"] = right_cum_qty_;
      j["trade_count"] = trade_count_;
      j["avg_left_prc"] = avg_left_prc_;
      j["avg_right_prc"] = avg_right_prc_;
      j["avg_ratio"] = avg_ratio_;
      return j.dump();
    }

    ~rvt_report() = default;
  };