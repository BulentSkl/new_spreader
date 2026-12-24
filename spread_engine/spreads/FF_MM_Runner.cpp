#include "spreads/FF_MM_Runner.hpp"
#include "spreads/BaseTicket.hpp"
#include "spreads/OrderTokenManager.hpp"
#include <sp_common.hpp>

FF_MM_Runner::FF_MM_Runner(std::shared_ptr<BaseTicket> ticket)
    : ticket_(ticket)
{
    if (ticket)
    {
        ticketID_ = ticket->GetTicketID();
        runnerSide_ = ticket->GetSide() == "Buy" ? RunnerSide::Buy : RunnerSide::Sell;
    }
}

void FF_MM_Runner::Run(bool only_sizes_changed)
{
    if (!ticket_->IsReady())
        return;

    if (only_sizes_changed)
        return;

    std::lock_guard<std::mutex> lock(locker_);
    if (isRunningNow_.load())
        return;
    isRunningNow_.store(true);

    try
    {
        if (!done_.load())
            DoSpread();
    }
    catch (const std::exception &ex)
    {
        std::cerr << "[MM_Runner::Run] EXCEPTION: " << ex.what() << std::endl;
    }

    isRunningNow_.store(false);
}

void FF_MM_Runner::Cancel(const std::string &reason)
{
    SetDone();
    if (!reason.empty())
    {
        ticket_->SetReason(reason);
    }
    ticket_->SetLeavesQty(0);
    ticket_->SetStatus("Canceled");
}

bool FF_MM_Runner::HasPendingOrders() const
{
    if (!ticket_)
        return false;

    // Check for working future orders
    return ticket_->HasWorkingFutures();
}

bool FF_MM_Runner::CanSendNewOrders() const
{
    if (!ticket_)
        return false;
    // IOC, sadece tek emir gönderir o yüzden sadece WaitingSpread durumunda ise izin ver..
    if (ticket_->GetMMTimeInForce() == MM_TimeInForce::ioc)
        return state_ == MMStates::WaitingSpread;

    // DAY, verilen miktari tamamlayana kadar emir gönderir.
    // sadece aktif kademedeki miktar kadar gönderdiği icin parca parca gerceklesebilir
    // bekleyen vadeli yoksa ve kalan miktarimiz > 0 ise izin ver
    if (ticket_->GetMMTimeInForce() == MM_TimeInForce::day)
    {
        /*if (HasPendingOrders())
        {
            std::cout << "MM_Runner::CanSendNewOrders: Has pending orders, cannot send new orders" << std::endl;
            return false;
        }*/
        return !HasPendingOrders() && ticket_->GetLeavesQty() > 0;
    }

    // ticket MMTimeInForce none kaldiysa da IOC gibi davran.
    return state_ == MMStates::WaitingSpread;
}

void FF_MM_Runner::DoSpread()
{
    if (state_ == MMStates::Done)
    {
        return;
    }

    //  if (auto ticket = ticket_)

    // gönderilen miktar ticket qty asmasin.. burasi kritik..

    if (total_sent_qty >= ticket_->GetQuantity())
    {
        ticket_->SetLeavesQty(0);
        SetDone();
        std::cout << "MM_Runner::DoSpread: Over quantity limit, marking as done" << std::endl;
        return;
    }

    // Get market data
    auto farOrderBook = ticket_->GetFutureBook();
    if (!farOrderBook || !farOrderBook->Ready)
    {
        std::cout << "FF_MM_Runner::DoSpread: Far order book not ready!" << std::endl;
        return;
    }

    auto nearOrderBook = ticket_->GetSpotBook();
    if (!nearOrderBook || !nearOrderBook->Ready)
    {
        std::cout << "FF_MM_Runner::DoSpread: nearOrderBook  book not ready!" << std::endl;
        return;
    }

    // yeni emir göndericez mi?
    if (!CanSendNewOrders())
    {
        std::cout << "FF_MM_Runner::DoSpread: Cannot send new orders - waiting for pending orders to complete" << std::endl;
        return;
    }

    bool spreadConditionMet = false;

    if (runnerSide_ == RunnerSide::Sell)
    {
        double viop_bid = farOrderBook->Bid();
        double spot_ask = nearOrderBook->Ask();
        double curr_mm_spread = (viop_bid - spot_ask) * 100.0;

        spreadConditionMet = curr_mm_spread >= ticket_->GetSpread();
    }
    else if (runnerSide_ == RunnerSide::Buy)
    {
        double viop_ask = farOrderBook->Ask();
        double spot_bid = nearOrderBook->Bid();
        double curr_mm_spread = (spot_bid - viop_ask) * 100.0;

        spreadConditionMet = curr_mm_spread <= ticket_->GetSpread();
    }

    if (spreadConditionMet &&
        !ticket_->GetStatus().empty() &&
        ticket_->GetFutLimitOrder() == nullptr)
    {
        // std::cout << "MM_Runner::DoSpread: Spread condition met, sending orders" << std::endl;
        SendOrders(ticket_, nearOrderBook, farOrderBook);
    }
}

