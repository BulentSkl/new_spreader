#pragma once

#include <unordered_map>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <vector>
#include "BaseBot.hpp"

class BotStore
{
public:
  static BotStore &Instance()
  {
    static BotStore instance;
    return instance;
  }

  void AddBot(std::shared_ptr<BaseBot> bot)
  {
    if (!bot)
      return;
    std::unique_lock<std::shared_mutex> lock(_mutex);
    _bots[bot->GetID()] = bot;
  }

  std::shared_ptr<BaseBot> GetBot(long botID) const
  {
    std::shared_lock<std::shared_mutex> lock(_mutex);
    auto it = _bots.find(botID);
    if (it != _bots.end())
    {
      return it->second;
    }
    return nullptr;
  }

  bool Exists(long botID) const
  {
    std::shared_lock<std::shared_mutex> lock(_mutex);
    return _bots.contains(botID);
  }

  std::vector<std::shared_ptr<BaseBot>> GetAllBots() const
  {
    std::shared_lock<std::shared_mutex> lock(_mutex);
    std::vector<std::shared_ptr<BaseBot>> all;
    all.reserve(_bots.size());
    for (const auto &[id, bot] : _bots)
    {
      all.push_back(bot);
    }
    return all;
  }

  void RemoveBot(long botID)
  {
    std::unique_lock<std::shared_mutex> lock(_mutex);
    _bots.erase(botID);
  }

  void HandleBookStateChange(int64_t bookID, const std::string &newState)
  {
    std::shared_lock<std::shared_mutex> lock(_mutex);

    for (const auto &[id, bot] : _bots)
    {
      bot->HandleBookStateChanged(bookID, newState);
    }
  }

private:
  mutable std::shared_mutex _mutex;
  std::unordered_map<long, std::shared_ptr<BaseBot>> _bots;
};