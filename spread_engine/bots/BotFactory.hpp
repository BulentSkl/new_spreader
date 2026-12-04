#pragma once

#include <memory>
#include "spreadgw_generated.h"
#include "RVTBot.h"
#include "FRABot.h"
#include "IndexArbBot.h"

// RVT/FRA botları şimdilik kapalı (az kullanılıyor; bot altyapısında öncelik IDX botunda).
// Yeniden açmak için true yapın.
inline constexpr bool kLegacyBotsEnabled = false;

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
  if (job_type == IndexArbBot::kTypeName)
  {
    auto bot = std::make_shared<IndexArbBot>();
    bot->Create(job->JobID(),
                job->AccountID(),
                job->Name() ? job->Name()->str() : "",
                job->Owner() ? job->Owner()->str() : "",
                job->Parameters() ? job->Parameters()->str() : "{}",
                "{}");
    // Aynı id'nin DB'de gerçekleşmesi varsa (ör. restart sonrası geri kurulamamış bot) boş defterle başlamasın
    bot->RestoreState(job->Report() ? job->Report()->str() : "{}");
    const auto st = job->Status() ? job->Status()->str() : "";
    bot->SetStartRunning(st == BotStatusRequest::Start || st == BotStatusRequest::Resume);
    return bot;
  }
  if (!kLegacyBotsEnabled && (job_type == "RVT" || job_type == "FRA"))
  {
    app_logger->warn("{} botları kapalı (BotFactory::kLegacyBotsEnabled); job {} oluşturulmadı", job_type, job->JobID());
    return nullptr;
  }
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