void FF_MM_Runner::SendOrders(std::shared_ptr<BaseTicket> ticket,
                              OrderBook *nearOrderBook,
                              OrderBook *farOrderBook)
{
    std::shared_ptr<exch_order> far_ord = nullptr;
    std::shared_ptr<exch_order> near_ord = nullptr;

    // bi daha miktar kontrolü yap..
    if (total_sent_qty >= ticket->GetQuantity())
    {
        // std::cout << "MM_Runner::SendOrders: over quantity limit" << std::endl;
        SetDone();
        return;
    }

    // Get prices based on side
    auto intfarPrice = farOrderBook->RawBidAt(1);
    auto intnearPrice = nearOrderBook->RawAskAt(1);

    if (runnerSide_ == RunnerSide::Buy)
    {
        intfarPrice = farOrderBook->RawAskAt(1);
        intnearPrice = nearOrderBook->RawBidAt(1);
    }

    if (!intfarPrice || !intnearPrice)
    {
        SetDone();
        ticket->SetStatus("Rejected");
        ticket->SetReason("Far or near price not available!");
        std::cout << "FF_MM_Runner:: [ERROR] Far or near price not available!" << std::endl;
        DSGateway::instance().send_object(ticket);
        return;
    }

    long far_qty_onbook = farOrderBook->BidSize;
    long near_qty_onbook = nearOrderBook->AskSize;

    if (runnerSide_ == RunnerSide::Buy)
    {
        far_qty_onbook = farOrderBook->AskSize;
        near_qty_onbook = nearOrderBook->BidSize;
    }
    long remaining_qty = ticket->GetQuantity() - total_sent_qty;
    long sending_qty = std::min({far_qty_onbook, near_qty_onbook, ticket->GetLeavesQty(), remaining_qty});

    if (sending_qty <= 0)
    {
        std::cout << "MM_Runner::SendOrders: No quantity to send" << std::endl;
        SetDone();
        return;
    }

    // tokenlar üretilirken MM ve DAY ise birden fazla olabilir.. o yüzden numarator tut..
    std::string algo_ref = "SPD." + std::to_string(ticket->GetTicketID());
    std::string far_token = OrderTokenManager::GenerateToken('F', ticket->GetTicketID(), ++fut_ord_count);
    std::string near_token = OrderTokenManager::GenerateToken('N', ticket->GetTicketID(), ++spot_ord_count);

    ticket->SetStatus("Working");

    try
    {
        total_sent_qty += sending_qty;

        far_ord = GetAccount()->GetVIOPClient()->SendOrder(
            farOrderBook->OrderBookID,
            ticket->GetTicketID(),
            sending_qty,
            intfarPrice.value(),
            far_token,
            runnerSide_ == RunnerSide::Sell ? "S" : "B",
            farOrderBook->Sym,
            algo_ref,
            0,
            farOrderBook->PriceMultiplier(),
            farOrderBook->ContractSize);
        ticket->AddOrUpdateOrder(true, far_ord);

        // Update state after successful future order
        state_ = MMStates::OrderSent;
    }
    catch (const std::exception &e)
    {
        //   total_sent_qty -= sending_viop_qty;

        ticket->SetStatus("Rejected");
        ticket->SetReason("Failed to send future order: " + std::string(e.what()));
        std::cout << "FF_MM_Runner::SendOrders: Failed to send future order: " << e.what() << std::endl;
        DSGateway::instance().send_object(ticket);
        return;
    }   

    try
    {
        near_ord = GetAccount()->GetVIOPClient()->SendOrder(
            nearOrderBook->OrderBookID,
            ticket->GetTicketID(),
            sending_qty,
            intnearPrice.value(),
            near_token,
            runnerSide_ == RunnerSide::Sell ? "B" : "S",
            nearOrderBook->Sym,
            algo_ref,
            0, // DAY
            nearOrderBook->PriceMultiplier(),
            nearOrderBook->ContractSize);
        ticket->AddOrUpdateOrder(false, near_ord);
    }
    catch (const std::exception &e)
    {
        ticket->SetStatus("Rejected");
        ticket->SetReason("Failed to send spot order: " + std::string(e.what()));
        std::cout << "FF_MM_Runner::SendOrders: Failed to send spot order: " << e.what() << std::endl;
        DSGateway::instance().send_object(ticket);
        return;
    }
}

