#pragma once

#include "ouch_client/OuchClient.hpp"

class Account
{
public:
    bool IsEnabled() const { return enabled_; }

    std::string GetAccountName() const { return account_name_; }
    long GetAccountID() const { return account_id_; }
    // Ham pointer: OuchClient'lar AccountManager::Load icinde bir kez
    // olusturuluyor, Set*Client sadece orada cagriliyor ve hicbir zaman
    // degistirilmiyor; sahipligi asagidaki shared_ptr uyeleri tutuyor, yani
    // Account yasadigi surece bu pointer'lar gecerli. shared_ptr dondurmek
    // sicak yolda (GetAccount()->GetPAYClient()->SendOrder(...)) emir basina
    // gereksiz bir refcount cifti demekti - ustelik kontrol blogu butun
    // runner/thread'ler tarafindan paylasildigi icin cekismeli.
    OuchClient *GetVIOPClient() const { return viop_ouch_.get(); }
    OuchClient *GetPAYClient() const { return pay_ouch_.get(); }
    // Kanal accounts.json'da kapatildiysa (ouch enabled=false) nullptr doner.
    OuchClient *GetClientByChannel(const std::string &channel) const
    {
        return channel == "S" ? pay_ouch_.get() : viop_ouch_.get();
    }

    void SetAccountName(const std::string &acc_name) { account_name_ = acc_name; }
    void SetAccountID(const long id) { account_id_ = id; }
    void SetVOPClient(std::shared_ptr<OuchClient> client) { viop_ouch_ = client; }
    void SetPAYClient(std::shared_ptr<OuchClient> client) { pay_ouch_ = client; }
    void SetEnabled(const bool enabled) { enabled_ = enabled; }
    void ManualCancelOrder(std::string &order_token, std::string &channel) const;
    void ReplaceBISTOrder(std::string &order_token, uint32_t orderbook_id, std::string &side, int32_t price, int64_t qty, std::string &channel) const;
    void SendManualBISTOrder(
        const std::string &market, 
        const std::string &order_token,
        uint32_t orderbook_id, 
        const std::string &side, 
        int32_t price, 
        int64_t qty) const;
    void PTRM_Panic(const std::string &reason) const;

private:
    std::shared_ptr<OuchClient> viop_ouch_;
    std::shared_ptr<OuchClient> pay_ouch_;
    std::string account_name_;
    long account_id_;
    bool enabled_;
};
 
 