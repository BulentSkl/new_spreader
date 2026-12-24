#include "spreads/FF_LM_Runner.hpp"
#include "spreads/BaseTicket.hpp"
#include "spreads/OrderTokenManager.hpp"
#include <sp_common.hpp>

FF_LM_Runner::FF_LM_Runner(std::shared_ptr<BaseTicket> ticket)
    : ticket_(ticket)
{
    if (ticket)
    {
        ticketID_ = ticket->GetTicketID();
        runnerSide_ = ticket->GetSide() == "Buy" ? RunnerSide::Buy : RunnerSide::Sell;
    }
}

void FF_LM_Runner::Run(bool only_sizes_changed)
{
    std::lock_guard<std::mutex> lock(locker_);
    if (!ticket_->IsReady())
        return;

    if (only_sizes_changed)
    {
        if (!done_.load())
            DoSpread_withsize();
    }

    if (isRunningNow_.load())
        return;

    isRunningNow_.store(true);

    try
    {
        if (!done_.load())
            DoSpread();
    }
    catch (...)
    {
        // Log exception
    }

    isRunningNow_.store(false);
}

void FF_LM_Runner::Cancel(const std::string &reason)
{
    SetDone();
    if (!ticket_)
    {
        std::cout << "LM_Runner::Cancel: ticket expired!" << std::endl;
        return;
    }

    auto workings = ticket_->GetWorkingFutures();
    for (auto &far_order : workings)
    {
        if (far_order->OrderState == ON_BOOK)
        {
            GetAccount()->GetVIOPClient()->CancelOrderByToken(far_order->OrigOrderToken);
        }
    }

    auto near_workings = ticket_->GetWorkingSpots();
    for (auto &near_order : near_workings)
    {
        if (near_order->OrderState == ON_BOOK)
        {
            GetAccount()->GetVIOPClient()->CancelOrderByToken(near_order->OrigOrderToken);
        }
    }

    if (!reason.empty())
    {
        ticket_->SetReason(reason);
    }

    ticket_->SetLeavesQty(0);
    ticket_->SetStatus("Canceled");
}

void FF_LM_Runner::DoSpread_withsize()
{
    if (state_ == LMStates::Done)
        return;

    auto nearOrderBook = ticket_->GetSpotBook();
    auto farOrderBook = ticket_->GetFutureBook();

    if (state_ == LMStates::WaitingFutLimitExecution)
    {
        TryReplaceOrder(ticket_, nearOrderBook, farOrderBook);
    }
}

/*std::ostream& operator<<(std::ostream& os, LMStates state) {
    switch (state) {
        case LMStates::New: return os << "New";
        case LMStates::WaitingSpread: return os << "WaitingSpread";
        case LMStates::WaitingFutLimitAccept: return os << "WaitingFutLimitAccept";
        case LMStates::SendingFutLimit: return os << "SendingFutLimit";
        case LMStates::WaitingFutLimitExecution: return os << "WaitingFutLimitExecution";
        case LMStates::WaitingSpotExecution: return os << "WaitingSpotExecution";
        case LMStates::WaitingReplaceResponse: return os << "WaitingReplaceResponse";
        case LMStates::Done: return os << "Done";
        default: return os << "Unknown";
    }
}*/

