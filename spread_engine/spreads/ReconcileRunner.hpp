#pragma once

#include <memory>
#include <string>
#include <atomic>
#include <mutex>

#include "spreads/BaseTicket.hpp"
#include "spreads/ITicketRunner.hpp"
#include "ouch_client/exch_order.hpp"
#include "ouch_client/exch_execution.hpp"

// Yeniden baslatma sonrasi DB'den geri kurulan ticket'lara takilan runner.
//
// Amaci tek sey: borsadan gelen gec mesajlarin (OUCH replay'i) ticket'a
// islenmesi ve gateway'e yansitilmasi. HICBIR KOSULDA yeni emir gondermez -
// ne hedge, ne re-quote, ne replace. Restart oncesindeki algoritma durumu
// (hangi bacak once gitti, hangi fiyat hedefleniyordu, exec_param'daki
// parametreler) bellekte kalmadigi icin kaldigi yerden devam etmek guvenli
// degil; bunun yerine gerceklesenler kayda gecirilir, acik kalan emirler
// iptal edilir ve ticket kapatilir. Bkz. RestoreManager.
class ReconcileRunner : public std::enable_shared_from_this<ITicketRunner>,
                        public ITicketRunner
{
private:
    long ticketID_{0};
    std::shared_ptr<BaseTicket> ticket_;
    std::atomic<bool> done_{false};
    mutable std::mutex locker_;

    // Ticket'i yeniden hesaplayip gateway'e (ve oradan DB'ye) gonderir.
    void PublishTicket();

public:
    explicit ReconcileRunner(std::shared_ptr<BaseTicket> ticket);

    long GetTicketID() const override { return ticketID_; }
    void SetTicketID(long ticketId) override { ticketID_ = ticketId; }
    std::shared_ptr<BaseTicket> GetTicket() const override { return ticket_; }
    void SetTicket(std::shared_ptr<BaseTicket> ticket) override { ticket_ = ticket; }
    bool IsDone() const override { return done_.load(); }
    void SetDone() override { done_.store(true); }

    // Acik emirleri borsada iptal eder ve ticket'i Canceled durumuna ceker.
    void Cancel(const std::string &reason = "") override;

    // Spread arama yok: bu runner emir uretmez.
    void DoSpread() override {}
    void Run(bool only_sizes_changed = false) override { (void)only_sizes_changed; }
    void NotifyOrderBookUpdate(uint64_t order_book_id, uint8_t change_type) override
    {
        (void)order_book_id;
        (void)change_type;
    }

    void HandleAccepted(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;
    void HandleCanceled(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;
    void HandleExecution(const OrderTokenInfo &tokinfo,
                         const std::shared_ptr<exch_order> &order,
                         const std::shared_ptr<exch_execution> &transaction) override;
    void HandleReplaced(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;
    void HandleReplaceRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;
    void HandleOrderRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order) override;

    // Ticket'a bagli, borsada hala acik gorunen emir var mi?
    bool HasWorkingOrders() const;
};
