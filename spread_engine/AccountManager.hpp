#pragma once

#include <unordered_map>
#include <vector>
#include <memory>
#include <mutex>
#include <string>
#include <algorithm>

#include "Account.hpp"

struct OuchDef
{
    std::string host;
    int port;
    std::string user;
    std::string pwd;
    std::string account_no;
    std::string afk = "";
    uint8_t client_category;
    uint8_t cpuCoreId;
    bool enabled = true; // false ise bu kanal icin OuchClient olusturulmaz
};

struct AccountDef
{
    bool enabled;
    long account_id;
    std::string account_name;

    OuchDef viop_ouch;
    OuchDef pay_ouch;

    AccountDef() = default;
};

class AccountManager
{
private:
    std::unordered_map<long, std::shared_ptr<Account>> accounts_by_id;

    std::vector<std::shared_ptr<Account>> all_accounts;

    AccountManager() = default;

public:
    ~AccountManager() = default;

    // Copy constructor ve assignment operator'ı delete ediyoruz
    AccountManager(const AccountManager &) = delete;
    AccountManager &operator=(const AccountManager &) = delete;
    AccountManager(AccountManager &&) = delete;
    AccountManager &operator=(AccountManager &&) = delete;

    // Singleton instance getter - thread-safe
    static AccountManager &GetInstance()
    {
        static AccountManager instance;
        return instance;
    }

    std::shared_ptr<Account> GetAccountById(const long id) const;

    bool Init(const std::string &accounts_file);
    std::vector<std::shared_ptr<Account>> GetAllAccounts() const { return all_accounts; }
    void StartAllAccounts();
    void StopAllAccounts();
    // void Clear();

private:
    std::vector<AccountDef> readAccountsFile(const std::string &filename);
    inline std::shared_ptr<Account> FindAccountByID_Unsafe(long account_id) const
    {
        auto it = accounts_by_id.find(account_id);
        return (it != accounts_by_id.end()) ? it->second : nullptr;
    }
};