void FF_LM_Runner::DoSpread()
{
    if (state_ == LMStates::Done)
        return;
    // Get market data - Note: For sell, we use bid for future and ask for spot
    auto farOrderBook = ticket_->GetFutureBook();
    if (!farOrderBook || !farOrderBook->Ready)
    {
        std::cout << "FF_LM_Runner::DoSpread: Far order book not ready!" << std::endl;
        return;
    }

    auto nearOrderBook = ticket_->GetSpotBook();
    if (!nearOrderBook || !nearOrderBook->Ready)
    {
        std::cout << "FF_LM_Runner::DoSpread: Near order book not ready!" << std::endl;
        return;
    }

    double far_ask = farOrderBook->Ask();
    double near_ask = nearOrderBook->Ask();
    double far_bid = farOrderBook->Bid();
    double near_bid = nearOrderBook->Bid();

    if (state_ == LMStates::WaitingSpread)
    {
        if (runnerSide_ == RunnerSide::Sell)
        {
            double curr_lm_spread = (far_ask - near_ask) * 100.0;
            if (!ticket_->GetStatus().empty() &&
                ticket_->GetFutLimitOrder() == nullptr &&
                curr_lm_spread >= ticket_->GetSpread())
            { // >= for sell vs <= for buy
                state_ = LMStates::WaitingFutLimitAccept;
                SendFarLimit(ticket_, nearOrderBook, farOrderBook);
            }
        }
        else if (runnerSide_ == RunnerSide::Buy)
        {
            double curr_lm_spread = (far_bid - near_bid) * 100.0;
            if (!ticket_->GetStatus().empty() &&
                ticket_->GetFutLimitOrder() == nullptr &&
                curr_lm_spread <= ticket_->GetSpread())
            { // >= for sell vs <= for buy
                state_ = LMStates::WaitingFutLimitAccept;
                SendFarLimit(ticket_, nearOrderBook, farOrderBook);
            }
        }
    }
    else if (state_ == LMStates::WaitingFutLimitExecution)
    {
        TryReplaceOrder(ticket_, nearOrderBook, farOrderBook);
    }
}

void FF_LM_Runner::TryReplaceOrder(std::shared_ptr<BaseTicket> ticket,
                                   OrderBook *nearOrderBook,
                                   OrderBook *farOrderBook)
{
    if (replace_reject_count >= 3)
    {
        Cancel();
        DSGateway::instance().send_object(ticket_);
        std::cout << "reject count > 3.. cancelling \n";
        return;
    }
    auto far_limit_ord = ticket->GetFutLimitOrder();
    if (far_limit_ord != nullptr && far_limit_ord->LeavesQty > 0 && far_limit_ord->OrderState == ON_BOOK)
    {
        if (ticket->GetStatus() != "Pending Replace")
        {
            double far_bid = farOrderBook->Bid();
            double far_ask = farOrderBook->Ask();
            double near_bid = nearOrderBook->Bid();
            double near_ask = nearOrderBook->Ask();

            auto ord_price = static_cast<double>(far_limit_ord->Price / farOrderBook->PriceMultiplier());

            if (runnerSide_ == RunnerSide::Sell)
            {
                double mm_spd = ((far_bid - near_ask) * 100);

                if (mm_spd > ticket->GetSpread() && ord_price != far_ask)
                {
                    far_token_count++;
                    if (far_token_count > 9998)
                    {
                        Cancel("Far token count exceeded 9998");
                        DSGateway::instance().send_object(ticket_);
                        return;
                    }
                    ticket->SaveStatus();
                    ticket->SetStatus("Pending Replace");

                    std::string new_token = OrderTokenManager::GenerateToken('F', ticket->GetTicketID(), far_token_count);
                    int new_int_prc = farOrderBook->RawAsk();
                    GetAccount()->GetVIOPClient()->ReplaceOrder(
                        far_limit_ord->OrderToken,
                        new_token,
                        new_int_prc,
                        far_limit_ord->Quantity);
                }
                else
                {
                    if ((far_limit_ord->Price == farOrderBook->RawAsk()) &&
                        (far_limit_ord->LeavesQty > nearOrderBook->AskSize))
                    {
                        near_ask = nearOrderBook->RawAskAt(1).value() / nearOrderBook->PriceMultiplier();
                        std::cout << "Far ask changed to up\n";
                    }

                    double new_price = farOrderBook->AdjustPriceToNearestTick(near_ask + (ticket->GetSpread() / 100.0));
                    if (new_price < far_ask)
                        new_price = far_ask;
                    int new_int_prc = farOrderBook->ToInt(new_price);

                    if (far_limit_ord->Price != new_int_prc)
                    {
                        far_token_count++;
                        if (far_token_count > 9998)
                        {
                            Cancel("Far token count exceeded 9998");
                            DSGateway::instance().send_object(ticket_);
                            return;
                        }
                        ticket->SaveStatus();
                        ticket->SetStatus("Pending Replace");

                        std::string new_token = OrderTokenManager::GenerateToken('F', ticket->GetTicketID(), far_token_count);
                        GetAccount()->GetVIOPClient()->ReplaceOrder(
                            far_limit_ord->OrderToken,
                            new_token,
                            new_int_prc,
                            far_limit_ord->Quantity);
                    }
                }
            }
            else if (runnerSide_ == RunnerSide::Buy)
            {
                double mm_spd = ((far_ask - near_bid) * 100);
                if (mm_spd <= ticket->GetSpread() && ord_price != far_ask)
                {
                    far_token_count++;
                    if (far_token_count > 9998)
                    {
                        Cancel("Far token count exceeded 9998");
                        DSGateway::instance().send_object(ticket_);
                        return;
                    }
                    ticket->SaveStatus();
                    ticket->SetStatus("Pending Replace");
                    std::string new_token = OrderTokenManager::GenerateToken('F', ticket->GetTicketID(), far_token_count);
                    int new_int_prc = farOrderBook->RawAsk();
                    GetAccount()->GetVIOPClient()->ReplaceOrder(
                        far_limit_ord->OrderToken,
                        new_token,
                        new_int_prc,
                        far_limit_ord->Quantity);
                }
                else
                {
                    if ((far_limit_ord->Price == farOrderBook->RawBid()) &&
                        ((far_limit_ord->LeavesQty) > nearOrderBook->BidSize))
                    {
                        near_bid = nearOrderBook->RawBidAt(1).value() / nearOrderBook->PriceMultiplier();
                        std::cout << "Spot bid changed to down\n";
                    }

                    double new_price = farOrderBook->AdjustPriceToNearestTick(near_bid + (ticket->GetSpread() / 100.0));
                    if (new_price > far_bid)
                        new_price = far_bid;
                    int new_int_prc = farOrderBook->ToInt(new_price);

                    if (far_limit_ord->Price != new_int_prc)
                    {
                        far_token_count++;
                        if (far_token_count > 9998)
                        {
                            Cancel("Far token count exceeded 9998");
                            DSGateway::instance().send_object(ticket_);
                            return;
                        }
                        ticket->SaveStatus();
                        ticket->SetStatus("Pending Replace");

                        std::string new_token = OrderTokenManager::GenerateToken('F', ticket->GetTicketID(), far_token_count);
                        GetAccount()->GetVIOPClient()->ReplaceOrder(
                            far_limit_ord->OrderToken,
                            new_token,
                            new_int_prc,
                            far_limit_ord->Quantity);
                    }
                }
            }
        }
    }
}

