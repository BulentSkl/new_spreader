#pragma once

#include <string>
#include <nlohmann/json.hpp>

class fra_parameter
{
private:

  long pair_id_;
  long max_position_;
  long max_order_qty_;
  long min_spread_;
  long near_current_pos_;
  long far_current_pos_;
  bool close_only_;

public:
  fra_parameter(const std::string &parameter_str)
  {
    nlohmann::json j = nlohmann::json::parse(parameter_str);
    pair_id_ = j.at("pair_id").get<long>();
    max_position_ = j.at("max_position").get<long>();
    max_order_qty_ = j.at("max_order_qty").get<long>();
    min_spread_ = j.at("min_spread").get<long>();
    near_current_pos_ =  j.at("near_cur_pos").get<long>();
    far_current_pos_ =  j.at("far_cur_pos").get<long>();
    close_only_ = j.at("close_only").get<bool>();
  }

  long pair_id() const { return pair_id_; }
  long max_position() const { return max_position_; }
  long max_order_qty() const { return max_order_qty_; }
  long min_spread() const { return min_spread_; }
  long near_current_pos() const { return near_current_pos_; }
  long far_current_pos() const { return far_current_pos_; }
  bool close_only() const { return close_only_; }

  std::string to_string() const
  {
    nlohmann::json j;
    j["pair_id"] = pair_id_;
    j["max_position"] = max_position_;
    j["max_order_qty"] = max_order_qty_;
    j["min_spread"] = min_spread_;
    j["near_cur_pos"] = near_current_pos_;
    j["far_cur_pos"] = far_current_pos_;
    j["close_only"] = close_only_;
    return j.dump();
  }  

  ~fra_parameter() = default;
};