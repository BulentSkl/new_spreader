#include "AccountManager.hpp"
#include <nlohmann/json.hpp>
#include "sp_common.hpp"    

  bool AccountManager::Init(const std::string &accounts_file)
{
    auto acc_defs = readAccountsFile(accounts_file);
    if (acc_defs.empty())
        return false;

    for (auto &def : acc_defs)
    {
        std::shared_ptr<Account> acc = std::make_shared<Account>();
        acc->SetAccountName(def.account_name);
        acc->SetAccountID(def.account_id);
        acc->SetEnabled(def.enabled);

        if (acc->IsEnabled())
        {
            if (def.viop_ouch.enabled)
            {
                std::shared_ptr<OuchClient> viop_client = std::make_shared<OuchClient>(
                    def.viop_ouch.cpuCoreId,
                    def.account_id,
                    "V_" + def.account_name,
                    def.viop_ouch.host,
                    def.viop_ouch.port,
                    def.viop_ouch.user,
                    def.viop_ouch.pwd,
                    def.viop_ouch.account_no,
                    def.viop_ouch.afk,
                    def.viop_ouch.client_category,
                    true // is derivative
                );
                acc->SetVOPClient(viop_client);
            }
            else
            {
                app_logger->warn("Account {}: VIOP OUCH disabled, client not created", def.account_name);
            }

            if (def.pay_ouch.enabled)
            {
                std::shared_ptr<OuchClient> pay_client = std::make_shared<OuchClient>(
                    def.pay_ouch.cpuCoreId,
                    def.account_id,
                    "P_" + def.account_name,
                    def.pay_ouch.host,
                    def.pay_ouch.port,
                    def.pay_ouch.user,
                    def.pay_ouch.pwd,
                    def.pay_ouch.account_no,
                    def.pay_ouch.afk,
                    def.pay_ouch.client_category,
                    false // is derivative
                );
                acc->SetPAYClient(pay_client);
            }
            else
            {
                app_logger->warn("Account {}: PAY OUCH disabled, client not created", def.account_name);
            }

            accounts_by_id[def.account_id] = acc;
            all_accounts.push_back(acc);
        }
    }

    return true;
}

std::shared_ptr<Account> AccountManager::GetAccountById(const long id) const
{
    return FindAccountByID_Unsafe(id);
}


void AccountManager::StartAllAccounts() 
{
    for(auto acc : all_accounts)
    {
        if (auto *pay = acc->GetPAYClient())
            pay->Start();
        if (auto *viop = acc->GetVIOPClient())
            viop->Start();
    }
}

void AccountManager::StopAllAccounts() 
{
    for(auto acc : all_accounts)
    {
        app_logger->info("Stopping account: {}", acc->GetAccountName());
        if (auto *pay = acc->GetPAYClient())
            pay->Stop();
        if (auto *viop = acc->GetVIOPClient())
            viop->Stop();
    }
}

std::vector<AccountDef> AccountManager::readAccountsFile(const std::string &filename)
{
    auto read_ouch = [](const nlohmann::json &j) -> OuchDef
    {
        return OuchDef{
            j.value("host", ""),
            j.value("port", 0),
            j.value("user", ""),
            j.value("pwd", ""),
            j.value("account_no", ""),
            j.value("afk", ""),
            j.value("client_category", 1),
            j.value("cpuCoreId", 25),
            j.value("enabled", true)
        };
    };

    std::vector<AccountDef> accounts;

    try
    {
        std::ifstream file(filename);
        if (!file.is_open())
        {
            std::cerr << "Account Config dosyası açılamadı: " << filename << std::endl;
            return accounts;
        }

        nlohmann::json jsonData;
        file >> jsonData;

        for (const auto &item : jsonData)
        {
            AccountDef acc;
            acc.account_id = item.value("account_id", 0L);
            acc.account_name = item.value("account_name", "");
            acc.enabled = item.value("enabled", false);
            acc.viop_ouch = read_ouch(item.at("viop_ouch"));
            acc.pay_ouch = read_ouch(item.at("pay_ouch"));

            /* auto viop = item.at("viop_ouch");
             acc.viop_ouch.host = viop.value("host", "");
             acc.viop_ouch.port = viop.value("port", 0);
             acc.viop_ouch.user = viop.value("user", "");
             acc.viop_ouch.pwd = viop.value("pwd", "");
             acc.viop_ouch.account_no = viop.value("account_no", "");
             acc.viop_ouch.afk = viop.value("afk", "");
             acc.viop_ouch.client_category = viop.value("client_category", 1);

             auto pay = item.at("pay_ouch");
             acc.pay_ouch.host = pay.value("host", "");
             acc.pay_ouch.port = pay.value("port", 0);
             acc.pay_ouch.user = pay.value("user", "");
             acc.pay_ouch.pwd = pay.value("pwd", "");
             acc.pay_ouch.account_no = pay.value("account_no", "");
             acc.pay_ouch.afk = pay.value("afk", "");
             acc.pay_ouch.client_category = pay.value("client_category", 1);*/
            accounts.push_back(acc);
        }
    }
    catch (const std::exception &ex)
    {
        std::cerr << "readAccountsFile exception: " << ex.what() << std::endl;
    }

    return accounts;
}
