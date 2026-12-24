#include "Account.hpp"
#include "OrderBookStore.hpp"
#include "spreads/ticket_store.hpp"
#include "sp_common.hpp"
#include <atomic>
#include <ctime>

namespace
{
// Bot emirlerinin elle düzeltilmesinde kullanılan emir no'ları: 0xA000-0xFFFF.
// 0x5000 altı botların kendi sayacı, 0x5000-0x9FFF OuchClient::GenerateRetryToken.
// Başlangıç günün saatinden alınır ki gün içi restart sonrası aynı token tekrar üretilmesin.
uint32_t NextManualBotOrderNo()
{
    constexpr uint32_t kBase = 0xA000, kRange = 0x10000 - kBase;
    static std::atomic<uint32_t> counter{static_cast<uint32_t>(std::time(nullptr) % 86400) / 4};
    return kBase + counter.fetch_add(1) % kRange;
}
} // namespace

void Account::ReplaceBISTOrder(std::string &order_token, uint32_t orderbook_id, std::string &side, int32_t price, int64_t qty, std::string &channel) const
{

    auto book = OrderBookStore::GetInstance().GetBookByID(orderbook_id);
    if (book)
    {
        uint32_t price_ = price;
        if (price_ == 0)
            price = side == "B" ? book->RawBid() : book->RawAsk();
        else if (price_ == -1)
            price = side == "B" ? book->RawAsk() : book->RawBid();
        auto token_info = OrderTokenManager::ParseToken(order_token);
        //   auto ticket = TicketStore::Instance().GetTicket(token_info.TicketID);
        //   if (ticket)
        std::string new_token;
        if (token_info.IsManual)
        {
            new_token = OrderTokenManager::GenerateToken(token_info.Market, token_info.TicketID, 0,
                                                          true, token_info.PairID);
        }
        else if (token_info.JobType != 'B')
        {
            // Bot emri: iş tipi (O, F, ...) korunmalı. 'B' token'ı verilirse gerçekleşme/iptal bota değil
            // TicketStore'a yönlenir; bot emri hâlâ bekliyor sanır, gerçekleşme gateway'e de gitmez.
            new_token = OrderTokenManager::GenerateBotToken(token_info.JobType, token_info.Market, token_info.TicketID,
                                                            NextManualBotOrderNo());
        }
        else
        {
            uint16_t new_order_cnt = token_info.OrderNo + 1;
            if (new_order_cnt < 9000)
                new_order_cnt += 9000;

            new_token = OrderTokenManager::GenerateToken(token_info.Market, token_info.TicketID, new_order_cnt);
        }

        auto *client = GetClientByChannel(channel);
        if (!client)
        {
            app_logger->warn("ReplaceBISTOrder: OUCH channel {} disabled for account {} (token {})",
                             channel, account_name_, order_token);
            return;
        }
        client->ReplaceOrder(order_token, new_token, price, qty);
    }
}

void Account::ManualCancelOrder(std::string &order_token, std::string &channel) const
{
    auto *client = GetClientByChannel(channel);
    if (!client)
    {
        app_logger->warn("ManualCancelOrder: OUCH channel {} disabled for account {} (token {})",
                         channel, account_name_, order_token);
        return;
    }
    client->CancelOrderByToken(order_token);
}

void Account::SendManualBISTOrder(
    const std::string &market,
    const std::string &order_token,
    uint32_t orderbook_id,
    const std::string &side,
    int32_t price,
    int64_t qty ) const
{
    auto book = OrderBookStore::GetInstance().GetBookByID(orderbook_id);
    if (book)
    {
        std::cout << "Sending Manual BIST Order: " << order_token << ", " << book->Sym << ", " << side << ", Price: " << price << ", Qty: " << qty << std::endl;
        auto *client = GetClientByChannel(market);
        if (!client)
        {
            app_logger->warn("SendManualBISTOrder: OUCH channel {} disabled for account {} (token {})",
                             market, account_name_, order_token);
            return;
        }

        uint32_t price_ = price;
        if (price_ == 0)
            price = side == "B" ? book->RawAsk() : book->RawBid();

        try
        {
            if (market == "S")
            {
                std::string algo_ref = side == "S" ? "V" : "SPD.MAN.";

                auto order = client->SendOrder(orderbook_id,
                                                  0, // ticket_id
                                                  qty,
                                                  price,
                                                  order_token,
                                                  side,
                                                  book->Sym,
                                                  algo_ref, // customer_info
                                                  0,        // time_in_force
                                                  book->PriceMultiplier(),
                                                  book->ContractSize);
                DSGateway::instance().send_object(order);
            }
            else
            {
                std::string algo_ref = "SPD.MAN.";

                auto order = client->SendOrder(orderbook_id,
                                                   0, // ticket_id
                                                   qty,
                                                   price,
                                                   order_token,
                                                   side,
                                                   book->Sym,
                                                   algo_ref, // customer_info
                                                   0,        // time_in_force
                                                   book->PriceMultiplier(),
                                                   book->ContractSize);
                DSGateway::instance().send_object(order);
            }
        }
        catch (const std::exception &e)
        {
            app_logger->error("SendManualBISTOrder failed: {}", e.what());
        }
    }
    else {
        app_logger->warn("Orderbook not found for OrderbookID: {}", orderbook_id);
    }
}

void Account::PTRM_Panic(const std::string &reason) const
{
    auto tickets = TicketStore::Instance().GetAllTickets();
    std::for_each(tickets.begin(), tickets.end(), [&](const auto &ticket)
                  {
            if (ticket->GetAccountID() == account_id_ && ticket->GetSide() == "Sell" && ticket->GetLeavesQty() > 0)
            {
                    auto runner = ticket->GetRunner();

                    if (runner)
                    {
                        runner->Cancel(reason);
                        DSGateway::instance().send_object(ticket);
                    }
            } });
}