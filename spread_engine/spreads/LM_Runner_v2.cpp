#include "spreads/LM_Runner_v2.hpp"
#include "spreads/BaseTicket.hpp"
#include "spreads/OrderTokenManager.hpp"
#include <sp_common.hpp>
#include <stop_watch.hpp>

LM_Runner_v2::LM_Runner_v2(std::shared_ptr<BaseTicket> ticket)
    : ticket_(ticket)
{
    if (ticket)
    {
        ticketID_ = ticket->GetTicketID();
        runnerSide_ = ticket->GetSide() == "Buy" ? RunnerSide::Buy : RunnerSide::Sell;
    }
}

void LM_Runner_v2::Run(bool only_sizes_changed)
{
    std::lock_guard<std::mutex> lock(locker_);
    if (!ticket_->IsReady())
        return;
    if (only_sizes_changed)
    {
        if (!done_.load())
        {
            try
            {
                DoSpread_withsize();
            }
            catch (...)
            {
                // Log exception
            }
        }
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

void LM_Runner_v2::Cancel(const std::string &reason)
{
    SetDone();
    if (!ticket_)
    {
        std::cout << "LM_Runner::Cancel: ticket expired!" << std::endl;
        return;
    }

    auto workings = ticket_->GetWorkingFutures();
    for (auto &fut_order : workings)
    {
        if (fut_order->OrderState == ON_BOOK)
        {
            GetAccount()->GetVIOPClient()->CancelOrderByToken(fut_order->OrigOrderToken);
        }
    }

    auto spot_workings = ticket_->GetWorkingSpots();
    for (auto &spot_order : spot_workings)
    {
        if (spot_order->OrderState == ON_BOOK)
        {
            GetAccount()->GetPAYClient()->CancelOrderByToken(spot_order->OrigOrderToken);
        }
    }
    if (!reason.empty())
    {
        ticket_->SetReason(reason);
    }
    ticket_->SetLeavesQty(0);
    ticket_->SetStatus("Canceled");
    DSGateway::instance().send_object(ticket_);
}

void LM_Runner_v2::DoSpread_withsize()
{
    if (state_ == LMStates::Done)
        return;

    auto spotOrderBook = ticket_->GetSpotBook();
    auto futOrderBook = ticket_->GetFutureBook();

    if (state_ == LMStates::WaitingFutLimitExecution)
    {
        TryReplaceOrder(ticket_, spotOrderBook, futOrderBook);
    }
}

void LM_Runner_v2::DoSpread()
{
    if (state_ == LMStates::Done)
        return;

    auto futOrderBook = ticket_->GetFutureBook();
    if (!futOrderBook || !futOrderBook->Ready)
    {
        std::cout << "LM_Runner::DoSpread: Future order book not ready!" << std::endl;
        return;
    }

    auto spotOrderBook = ticket_->GetSpotBook();
    if (!spotOrderBook || !spotOrderBook->Ready)
    {
        std::cout << "LM_Runner::DoSpread: Spot order book not ready!" << std::endl;
        return;
    }

    double viop_ask = futOrderBook->Ask();
    double spot_ask = spotOrderBook->Ask();
    double viop_bid = futOrderBook->Bid();
    double spot_bid = spotOrderBook->Bid();

    if (state_ == LMStates::WaitingSpread)
    {
        if (runnerSide_ == RunnerSide::Sell)
        {
            double curr_lm_spread = (viop_ask - spot_ask) * 100.0;
            bool spreadOK = curr_lm_spread >= ticket_->GetSpread();

            if (!ticket_->GetStatus().empty() &&
                ticket_->GetFutLimitOrder() == nullptr && spreadOK)
            {
                state_ = LMStates::WaitingFutLimitAccept;
                SendFutLimit(ticket_, spotOrderBook, futOrderBook);
            }
        }
        else if (runnerSide_ == RunnerSide::Buy)
        {
            double curr_lm_spread = (viop_bid - spot_bid) * 100.0;
            bool spreadOK = curr_lm_spread <= ticket_->GetSpread();
            if (!ticket_->GetStatus().empty() &&
                ticket_->GetFutLimitOrder() == nullptr && spreadOK)
            {
                state_ = LMStates::WaitingFutLimitAccept;
                SendFutLimit(ticket_, spotOrderBook, futOrderBook);
            }
        }
    }
    else if (state_ == LMStates::WaitingFutLimitExecution)
    {
        TryReplaceOrder(ticket_, spotOrderBook, futOrderBook);
    }
}

void LM_Runner_v2::TryReplaceOrder(std::shared_ptr<BaseTicket> ticket,
                                   OrderBook *spotOrderBook,
                                   OrderBook *futureOrderBook)
{
    if (replace_reject_count >= 3)
    {
        Cancel();
        DSGateway::instance().send_object(ticket_);
        return;
    }
    auto fut_limit_ord = ticket->GetFutLimitOrder();
    if (fut_limit_ord != nullptr && fut_limit_ord->LeavesQty > 0 && fut_limit_ord->OrderState == ON_BOOK)
    {
        if (ticket->GetStatus() != "Pending Replace")
        {
            double viop_bid = futureOrderBook->Bid();
            double viop_ask = futureOrderBook->Ask();
            double spot_bid = spotOrderBook->Bid();
            double spot_ask = spotOrderBook->Ask();

            if (viop_ask == 0 || viop_bid == 0 || spot_ask == 0 || spot_bid == 0)
            {
                Cancel("Invalid market data");
                // DSGateway::instance().send_object(ticket_);
                //  std::cout << "LM_Runner_v2::TryReplaceOrder: Invalid market data!" << std::endl;
                return;
            }

            auto ord_price = static_cast<double>(fut_limit_ord->Price / futureOrderBook->PriceMultiplier());

            if (runnerSide_ == RunnerSide::Sell)
            {
                double mm_spd = ((viop_bid - spot_ask) * 100);

                /*if (mm_spd > ticket->GetSpread() && ord_price != viop_ask)
                {
                    fut_token_count++;
                    if (fut_token_count > 9998)
                    {
                        Cancel("Future token count exceeded 9998");
                        DSGateway::instance().send_object(ticket_);
                        return;
                    }

                    ticket->SaveStatus();
                    ticket->SetStatus("Pending Replace");
                    std::string new_token = OrderTokenManager::GenerateToken('V', ticket->GetTicketID(), fut_token_count);
                    int new_int_prc = futureOrderBook->RawAsk();
                    GetAccount()->GetVIOPClient()->ReplaceOrder(
                        fut_limit_ord->OrderToken,
                        new_token,
                        new_int_prc,
                        fut_limit_ord->Quantity);
                }
                else*/
                {
                    if ((fut_limit_ord->Price == futureOrderBook->RawAsk()) &&
                        ((fut_limit_ord->LeavesQty * 100.0 /*Contract Size*/) > spotOrderBook->AskSize))
                    {
                        auto next_level_ask = spotOrderBook->RawAskAt(1);
                        if (next_level_ask)
                            spot_ask = next_level_ask.value() / spotOrderBook->PriceMultiplier();
                       // std::cout << "Adjusted spot ask: " << spot_ask << std::endl;
                    }

                    double new_price = futureOrderBook->AdjustPriceToNearestTick(spot_ask + (ticket->GetSpread() / 100.0));
                    if (new_price < viop_ask)
                        new_price = viop_ask;
                    uint32_t new_int_prc = futureOrderBook->ToInt(new_price);

                    if (fut_limit_ord->Price != new_int_prc)
                    {
                        //  std::cout << "New Price: " << new_price << ", New Int Price: " << new_int_prc << std::endl;
                        fut_token_count++;
                        if (fut_token_count > 9998)
                        {
                            Cancel("Future token count exceeded 9998");
                            DSGateway::instance().send_object(ticket_);
                            return;
                        }
                        ticket->SaveStatus();
                        ticket->SetStatus("Pending Replace");
                        std::string new_token = OrderTokenManager::GenerateToken('V', ticket->GetTicketID(), fut_token_count);

                        if (new_int_prc == 0)
                        {
                            Cancel("Invalid price (0)");
                            DSGateway::instance().send_object(ticket_);
                            // std::cout << "LM_Runner_v2::TryReplaceOrder:Invalid price (0)!" << std::endl;
                            return;
                        }

                        GetAccount()->GetVIOPClient()->ReplaceOrder(
                            fut_limit_ord->OrderToken,
                            new_token,
                            new_int_prc,
                            fut_limit_ord->Quantity);
                    }
                }
            }
            else if (runnerSide_ == RunnerSide::Buy)
            {
                double mm_spd = ((viop_ask - spot_bid) * 100);
                /*if (mm_spd <= ticket->GetSpread() && ord_price != viop_ask)
                {
                    fut_token_count++;
                    if (fut_token_count > 9998)
                    {
                        Cancel("Future token count exceeded 9998");
                        DSGateway::instance().send_object(ticket_);
                        return;
                    }
                    ticket->SaveStatus();
                    ticket->SetStatus("Pending Replace");
                    std::string new_token = OrderTokenManager::GenerateToken('V', ticket->GetTicketID(), fut_token_count);
                    int new_int_prc = futureOrderBook->RawAsk();
                    GetAccount()->GetVIOPClient()->ReplaceOrder(
                        fut_limit_ord->OrderToken,
                        new_token,
                        new_int_prc,
                        fut_limit_ord->Quantity);
                }
                else*/
                {
                    if ((fut_limit_ord->Price == futureOrderBook->RawBid()) &&
                        ((fut_limit_ord->LeavesQty * 100.0 /*Contract Size*/) > spotOrderBook->BidSize))
                    {
                        auto next_level_bid = spotOrderBook->RawBidAt(1);
                        if (next_level_bid)
                            spot_bid = next_level_bid.value() / spotOrderBook->PriceMultiplier();
                       // std::cout << "Adjusted spot bid: " << spot_bid << std::endl;
                    }

                    double new_price = futureOrderBook->AdjustPriceToNearestTick(spot_bid + (ticket->GetSpread() / 100.0));
                    if (new_price > viop_bid)
                        new_price = viop_bid;

                    uint32_t new_int_prc = futureOrderBook->ToInt(new_price);

                    if (fut_limit_ord->Price != new_int_prc)
                    {
                        if (new_int_prc == 0)
                        {
                            Cancel("Invalid price (0)");
                            DSGateway::instance().send_object(ticket);
                            // std::cout << "LM_Runner_v2::TryReplaceOrder:Invalid price (0)!" << std::endl;
                            return;
                        }

                        fut_token_count++;
                        if (fut_token_count > 9998)
                        {
                            Cancel("Future token count exceeded 9998");
                            DSGateway::instance().send_object(ticket);
                            return;
                        }
                        ticket->SaveStatus();
                        ticket->SetStatus("Pending Replace");

                        std::string new_token = OrderTokenManager::GenerateToken('V', ticket->GetTicketID(), fut_token_count);
                        GetAccount()->GetVIOPClient()->ReplaceOrder(
                            fut_limit_ord->OrderToken,
                            new_token,
                            new_int_prc,
                            fut_limit_ord->Quantity);
                    }
                }
            }
        }
    }
}

void LM_Runner_v2::SendFutLimit(std::shared_ptr<BaseTicket> ticket,
                                OrderBook *spotOrderBook,
                                OrderBook *futureOrderBook)
{
    uint32_t futPrice = 0;
    if (runnerSide_ == RunnerSide::Sell)
        futPrice = futureOrderBook->RawAsk();
    else
        futPrice = futureOrderBook->RawBid();

    if (futPrice == 0)
    {
        Cancel("Invalid market data");
        return;
    }

    std::string algo_ref = "SPD." + std::to_string(ticket->GetTicketID());
    std::string viop_token = OrderTokenManager::GenerateToken('V', ticket->GetTicketID(), ++fut_token_count);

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

    auto order = GetAccount()->GetVIOPClient()->SendOrder(
        futureOrderBook->OrderBookID,
        ticket->GetTicketID(),
        futQty,
        futPrice,
        viop_token,
        runnerSide_ == RunnerSide::Sell ? "S" : "B",
        futureOrderBook->Sym,
        algo_ref,
        0, // time in force
        futureOrderBook->PriceMultiplier(),
        futureOrderBook->ContractSize);
    total_sent_qty += futQty;
    ticket->SetFutLimitOrder(order);
    ticket->AddOrUpdateOrder(true, order);
    ticket->SetAwaitingFutureLimitToken(viop_token);
    state_ = LMStates::WaitingFutLimitAccept;
}

/*
void MM_SellRunner::HandleFutureReplaceRejected(const OMOrderRejected &ord)
{
    // No replace in this module
}

void MM_SellRunner::HandleFutExecution(const exch_execution &execution)
{
    // ticket_->CalcStatus();
}
*/

void LM_Runner_v2::HandleFutureAccepted(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    // if (auto ticket = ticket_.lock())
    {

        if (order->OrderToken == ticket_->GetAwaitingFutureLimitToken())
        {
            state_ = LMStates::WaitingFutLimitExecution;
        }
    }
    // Log: FutureAccepted..
}

void LM_Runner_v2::HandleSpotAccepted(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
}

/*
void MM_SellRunner::HandleFutureReplaced(const exch_order &ord)
{
    // No replace in this module
}

void MM_SellRunner::HandleSpotExecution(const exch_execution &execution)
{
    / *ticket_->LogMessage(">> ProcSpotExecution");
    ticket_->LogMessage(" Token" + execution.GetOrderToken() +
                       ", MatchID: " + std::to_string(execution.GetMatchID()) +
                       ", Prc: " + std::to_string(execution.GetPrice()) +
                       ", Qty: " + std::to_string(execution.GetQuantity()));

    ticket_->CalcStatus();
    PipeClientText::Instance().EnqueueMessage(static_cast<uint8_t>(OutPacketType::Execution), execution);
    TicketStore::Instance().FireTicketChanged(ticket_);
    ticket_->LogMessage("<< ProcSpotExecution");* /
}

void MM_SellRunner::HandleSpotOrderAccepted(const OMOrderAccepted &om_accept)
{
    / * ticket_->SetSpotAcceptTime(std::chrono::system_clock::now());

     std::shared_ptr<exch_order> ord;
     if (OrderStore::Instance().GetOrderByToken(false, om_accept.GetOrderToken(), ord)) {
         ord->SetOrderState(om_accept.GetOrderState());
         ord->SetOrderStatus("N");
     }* /
}
*/

void LM_Runner_v2::HandleAccepted(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    // std::cout << "LM_Runner_v2::HandleAccepted: " << order->OrderID << ", Status: " << order->LeavesQty << std::endl;
    if (tokinfo.Market == 'V') // Future
    {
        HandleFutureAccepted(tokinfo, order);
    }
    else if (tokinfo.Market == 'S') // Spot
    {
    }
    DSGateway::instance().send_object(order);
}

void LM_Runner_v2::HandleFutureExecution(const OrderTokenInfo &tokinfo, const std::shared_ptr<exch_order> &order, const std::shared_ptr<exch_execution> &transaction)
{
    if (transaction->OrderToken != ticket_->GetFutLimitOrder()->OrderToken)
        return;

    if (!ticket_->AddMatchID(transaction->MatchID))
    {
        return; // this transaction is already added
    }

    auto spotOrderBook = ticket_->GetSpotBook();
    auto futureOrderBook = ticket_->GetFutureBook();

    uint32_t ord_price = 0;
    uint32_t price0 = 0, price1 = 0, prc_delta = 0;

    if (runnerSide_ == RunnerSide::Buy)
    {
        price0 = spotOrderBook->RawBid();
        price1 = spotOrderBook->RawBidAt(1).value_or(0);
        prc_delta = spotOrderBook->ToInt(spotOrderBook->AdjustPriceToNearestTick((transaction->Price / futureOrderBook->PriceMultiplier()) - (ticket_->GetSpread() / 100.0)));
    }
    else if (runnerSide_ == RunnerSide::Sell)
    {
        price0 = spotOrderBook->RawAsk();
        price1 = spotOrderBook->RawAskAt(1).value_or(0);
        prc_delta = spotOrderBook->ToInt(spotOrderBook->AdjustPriceToNearestTick((transaction->Price / futureOrderBook->PriceMultiplier()) - (ticket_->GetSpread() / 100.0)));
    }
    // std::cout << "price:" << price1 << " delta price:" << prc_delta << std::endl;

    if (ticket_->GetPOR() == 0 && price1 > 0)
        ord_price = price1;
    else
    {
        ord_price = prc_delta;
    }
    if (ord_price == 0)
    {
        std::cout << "LM_Runner::HandleFutureExecution: Order price is zero, cannot proceed." << std::endl;
        return;
    }

    long qty = transaction->Quantity * 100;
    if (ticket_->GetUserContractSize() > 0)
    qty = transaction->Quantity * ticket_->GetUserContractSize();
    std::string spot_token = OrderTokenManager::GenerateToken('S', ticket_->GetTicketID(), ++spot_ord_count);
    // hisse satış işlemlerinde marbaş MTF fonu için tag70 (customer info) değerinin V olmasını istiyor.
    std::string algo_ref = runnerSide_ == RunnerSide::Buy ? "V" : "SPD." + std::to_string(ticket_->GetTicketID());

    auto spot_order = GetAccount()->GetPAYClient()->SendOrder(
        spotOrderBook->OrderBookID,
        ticket_->GetTicketID(),
        qty, // futureOrderBook->ContractSize,
        ord_price,
        spot_token,
        runnerSide_ == RunnerSide::Sell ? "B" : ticket_->IsShortSell() == 1 ? "T"
                                                                            : "S",
        spotOrderBook->Sym,
        algo_ref,
        0, // time in force
        spotOrderBook->PriceMultiplier(),
        spotOrderBook->ContractSize);

    ticket_->AddOrUpdateOrder(false, spot_order);
}

void LM_Runner_v2::HandleSpotExecution(const OrderTokenInfo &tokinfo, const std::shared_ptr<exch_order> &order, const std::shared_ptr<exch_execution> &transaction)
{
    // Iptal edilmis ticket spot dolumuyla yeniden baslamasin (yeni vadeli emir gonderirdi)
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

void LM_Runner_v2::HandleExecution(const OrderTokenInfo &tokinfo, const std::shared_ptr<exch_order> &order, const std::shared_ptr<exch_execution> &transaction)
{
    if (tokinfo.Market == 'V')
    {
        HandleFutureExecution(tokinfo, order, transaction);
        if (ticket_)
        {
            ticket_->CalcStatus();
        }
    }
    else if (tokinfo.Market == 'S') // Spot
    {
        if (ticket_)
        {
            ticket_->CalcStatus();
        }
        HandleSpotExecution(tokinfo, order, transaction);
    }
   // DSGateway::instance().send_object(order);
   // DSGateway::instance().send_object(transaction);

    if (ticket_)
        DSGateway::instance().send_object(ticket_);
}

void LM_Runner_v2::HandleReplaced(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    if (tokinfo.Market == 'V')
    {
        //  std::cout << "LM_Runner::HandleReplaced: " << order->OrderID << ", Market: " << tokinfo.Market << std::endl;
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

void LM_Runner_v2::HandleReplaceRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
     if (tokinfo.Market == 'V')
    {      
        if (auto ticket = ticket_)
        {
            if (order->OrigOrderToken == ticket->GetAwaitingFutureLimitToken())
            {
                state_ = LMStates::WaitingFutLimitExecution;
                ticket->RestoreStatus();                
            }
        }
    }
}

void LM_Runner_v2::HandleOrderRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    //  std::cout << "LM_Runner::HandleOrderRejected: " << tokinfo.TicketID << ", Market: " << tokinfo.Market << std::endl;
    if (tokinfo.Market == 'V')
    {
        // VİOP limit emri reddedildi: kabul hiç gelmeyecek, ticket'ı Rejected olarak kapat
        // (aksi hâlde WaitingFutLimitAccept'te sonsuza dek "New" görünerek kalıyordu)
        auto ticket = ticket_;
        if (ticket && order &&
            (order->OrderToken == ticket->GetAwaitingFutureLimitToken() ||
             order->OrigOrderToken == ticket->GetAwaitingFutureLimitToken()))
        {
            ticket->SetFutLimitOrder(nullptr);
            ticket->SetAwaitingFutureLimitToken("");
            ticket->SetLeavesQty(0);
            ticket->SetStatus("Rejected");
            ticket->SetReason("VIOP emri reddedildi (kod " + std::to_string(order->CancelReason) + ")");
            SetDone();
            DSGateway::instance().send_object(ticket);
        }
    }
    else if (tokinfo.Market == 'S') // Spot
    {
        if (order->CancelReason == -850002) // PTRM limiti aşıldı.. tüm sell ticketlar iptal edilecek
        {
            Cancel("PTRM limit exceeded");
            GetAccount()->PTRM_Panic("PTRM limit exceeded");
        }
    }
    DSGateway::instance().send_object(order);
}

void LM_Runner_v2::NotifyOrderBookUpdate(uint64_t order_book_id, uint8_t update_type)
{
    Run(update_type == 1);
}

void LM_Runner_v2::HandleCanceled(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    //  std::cout << "LM_Runner::HandleCanceled: " << tokinfo.TicketID << ", Market: " << tokinfo.Market << std::endl;
    if (tokinfo.Market == 'V')
    {
        auto ticket = ticket_;
        if (ticket)
        {
            // Emir ticket'tan degil dogrudan iptal edildi (BIST Emirleri paneli ya da borsa)
            ticket->SetLeavesQty(0);
            ticket->SetStatus("Canceled");
            if (ticket->GetReason().empty())
                ticket->SetReason("VIOP emri iptal edildi (kod " + std::to_string(order->CancelReason) + ")");
            SetDone();
            DSGateway::instance().send_object(ticket);
        }
    }
    else if (tokinfo.Market == 'S') // Spot
    {
        // HandleSpotOrderCanceled(ord);
    }
    DSGateway::instance().send_object(order);
}

void LM_Runner_v2::SetDone()
{
    auto self = shared_from_this();
    if (done_.load())
        return;

    state_ = LMStates::Done;
    done_.store(true);
    ticket_->GetSpotBook()->Unsubscribe(static_cast<std::shared_ptr<IOrderBookObserver>>(self));
    ticket_->GetFutureBook()->Unsubscribe(static_cast<std::shared_ptr<IOrderBookObserver>>(self));
}