void FF_MM_Runner::HandleAccepted(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    if (tokinfo.Market == 'F') // Far
    {
        // std::cout << "MM_Runner::HandleAccepted: Future order accepted" << std::endl;
    }
    else if (tokinfo.Market == 'N') // Near
    {
        // std::cout << "MM_Runner::HandleAccepted: Spot order accepted" << std::endl;
    }

    DSGateway::instance().send_object(order);

    // For DAY orders, we might be able to send more orders now
    if (ticket_ && ticket_->GetMMTimeInForce() == MM_TimeInForce::day)
    {
        // Check if we need to continue sending orders
        if (ticket_->GetLeavesQty() > 0 && total_sent_qty < ticket_->GetQuantity())
        {
            // << "MM_Runner::HandleAccepted: DAY order - may continue sending" << std::endl;
        }
    }
}

void FF_MM_Runner::HandleExecution(const OrderTokenInfo &tokinfo, const std::shared_ptr<exch_order> &order, const std::shared_ptr<exch_execution> &transaction)
{
    DSGateway::instance().send_object(order);
    DSGateway::instance().send_object(transaction);
    /*std::cout << "FF_MM_Runner::HandleExecution: " << tokinfo.TicketID << ", Market: " << tokinfo.Market
              << ", Qty: " << transaction->Quantity << std::endl;*/

    if (ticket_)
    {
        ticket_->CalcStatus();
        DSGateway::instance().send_object(ticket_);

        // For DAY orders, check if we need to send more orders after execution
        if (ticket_->GetMMTimeInForce() == MM_TimeInForce::day)
        {
            if (ticket_->GetLeavesQty() > 0 && total_sent_qty < ticket_->GetQuantity())
            {
                // std::cout << "FF_MM_Runner::HandleExecution: DAY order - execution completed, checking for more orders" << std::endl;
                //  Reset state to allow more orders if needed
                if (state_ == MMStates::OrderSent)
                {
                    state_ = MMStates::WaitingSpread;
                }
            }
            else if (ticket_->GetLeavesQty() == 0)
            {
                // std::cout << "FF_MM_Runner::HandleExecution: All quantity filled, marking as done" << std::endl;
                SetDone();
            }
        }
    }
}

void FF_MM_Runner::HandleReplaced(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    // MM Modelde order replace yok..
}

void FF_MM_Runner::HandleReplaceRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    // MM Modelde order replace yok..
}

void FF_MM_Runner::HandleOrderRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    std::cout << "FF_MM_Runner::HandleOrderRejected: " << tokinfo.TicketID << ", Market: " << tokinfo.Market << std::endl;
    DSGateway::instance().send_object(order);

    if (tokinfo.Market == 'F' && order) //Far
    {
        ticket_->SetFutureOK(false);
        ticket_->SetStatus("!!");
    }
    else if (tokinfo.Market == 'N') // Near
    {
        ticket_->SetSpotOK(false);
        ticket_->SetStatus("!!");
    }

    DSGateway::instance().send_object(ticket_);

    // For DAY orders, we might be able to retry

    if (ticket_ && ticket_->GetMMTimeInForce() == MM_TimeInForce::day)
    {
        if (ticket_->GetLeavesQty() > 0 && total_sent_qty < ticket_->GetQuantity())
        {
            //  std::cout << "MM_Runner::HandleOrderRejected: DAY order - order rejected, resetting state for retry" << std::endl;
            state_ = MMStates::WaitingSpread;
        }
    }
}

void FF_MM_Runner::HandleCanceled(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    // std::cout << "MM_Runner::HandleCanceled: " << tokinfo.TicketID << ", Market: " << tokinfo.Market << std::endl;

    // Adjust total_sent_qty if future order was canceled
    if (tokinfo.Market == 'F' && order)
    {
        // For canceled orders, we need to adjust based on remaining quantity
        long canceled_qty = order->LeavesQty;
        total_sent_qty -= canceled_qty;
        if (total_sent_qty < 0)
            total_sent_qty = 0; // Safety check

        //  std::cout << "FF_MM_Runner::HandleCanceled: Adjusted total_sent_qty by " << canceled_qty
        //            << " to " << total_sent_qty << std::endl;
    }

    if (ticket_ && ticket_->GetMMTimeInForce() == MM_TimeInForce::day)
    {
        if (ticket_->GetLeavesQty() > 0 && total_sent_qty < ticket_->GetQuantity())
        {
            //    std::cout << "MM_Runner::HandleCanceled: DAY order - order canceled, resetting state" << std::endl;
            state_ = MMStates::WaitingSpread;
        }
    }
}

void FF_MM_Runner::NotifyOrderBookUpdate(uint64_t order_book_id, uint8_t update_type)
{
    Run(update_type == 1);
}

void FF_MM_Runner::SetDone()
{
    auto self = shared_from_this();

    if (done_.load())
        return;

    state_ = MMStates::Done;
    done_.store(true);
    ticket_->GetSpotBook()->Unsubscribe(static_cast<std::shared_ptr<IOrderBookObserver>>(self));
    ticket_->GetFutureBook()->Unsubscribe(static_cast<std::shared_ptr<IOrderBookObserver>>(self));
}