void FF_LM_Runner::SendFarLimit(std::shared_ptr<BaseTicket> ticket,
                                OrderBook *nearOrderBook,
                                OrderBook *farOrderBook)
{
    std::string algo_ref = "SPD." + std::to_string(ticket->GetTicketID());

    std::string viop_token = OrderTokenManager::GenerateToken('F', ticket->GetTicketID(), ++far_token_count);

    int64_t futQty = ticket->GetLeavesQty();
    if (ticket->GetMaxFutBuyQty() > 0 && runnerSide_ == RunnerSide::Buy)
    {
        if (ticket->GetMaxFutBuyQty() < futQty)
            futQty = ticket->GetMaxFutBuyQty();
    }
    else if (ticket->GetMaxFutSellQty() > 0 && runnerSide_ == RunnerSide::Sell)
    {
        if (ticket->GetMaxFutSellQty() < futQty)
            futQty = ticket->GetMaxFutSellQty();
    }

    uint32_t futPrice = 0;
    if (runnerSide_ == RunnerSide::Sell)
        futPrice = farOrderBook->RawAskAt(0).value();
    else
        futPrice = farOrderBook->RawBidAt(0).value();

    auto order = GetAccount()->GetVIOPClient()->SendOrder(
        farOrderBook->OrderBookID,
        ticket->GetTicketID(),
        futQty,
        futPrice,
        viop_token,
        runnerSide_ == RunnerSide::Sell ? "S" : "B",
        farOrderBook->Sym,
        algo_ref,
        0, // time in force
        farOrderBook->PriceMultiplier(),
        farOrderBook->ContractSize);
    total_sent_qty += futQty;
    ticket->SetFutLimitOrder(order);
    ticket->AddOrUpdateOrder(true, order);
    ticket->SetAwaitingFutureLimitToken(viop_token);
    state_ = LMStates::WaitingFutLimitAccept;
}

