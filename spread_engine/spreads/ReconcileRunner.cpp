#include "spreads/ReconcileRunner.hpp"
#include "sp_common.hpp"

ReconcileRunner::ReconcileRunner(std::shared_ptr<BaseTicket> ticket)
    : ticket_(std::move(ticket))
{
    if (ticket_)
        ticketID_ = ticket_->GetTicketID();
}

void ReconcileRunner::PublishTicket()
{
    if (!ticket_)
        return;

    ticket_->CalcStatus();
    DSGateway::instance().send_object(ticket_);
}

bool ReconcileRunner::HasWorkingOrders() const
{
    if (!ticket_)
        return false;
    return ticket_->HasWorkingFutures() || ticket_->HasWorkingSpots();
}

void ReconcileRunner::Cancel(const std::string &reason)
{
    if (!ticket_)
        return;

    std::lock_guard<std::mutex> lk(locker_);

    auto account = GetAccount();
    if (account)
    {
        // Borsada hala acik gorunen her emir icin iptal gonder. Gelen
        // Canceled mesajlari HandleCanceled'a dusup LeavesQty'yi sifirlayacak.
        auto cancel_all = [&](const std::vector<std::shared_ptr<exch_order>> &orders)
        {
            for (const auto &order : orders)
            {
                if (!order || order->LeavesQty <= 0)
                    continue;

                auto *client = order->Channel == "S" ? account->GetPAYClient()
                                                     : account->GetVIOPClient();
                if (!client)
                {
                    app_logger->warn("ReconcileRunner: no OUCH client for channel {} (ticket {}, token {})",
                                     order->Channel, ticketID_, order->OrderToken);
                    continue;
                }
                app_logger->info("ReconcileRunner: canceling restored order {} (ticket {})",
                                 order->OrderToken, ticketID_);
                client->CancelOrderByToken(order->OrderToken);
            }
        };

        cancel_all(ticket_->GetWorkingFutures());
        cancel_all(ticket_->GetWorkingSpots());
    }
    else
    {
        app_logger->error("ReconcileRunner: account {} not found, cannot cancel ticket {}",
                          ticket_->GetAccountID(), ticketID_);
    }

    SetDone();
    if (!reason.empty())
        ticket_->SetReason(reason);

    ticket_->SetLeavesQty(0);
    ticket_->SetStatus("Canceled");
    DSGateway::instance().send_object(ticket_);
}

void ReconcileRunner::HandleAccepted(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    (void)tokinfo;
    (void)order;
    // Restart oncesinde gonderilmis bir emrin kabulu gec geldi. Emrin kendisi
    // OuchClient tarafinda zaten guncellendi ve gateway'e yollandi; burada
    // yapilacak ek bir sey yok - yeni emir uretilmiyor.
    PublishTicket();
}

void ReconcileRunner::HandleExecution(const OrderTokenInfo &tokinfo,
                                      const std::shared_ptr<exch_order> &order,
                                      const std::shared_ptr<exch_execution> &transaction)
{
    (void)tokinfo;
    (void)order;

    if (!ticket_ || !transaction)
        return;

    // Ayni MatchID hem DB'den geri yuklenmis hem de replay'de tekrar gelmis
    // olabilir; ticket toplamlarina iki kez girmesin.
    if (!ticket_->AddMatchID(transaction->MatchID))
        return;

    app_logger->info("ReconcileRunner: execution applied after restart - ticket {}, token {}, qty {}, price {}",
                     ticketID_, transaction->OrderToken, transaction->Quantity, transaction->Price);

    // Karsi bacak GONDERILMIYOR. Gerceklesme kayda geciyor, ticket kalan
    // miktariyla birlikte Cancel() tarafindan kapatilacak.
    PublishTicket();
}

void ReconcileRunner::HandleCanceled(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    (void)tokinfo;
    (void)order;
    PublishTicket();
}

void ReconcileRunner::HandleReplaced(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    (void)tokinfo;
    (void)order;
    PublishTicket();
}

void ReconcileRunner::HandleReplaceRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    (void)tokinfo;
    if (order)
        app_logger->warn("ReconcileRunner: replace rejected for restored order {} (ticket {})",
                         order->OrderToken, ticketID_);
}

void ReconcileRunner::HandleOrderRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    (void)tokinfo;
    if (order)
    {
        order->LeavesQty = 0;
        app_logger->warn("ReconcileRunner: order rejected for restored order {} (ticket {})",
                         order->OrderToken, ticketID_);
    }
    PublishTicket();
}
