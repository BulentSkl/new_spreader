#pragma once

#include <memory>
#include "spreadgw_generated.h"
#include "RVTBot.h"
#include "FRABot.h"

class BotFactory
{
private:
  /* data */
public:
  BotFactory(/* args */);
  ~BotFactory();

  static std::shared_ptr<BaseBot> CreateBot(const spreadgw::Job *job);
  static std::shared_ptr<BaseBot> UpdateBot(const spreadgw::Job *job);
};

BotFactory::BotFactory(/* args */)
{
}

BotFactory::~BotFactory()
{
}

inline std::shared_ptr<BaseBot> BotFactory::CreateBot(const spreadgw::Job *job)
{
  auto job_type = job->JobType() ? job->JobType()->str() : "";
  if (job_type == "RVT")
  {
    auto bot = std::make_unique<RVTBot>();
    bot->Create(job->JobID(),
                job->AccountID(),
                job->Name() ? job->Name()->str() : "",
                job->Owner() ? job->Owner()->str() : "",
                job->Parameters() ? job->Parameters()->str() : "{}",
                job->Report() ? job->Report()->str() : "{}");

    return bot;
  }
  else  if (job_type == "FRA")
  {
    std::cout << "Creating FRA Bot with ID: " << job->JobID() << std::endl;
    auto bot = std::make_unique<FRABot>();
    bot->Create(job->JobID(),
                job->AccountID(),
                job->Name() ? job->Name()->str() : "",
                job->Owner() ? job->Owner()->str() : "",
                job->Parameters() ? job->Parameters()->str() : "{}",
                job->Report() ? job->Report()->str() : "{}");

    return bot;
  }
  return nullptr;
}

inline std::shared_ptr<BaseBot> BotFactory::UpdateBot(const spreadgw::Job *job)
{
  auto bot = BotStore::Instance().GetBot(job->JobID());
  if (bot)
  { 
    bot->Update(job->Status() ? job->Status()->str() : "", job->Parameters() ? job->Parameters()->str() : "");
    return bot;
  }

  return nullptr;
}