void FF_LM_Runner::HandleFarAccepted(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{

    if (order->OrderToken == ticket_->GetAwaitingFutureLimitToken())
    {
        state_ = LMStates::WaitingFutLimitExecution;
    }

    // Log: FutureAccepted..
}

void FF_LM_Runner::HandleNearAccepted(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
}

void FF_LM_Runner::HandleAccepted(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    // std::cout << "LM_Runner_v2::HandleAccepted: " << order->OrderID << ", Status: " << order->LeavesQty << std::endl;
    if (tokinfo.Market == 'F') // Far
    {
        HandleFarAccepted(tokinfo, order);
    }
    else if (tokinfo.Market == 'N') // near
    {
    }
    DSGateway::instance().send_object(order);
}

void FF_LM_Runner::HandleFarExecution(const OrderTokenInfo &tokinfo, const std::shared_ptr<exch_order> &order, const std::shared_ptr<exch_execution> &transaction)
{
    if (transaction->OrderToken != ticket_->GetFutLimitOrder()->OrderToken)
        return;

    if (!ticket_->AddMatchID(transaction->MatchID))
    {
        return; // this transaction is already added
    }

    auto nearOrderBook = ticket_->GetSpotBook();
    auto farOrderBook = ticket_->GetFutureBook();

    uint32_t ord_price = 0;
    int64_t price0 = 0, price1 = 0;

    if (runnerSide_ == RunnerSide::Buy)
    {
        price0 = nearOrderBook->RawBidAt(0).value_or(0);
        price1 = nearOrderBook->RawBidAt(1).value_or(0);
    }
    else if (runnerSide_ == RunnerSide::Sell)
    {
        price0 = nearOrderBook->RawAskAt(0).value_or(0);
        price1 = nearOrderBook->RawAskAt(1).value_or(0);
    }

    // if (ticket_->GetPOR() == 0 && price1 > 0)
    ord_price = price1;
    // else
    //    ord_price = price0;

    if (ord_price == 0)
    {
        std::cout << "LM_Runner::HandleFutureExecution: Order price is zero, cannot proceed." << std::endl;
        return;
    }

    std::string near_token = OrderTokenManager::GenerateToken('N', ticket_->GetTicketID(), ++near_ord_count);
    std::string algo_ref = "SPD." + std::to_string(ticket_->GetTicketID());

    auto spot_order = GetAccount()->GetVIOPClient()->SendOrder(
        nearOrderBook->OrderBookID,
        ticket_->GetTicketID(),
        transaction->Quantity,
        ord_price,
        near_token,
        runnerSide_ == RunnerSide::Sell ? "B" : "S",
        nearOrderBook->Sym,
        algo_ref,
        0, // time in force
        nearOrderBook->PriceMultiplier(),
        nearOrderBook->ContractSize);

    ticket_->AddOrUpdateOrder(false, spot_order);
}

void FF_LM_Runner::HandleNearExecution(const OrderTokenInfo &tokinfo, const std::shared_ptr<exch_order> &order, const std::shared_ptr<exch_execution> &transaction)
{
    // Iptal edilmis ticket yakin vade dolumuyla yeniden baslamasin (yeni uzak vade emri gonderirdi)
    if (done_.load())
        return;

    if (total_sent_qty < ticket_->GetQuantity())
    {
        if (!ticket_->HasWorkingSpots() && !ticket_->HasWorkingFutures())
        {
            ticket_->SetFutLimitOrder(nullptr);
            ticket_->SetAwaitingFutureLimitToken("");
            ticket_->SetStatus("Part.Fill");
            state_ = LMStates::WaitingSpread;
            DoSpread();
            //   std::cout << "LM_Runner_v2::HandleSpotExecution: No working orders, resetting state to WaitingSpread." << std::endl;
        }
    }
    else
    {
        // std::cout << "LM_Runner_v2::HandleSpotExecution: Total sent quantity exceeded." << std::endl;
    }
}
void FF_LM_Runner::HandleExecution(const OrderTokenInfo &tokinfo, const std::shared_ptr<exch_order> &order, const std::shared_ptr<exch_execution> &transaction)
{
    if (tokinfo.Market == 'F') // uzak vade
    {
        HandleFarExecution(tokinfo, order, transaction);
        if (ticket_)
            ticket_->CalcStatus();
    }
    else if (tokinfo.Market == 'N') // yakinvade
    {
        if (ticket_)
            ticket_->CalcStatus();
        HandleNearExecution(tokinfo, order, transaction);
    }
    DSGateway::instance().send_object(order);
    DSGateway::instance().send_object(transaction);
    if (ticket_)
    { 
        DSGateway::instance().send_object(ticket_);
    }
}

void FF_LM_Runner::HandleReplaced(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    if (tokinfo.Market == 'F')
    {
        if (auto ticket = ticket_)
        {
            if (order->OrigOrderToken == ticket->GetAwaitingFutureLimitToken())
            {
                state_ = LMStates::WaitingFutLimitExecution;
                ticket->RestoreStatus();
                DSGateway::instance().send_object(ticket);
            }
        }
    }

    DSGateway::instance().send_object(order);
}

void FF_LM_Runner::HandleReplaceRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
}

