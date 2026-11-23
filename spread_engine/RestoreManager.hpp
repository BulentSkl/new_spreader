#pragma once

#include <memory>
#include <string>
#include <vector>
#include <chrono>

class BaseTicket;

// Yeniden baslatma sonrasi mutabakat.
//
// Sorun: motor kapanip acildiginda TicketStore ve OuchClient::exch_orders bos
// basliyordu. OUCH oturumu acilinca borsa, kapali gecen sureye ait
// Accepted/Executed/Canceled mesajlarini replay ediyor, ama bu mesajlarin
// hepsi "Order not found in exch_orders" / "Ticket not found" deyip
// dusuruluyordu. Sonuc: borsada gerceklesmis emirlerin son durumu ne
// ticket'a ne de DB'ye yansiyordu.
//
// Cozum iki asamali:
//   1) Load()  - OUCH baglantisi ACILMADAN ONCE, DB'den acik ticket'lari,
//                emirlerini ve gerceklesmelerini geri kurar. Boylece replay
//                bos bir dunyaya degil, gercek duruma dusuyor.
//   2) Sweep() - replay susunca acik kalan emirleri iptal eder ve geri
//                kurulan ticket'lari kapatir. Restart sonrasi hicbir ticket
//                kendiliginden yeni emir gondermez; bkz. ReconcileRunner.
class RestoreManager
{
public:
    static RestoreManager &GetInstance()
    {
        static RestoreManager instance;
        return instance;
    }

    RestoreManager(const RestoreManager &) = delete;
    RestoreManager &operator=(const RestoreManager &) = delete;

    // date bos ise CURRENT_DATE kullanilir (YYYY-MM-DD).
    // AccountManager::Init'ten SONRA, StartAllAccounts'tan ONCE ve order
    // book'lar (glimpse) hazir olduktan sonra cagrilmali.
    // Geri kurulan ticket sayisini doner.
    size_t Load(const std::string &date = "");

    // Main loop'tan saniyede bir cagrilir. Butun OUCH oturumlari login olup
    // replay sustuktan sonra bir kez calisir.
    void Sweep();

    bool HasRestoredTickets() const { return !restored_tickets_.empty(); }

private:
    RestoreManager() = default;

    std::vector<std::shared_ptr<BaseTicket>> restored_tickets_;
    bool swept_{false};

    // Replay'in bittigine karar vermek icin gereken sessizlik suresi.
    // SoupBinTCP akisin sonunu ayrica bildirmiyor.
    static constexpr std::chrono::milliseconds kReplayQuietPeriod{3000};

    bool ReplayDrained() const;
};
