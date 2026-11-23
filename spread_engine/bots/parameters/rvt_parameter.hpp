#pragma once

#include <string>
#include <nlohmann/json.hpp>

class rvt_parameter
{
private:
  std::string left_symbol_;
  std::string right_symbol_;
  double target_ratio_;
  uint8_t side_;
  long target_amount_;
  long target_left_quantity_;
  double right_hedge_qty_;


public:
  rvt_parameter(const std::string &parameter_str)
  {
    nlohmann::json j = nlohmann::json::parse(parameter_str);

    // if (!j.contains("LeftSymOBookID") || !j.contains("RightSymOBookID") ||
    //     !j.contains("TargetRatio") || !j.contains("Side") ||
    //     !j.contains("TargetAmount") || !j.contains("TargetLeftSymQty"))
    // {
    //   throw std::invalid_argument("missing json field");
    // }

    left_symbol_ = j.at("leftsym").get<std::string>();
    right_symbol_ = j.at("rightsym").get<std::string>();
    target_ratio_ = j.at("ratio").get<double>();
    side_ = j.at("side").get<uint8_t>();
    target_amount_ = j.at("amount").get<long>();
    target_left_quantity_ = j.at("qty").get<long>();
    right_hedge_qty_= j.at("rhedgeqty").get<double>();
  }

  std::string left_symbol() const { return left_symbol_; }
  std::string right_symbol() const { return right_symbol_; }
  double target_ratio() const { return target_ratio_; }
  uint8_t side() const { return side_; }
  long target_amount() const { return target_amount_; }
  long target_left_quantity() const { return target_left_quantity_; }
  double right_hedge_qty() const { return right_hedge_qty_; }

  std::string to_string() const
  {
    nlohmann::json j;
    j["leftsym"] = left_symbol_;
    j["rightsym"] = right_symbol_;
    j["ratio"] = target_ratio_;
    j["side"] = side_;
    j["amount"] = target_amount_;
    j["qty"] = target_left_quantity_;
    j["rhedgeqty"] = right_hedge_qty_;

    return j.dump();
  }

  ~rvt_parameter() = default;
};