void FF_LM_Runner::HandleOrderRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    // Uzak vade limit emri reddedildi: kabul hiç gelmeyecek, ticket'ı Rejected olarak kapat
    auto ticket = ticket_;
    if (ticket && order &&
        (order->OrderToken == ticket->GetAwaitingFutureLimitToken() ||
         order->OrigOrderToken == ticket->GetAwaitingFutureLimitToken()))
    {
        ticket->SetFutLimitOrder(nullptr);
        ticket->SetAwaitingFutureLimitToken("");
        ticket->SetLeavesQty(0);
        ticket->SetStatus("Rejected");
        ticket->SetReason("Uzak vade emri reddedildi (kod " + std::to_string(order->CancelReason) + ")");
        SetDone();
        DSGateway::instance().send_object(ticket);
    }

    if (tokinfo.Market == 'F')
    {
    }
    else if (tokinfo.Market == 'N') // Spot
    {
        // HandleSpotExecution(execution);
    }
}

void FF_LM_Runner::HandleCanceled(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    if (tokinfo.Market == 'F')
    {
        auto ticket = ticket_;
        if (ticket)
        {
            // Emir ticket'tan degil dogrudan iptal edildi (BIST Emirleri paneli ya da borsa)
            ticket->SetLeavesQty(0);
            ticket->SetStatus("Canceled");
            if (ticket->GetReason().empty())
                ticket->SetReason("Uzak vade emri iptal edildi (kod " + std::to_string(order->CancelReason) + ")");
            SetDone();
            DSGateway::instance().send_object(ticket);
        }
    }
    else if (tokinfo.Market == 'N') // yakin
    {
        // HandleSpotOrderCanceled(ord);
    }
    DSGateway::instance().send_object(order);
}

void FF_LM_Runner::NotifyOrderBookUpdate(uint64_t order_book_id, uint8_t update_type)
{
    Run(update_type == 1);
}

void FF_LM_Runner::SetDone()
{
    auto self = shared_from_this();

    if (done_.load())
        return;

    state_ = LMStates::Done;
    done_.store(true);
    ticket_->GetSpotBook()->Unsubscribe(static_cast<std::shared_ptr<IOrderBookObserver>>(self));
    ticket_->GetFutureBook()->Unsubscribe(static_cast<std::shared_ptr<IOrderBookObserver>>(self));
}