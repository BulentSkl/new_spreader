#include "RestoreManager.hpp"

#include <cmath>
#include <unordered_map>

#include "postgredb.hpp"
#include "PairStore.hpp"
#include "OrderBookStore.hpp"
#include "AccountManager.hpp"
#include "DSGateway.hpp"
#include "sp_common.hpp"
#include "spreads/BaseTicket.hpp"
#include "spreads/ticket_store.hpp"
#include "spreads/ReconcileRunner.hpp"
#include "ouch_client/exch_order.hpp"

namespace
{
// DB'de fiyatlar gercek fiyat olarak (45.66) duruyor, motor icinde ise
// borsanin ham tamsayi fiyati kullaniliyor. Geri donusum kitabin
// PriceMultiplier'i uzerinden.
int64_t ToRawPrice(double price, double multiplier)
{
    return static_cast<int64_t>(std::llround(price * multiplier));
}
} // namespace

size_t RestoreManager::Load(const std::string &date)
{
    auto &db = PostgreDB::getInstance();

    auto ticket_rows = db.getOpenTickets(date);
    if (ticket_rows.empty())
    {
        app_logger->info("RestoreManager: no open tickets to restore");
        return 0;
    }

    std::vector<int64_t> ticket_ids;
    ticket_ids.reserve(ticket_rows.size());
    for (const auto &t : ticket_rows)
        ticket_ids.push_back(t.ticketid);

    const auto order_rows = db.getOrdersByTickets(ticket_ids);
    const auto exec_rows = db.getExecutionsByTickets(ticket_ids);

    app_logger->info("RestoreManager: restoring {} ticket(s), {} order(s), {} execution(s)",
                     ticket_rows.size(), order_rows.size(), exec_rows.size());

    // --- 1) ticket'lar ------------------------------------------------------
    std::unordered_map<int64_t, std::shared_ptr<BaseTicket>> tickets_by_id;

    for (const auto &row : ticket_rows)
    {
        auto pairDef = PairStore::GetInstance().GetPairByID(row.pairid);
        if (!pairDef)
        {
            app_logger->error("RestoreManager: pair {} not found, skipping ticket {}",
                              row.pairid, row.ticketid);
            continue;
        }

        auto account = AccountManager::GetInstance().GetAccountById(row.accountid);
        if (!account)
        {
            app_logger->error("RestoreManager: account {} not found, skipping ticket {}",
                              row.accountid, row.ticketid);
            continue;
        }

        auto ticket = std::make_shared<BaseTicket>();
        ticket->SetTicketID(row.ticketid);
        ticket->SetAccountID(row.accountid);
        ticket->SetPairID(row.pairid);
        ticket->SetTicker(row.ticker);
        ticket->SetSide(row.side);
        ticket->SetQuantity(row.quantity);
        ticket->SetCumQty(row.cumqty);
        ticket->SetLeavesQty(row.leavesqty);
        ticket->SetSpread(row.spread);
        ticket->SetAvgSpread(row.avgspread);
        ticket->SetOwner(row.owner);
        ticket->SetStatus(row.status);
        ticket->SetReason(row.reason);
        ticket->SetTimeStamp(std::chrono::system_clock::now());

        try
        {
            ticket->SetExecType(ToExecutionType(static_cast<int8_t>(row.exectype)));
        }
        catch (const std::exception &e)
        {
            app_logger->error("RestoreManager: bad exectype {} on ticket {}: {}",
                              row.exectype, row.ticketid, e.what());
            continue;
        }

        // exec_param tabloda tutulmuyor; mutabakat modunda runner emir
        // uretmedigi icin (mmtif/por/amo/ss/cs) varsayilanlariyla kalmasi
        // davranisi degistirmiyor.
        if (!ticket->AttachBooks())
        {
            app_logger->error("RestoreManager: books not ready, skipping ticket {}", row.ticketid);
            continue;
        }

        auto runner = std::make_shared<ReconcileRunner>(ticket);
        runner->SetAccount(account);
        ticket->SetRunner(runner);

        // Piyasa verisiyle tetiklenmemesi icin abone edilmiyor ve Run()
        // cagrilmiyor. Ticket yalnizca gelen borsa mesajlarini isliyor.
        ticket->SetReady(false);

        TicketStore::Instance().AddTicket(ticket);
        tickets_by_id[row.ticketid] = ticket;
        restored_tickets_.push_back(ticket);
    }

    // --- 2) emirler ---------------------------------------------------------
    // Token -> emir. Gerceklesmeler emrin o anki token'i ile kaydedildigi
    // icin hem guncel hem de orijinal token uzerinden aranabiliyor
    // (replace edilmis emirler).
    std::unordered_map<std::string, std::shared_ptr<exch_order>> orders_by_token;
    size_t restored_orders = 0;
    size_t working_orders = 0;

    for (const auto &row : order_rows)
    {
        auto ticket_it = tickets_by_id.find(row.ticketid);
        if (ticket_it == tickets_by_id.end())
            continue; // ticket restore edilmedi (ornegin pair/hesap bulunamadi)

        auto &ticket = ticket_it->second;

        auto book = OrderBookStore::GetInstance().GetBookByID(static_cast<uint32_t>(row.orderbookid));
        if (!book)
        {
            app_logger->error("RestoreManager: order book {} not found for order {}",
                              row.orderbookid, row.ordertoken);
            continue;
        }

        auto order = std::make_shared<exch_order>();
        order->OrderBookID = static_cast<uint32_t>(row.orderbookid);
        order->Symbol = row.symbol.empty() ? book->Sym : row.symbol;
        order->OrderToken = row.ordertoken;
        order->OrigOrderToken = row.origordertoken;
        order->TicketID = row.ticketid;
        order->AccountID = row.accountid;
        order->PairID = ticket->GetPairID();
        order->AlgoRef = row.algoref;
        order->Side = row.side;
        order->ClientAccount = row.clientaccount;
        order->Channel = row.channel;
        order->OrderID = row.orderid;
        order->Quantity = row.quantity;
        // LeavesQty borsanin sonuncu bildirdigi degerdir ve replay sirasinda
        // AddExecution tarafindan buradan asagi dusurulecek; turetilmiyor.
        order->LeavesQty = row.leavesqty;
        // CumQty/TotalAmount asagida gerceklesmelerden kuruluyor.
        order->CumQty = 0;
        order->TotalAmount = 0;
        order->Price = static_cast<uint32_t>(ToRawPrice(row.price, book->PriceMultiplier()));
        order->TimeInForce = row.timeinforce;
        order->OrderState = row.orderstate;
        order->OrderStatus = row.orderstatus;
        order->Description = row.description;
        order->CancelReason = static_cast<int>(row.cancelreason);
        order->ContractSize = book->ContractSize;
        order->PriceMultiplier = static_cast<int32_t>(book->PriceMultiplier());

        auto pairDef = PairStore::GetInstance().GetPairByID(ticket->GetPairID());
        const bool isFuture = pairDef && row.orderbookid == pairDef->FutureOBookID;

        ticket->AddOrUpdateOrder(isFuture, order);
        orders_by_token[order->OrderToken] = order;
        if (!order->OrigOrderToken.empty())
            orders_by_token.emplace(order->OrigOrderToken, order);

        // Borsa mesajlarinin token'dan bulunabilmesi icin OUCH client'a da koy.
        auto account = AccountManager::GetInstance().GetAccountById(row.accountid);
        if (account)
        {
            auto *client = order->Channel == "S" ? account->GetPAYClient()
                                                 : account->GetVIOPClient();
            if (client)
                client->RestoreOrder(order);
            else
                app_logger->warn("RestoreManager: no OUCH client for channel {} (order {})",
                                 order->Channel, order->OrderToken);
        }

        ++restored_orders;
        if (order->LeavesQty > 0)
            ++working_orders;
    }

    // --- 3) gerceklesmeler --------------------------------------------------
    size_t restored_execs = 0;
    for (const auto &row : exec_rows)
    {
        auto order_it = orders_by_token.find(row.ordertoken);
        if (order_it == orders_by_token.end())
            continue;

        auto &order = order_it->second;
        auto book = OrderBookStore::GetInstance().GetBookByID(order->OrderBookID);
        const double multiplier = book ? book->PriceMultiplier() : 1.0;

        order->RestoreExecution(row.matchid, row.qty, ToRawPrice(row.price, multiplier));

        auto ticket_it = tickets_by_id.find(row.ticketid);
        if (ticket_it != tickets_by_id.end())
            ticket_it->second->AddMatchID(row.matchid);

        ++restored_execs;
    }

    // Tutarlilik kontrolu: emrin gerceklesme toplami ile bist_orders'daki
    // kalan miktar ortusmeli. Ortusmuyorsa gateway yazimi geride kalmis
    // demektir - LeavesQty'ye guveniyoruz ama iz birakiyoruz.
    for (const auto &[token, order] : orders_by_token)
    {
        if (token != order->OrderToken)
            continue; // ayni emri orig token uzerinden ikinci kez sayma
        const int64_t expected_cum = order->Quantity - order->LeavesQty;
        if (expected_cum != order->CumQty)
        {
            app_logger->warn("RestoreManager: order {} cumqty mismatch - orders table says {}, executions sum to {}",
                             token, expected_cum, order->CumQty);
        }
    }

    for (auto &ticket : restored_tickets_)
        DSGateway::instance().send_object(ticket);

    app_logger->info("RestoreManager: restored {} ticket(s), {} order(s) ({} still working), {} execution(s)",
                     restored_tickets_.size(), restored_orders, working_orders, restored_execs);

    return restored_tickets_.size();
}

bool RestoreManager::ReplayDrained() const
{
    auto accounts = AccountManager::GetInstance().GetAllAccounts();
    for (const auto &acc : accounts)
    {
        if (!acc->IsEnabled())
            continue;

        for (auto *client : {acc->GetPAYClient(), acc->GetVIOPClient()})
        {
            if (!client)
                continue;
            if (!client->LoginAccepted())
                return false;
            if (client->SinceLastSequencedMessage() < kReplayQuietPeriod)
                return false;
        }
    }
    return true;
}

void RestoreManager::Sweep()
{
    if (swept_ || restored_tickets_.empty())
        return;

    if (!ReplayDrained())
        return;

    swept_ = true;

    app_logger->info("RestoreManager: replay drained, closing {} restored ticket(s)",
                     restored_tickets_.size());

    for (auto &ticket : restored_tickets_)
    {
        auto runner = ticket->GetRunner();
        if (!runner)
            continue;

        // Gerceklesmeler zaten islendi; kalan miktar icin yeni emir
        // gonderilmiyor, acik emirler iptal edilip ticket kapatiliyor.
        runner->Cancel("Canceled after restart");
    }
}
