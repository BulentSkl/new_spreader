#include "spreads/MM_Runner.hpp"
#include "spreads/BaseTicket.hpp"
#include "spreads/OrderTokenManager.hpp"
#include <sp_common.hpp>

MM_Runner::MM_Runner(std::shared_ptr<BaseTicket> ticket)
    : ticket_(ticket)
{
    if (ticket)
    {
        ticketID_ = ticket->GetTicketID();
        runnerSide_ = ticket->GetSide() == "Buy" ? RunnerSide::Buy : RunnerSide::Sell;
    }
}

void MM_Runner::Run(bool only_sizes_changed)
{
    if (only_sizes_changed)
        return;

    std::lock_guard<std::mutex> lock(locker_);
    if (!ticket_->IsReady())
        return;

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

void MM_Runner::Cancel(const std::string &reason)
{
    SetDone();
    if (!reason.empty())
    {
        ticket_->SetReason(reason);
    }
    ticket_->SetLeavesQty(0);
    ticket_->SetStatus("Canceled");
}

bool MM_Runner::HasPendingOrders() const
{
    if (!ticket_)
        return false;

    // Check for working future orders
    return ticket_->HasWorkingFutures();
}

bool MM_Runner::CanSendNewOrders() const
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
        if (HasPendingOrders())
        {
            std::cout << "MM_Runner::CanSendNewOrders: Has pending orders, cannot send new orders" << std::endl;
            return false;
        }
        return !HasPendingOrders() && ticket_->GetLeavesQty() > 0;
    }

    // ticket MMTimeInForce none kaldiysa da IOC gibi davran.
    return state_ == MMStates::WaitingSpread;
}

void MM_Runner::DoSpread()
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
    auto futOrderBook = ticket_->GetFutureBook();
    if (!futOrderBook || !futOrderBook->Ready)
    {
        std::cout << "MM_Runner::DoSpread: Future order book not ready!" << std::endl;
        return;
    }

    auto spotOrderBook = ticket_->GetSpotBook();
    if (!spotOrderBook || !spotOrderBook->Ready)
    {
        std::cout << "MM_Runner::DoSpread: Spot order book not ready!" << std::endl;
        return;
    }

    // yeni emir göndericez mi?
    if (!CanSendNewOrders())
    {
        std::cout << "MM_Runner::DoSpread: Cannot send new orders - waiting for pending orders to complete" << std::endl;
        return;
    }

    bool spreadConditionMet = false;

    if (runnerSide_ == RunnerSide::Sell)
    {
        double viop_bid = futOrderBook->Bid();
        double spot_ask = spotOrderBook->Ask();
        double curr_mm_spread = (viop_bid - spot_ask) * 100.0;

        spreadConditionMet = curr_mm_spread >= ticket_->GetSpread();
    }
    else if (runnerSide_ == RunnerSide::Buy)
    {
        double viop_ask = futOrderBook->Ask();
        double spot_bid = spotOrderBook->Bid();
        double curr_mm_spread = (spot_bid - viop_ask) * 100.0;

        spreadConditionMet = curr_mm_spread <= ticket_->GetSpread();
    }

    if (spreadConditionMet &&
        !ticket_->GetStatus().empty() &&
        ticket_->GetFutLimitOrder() == nullptr)
    {
        //   std::cout << "MM_Runner::DoSpread: Spread condition met, sending orders" << std::endl;
        SendOrders(ticket_, spotOrderBook, futOrderBook);
    }
}

void MM_Runner::SendOrders(std::shared_ptr<BaseTicket> ticket,
                           OrderBook *spotOrderBook,
                           OrderBook *futureOrderBook)
{
    std::shared_ptr<exch_order> viop_ord = nullptr;
    std::shared_ptr<exch_order> spot_ord = nullptr;

    // bi daha miktar kontrolü yap..
    if (total_sent_qty >= ticket->GetQuantity())
    {
        std::cout << "MM_Runner::SendOrders: over quantity limit" << std::endl;
        SetDone();
        return;
    }

    // Get prices based on side
    auto intfuturePrice = futureOrderBook->RawBid();
    auto intspotPrice = spotOrderBook->RawAsk();

    if (runnerSide_ == RunnerSide::Buy)
    {
        intfuturePrice = futureOrderBook->RawAsk();
        intspotPrice = spotOrderBook->RawBid();
    }

    if (!intfuturePrice || !intspotPrice)
    {
        ticket->SetStatus("Rejected");
        ticket->SetReason("Future or Spot price not available!");
        std::cout << "MM_Runner:: [ERROR] Future or Spot price not available!" << std::endl;
        DSGateway::instance().send_object(ticket);
        ticket->SetLeavesQty(0);
        SetDone();
        return;
    }

    // double dblfuturePrice = intfuturePrice.value() / futureOrderBook->PriceMultiplier();
    // double dblspotPrice = intspotPrice.value() / spotOrderBook->PriceMultiplier();

    // gönderilebilir miktari hesapliyoruz
    // vadelide aktif kademedeki miktari gecmeyecegiz ve spotada da bakmak lazim.
    // kalan miktar, vadelideki miktar ve spottaki miktar arasindan en kucuk miktari gonder

    long fut_qty_onbook = futureOrderBook->BidSize;
    if (runnerSide_ == RunnerSide::Buy)
        fut_qty_onbook = futureOrderBook->AskSize;

    long remaining_qty = ticket->GetQuantity() - total_sent_qty;
    long sending_viop_qty = std::min({fut_qty_onbook, ticket->GetLeavesQty(), remaining_qty});

    if (sending_viop_qty <= 0)
    {
        std::cout << "MM_Runner::SendOrders: No quantity to send" << std::endl;
        SetDone();
        return;
    }

    long sending_spot_qty = sending_viop_qty * 100;

    if (ticket_->GetUserContractSize() > 0)
        sending_spot_qty = sending_viop_qty * ticket_->GetUserContractSize();

    // tokenlar üretilirken MM ve DAY ise birden fazla olabilir.. o yüzden numarator tut..
    std::string algo_ref = "SPD." + std::to_string(ticket->GetTicketID());
    std::string viop_token = OrderTokenManager::GenerateToken('V', ticket->GetTicketID(), ++fut_ord_count);
    std::string spot_token = OrderTokenManager::GenerateToken('S', ticket->GetTicketID(), ++spot_ord_count);

    ticket->SetStatus("Working");

    try
    {

        total_sent_qty += sending_viop_qty;

        std::cout << "MM_Runner::SendOrders: Sending " << sending_viop_qty
                  << " future contracts (total sent: " << total_sent_qty
                  << "/" << ticket->GetQuantity() << ")" << std::endl;

        viop_ord = GetAccount()->GetVIOPClient()->SendOrder(
            futureOrderBook->OrderBookID,
            ticket->GetTicketID(),
            sending_viop_qty,
            intfuturePrice,
            viop_token,
            runnerSide_ == RunnerSide::Sell ? "S" : "B",
            futureOrderBook->Sym,
            algo_ref,
            // ticket->GetAccountDef().futureAccount,
            //"",
            // 1,
            0,
            futureOrderBook->PriceMultiplier(),
            futureOrderBook->ContractSize);
        ticket->AddOrUpdateOrder(true, viop_ord);

        // Update state after successful future order
        state_ = MMStates::OrderSent;
    }
    catch (const std::exception &e)
    {
        //   total_sent_qty -= sending_viop_qty;

        ticket->SetStatus("Rejected");
        ticket->SetReason("Failed to send future order: " + std::string(e.what()));
        std::cout << "MM_Runner::SendOrders: Failed to send future order: " << e.what() << std::endl;
        DSGateway::instance().send_object(ticket);
        ticket->SetLeavesQty(0);
        SetDone();
        return;
    }

    if (runnerSide_ == RunnerSide::Buy)
        algo_ref = "V";

    try
    {

        spot_ord = GetAccount()->GetPAYClient()->SendOrder(
            spotOrderBook->OrderBookID,
            ticket->GetTicketID(),
            sending_spot_qty,
            intspotPrice,
            spot_token,
            runnerSide_ == RunnerSide::Sell ? "B" : ticket_->IsShortSell() == 1 ? "T"
                                                                                : "S",
            spotOrderBook->Sym,
            algo_ref,
            // ticket->GetAccountDef().spotAccount,
            //"MTF",
            // 7,
            0,
            spotOrderBook->PriceMultiplier(),
            spotOrderBook->ContractSize);
        ticket->AddOrUpdateOrder(false, spot_ord);
    }
    catch (const std::exception &e)
    {
        ticket->SetStatus("Rejected");
        ticket->SetReason("Failed to send spot order: " + std::string(e.what()));
        std::cout << "MM_Runner::SendOrders: Failed to send spot order: " << e.what() << std::endl;
        DSGateway::instance().send_object(ticket);
        ticket->SetLeavesQty(0);
        SetDone();
        return;
    }
}

void MM_Runner::HandleAccepted(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    // std::cout << "MM_Runner::HandleAccepted: " << order->OrderID << ", LeavesQty: " << order->LeavesQty << std::endl;

    if (tokinfo.Market == 'V') // Future
    {
        // std::cout << "MM_Runner::HandleAccepted: Future order accepted" << std::endl;
    }
    else if (tokinfo.Market == 'S') // Spot
    {
        //  std::cout << "MM_Runner::HandleAccepted: Spot order accepted" << std::endl;
    }

    DSGateway::instance().send_object(order);

    // For DAY orders, we might be able to send more orders now
    /*   if (ticket_ && ticket_->GetMMTimeInForce() == MM_TimeInForce::day)
      {
          // Check if we need to continue sending orders
          if (ticket_->GetLeavesQty() > 0 && total_sent_qty < ticket_->GetQuantity())
          {

          }
      }*/
}

void MM_Runner::HandleExecution(const OrderTokenInfo &tokinfo, const std::shared_ptr<exch_order> &order, const std::shared_ptr<exch_execution> &transaction)
{
    DSGateway::instance().send_object(order);
    DSGateway::instance().send_object(transaction);
    //  std::cout << "MM_Runner::HandleExecution: " << tokinfo.TicketID << ", Market: " << tokinfo.Market
    //            << ", Qty: " << transaction->Quantity << std::endl;

    if (ticket_)
    {
        ticket_->CalcStatus();
        DSGateway::instance().send_object(ticket_);

        // Emir (parça) tamamen doldu mu? Öyleyse fiyat hala uygunsa yeni bir
        // parça göndermek için piyasa verisi (fiyat) değişimini beklemeden
        // hemen tekrar dene - TimeInForce'tan bağımsız.
        if (ticket_->GetLeavesQty() > 0 && total_sent_qty < ticket_->GetQuantity())
        {
            if (!HasPendingOrders())
            {
                state_ = MMStates::WaitingSpread;
                Run();
            }
        }
        else if (ticket_->GetLeavesQty() == 0)
        {
            std::cout << "MM_Runner::HandleExecution: All quantity filled, marking as done" << std::endl;
            SetDone();
        }
    }
}

void MM_Runner::HandleReplaced(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    // MM Modelde order replace yok..
}

void MM_Runner::HandleReplaceRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    // MM Modelde order replace yok..
}

void MM_Runner::HandleOrderRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    std::cout << "MM_Runner::HandleOrderRejected: " << tokinfo.TicketID << ", Market: " << tokinfo.Market << std::endl;
    DSGateway::instance().send_object(order);

    if (tokinfo.Market == 'V' && order)
    {

        //     total_sent_qty -= order->OrderQty;
        //      if (total_sent_qty < 0) total_sent_qty = 0; // Safety check

        ticket_->SetFutureOK(false);
        ticket_->SetStatus("!!");
    }
    else if (tokinfo.Market == 'S') // Spot
    {
        ticket_->SetSpotOK(false);
        ticket_->SetStatus("!!");
    }

    DSGateway::instance().send_object(ticket_);

    // Reddedilen emirden sonra kalan miktar varsa tekrar deneyebilelim.

    if (ticket_ && ticket_->GetLeavesQty() > 0 && total_sent_qty < ticket_->GetQuantity())
    {
        std::cout << "MM_Runner::HandleOrderRejected: order rejected, resetting state for retry" << std::endl;
        state_ = MMStates::WaitingSpread;
    }
}

void MM_Runner::HandleCanceled(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    std::cout << "MM_Runner::HandleCanceled: " << tokinfo.TicketID << ", Market: " << tokinfo.Market << std::endl;

    // Adjust total_sent_qty if future order was canceled
    if (tokinfo.Market == 'V' && order)
    {
        // For canceled orders, we need to adjust based on remaining quantity
        long canceled_qty = order->LeavesQty;
        total_sent_qty -= canceled_qty;
        if (total_sent_qty < 0)
            total_sent_qty = 0; // Safety check

        /*std::cout << "MM_Runner::HandleCanceled: Adjusted total_sent_qty by " << canceled_qty
                  << " to " << total_sent_qty << std::endl;*/
    }

    if (ticket_ && ticket_->GetLeavesQty() > 0 && total_sent_qty < ticket_->GetQuantity())
    {
        //  std::cout << "MM_Runner::HandleCanceled: order canceled, resetting state" << std::endl;
        state_ = MMStates::WaitingSpread;
    }
}

void MM_Runner::NotifyOrderBookUpdate(uint64_t order_book_id, uint8_t update_type)
{
    Run(update_type == 1);
}

void MM_Runner::SetDone()
{
    auto self = shared_from_this();

    if (done_.load())
        return;

    state_ = MMStates::Done;
    done_.store(true);
    ticket_->GetSpotBook()->Unsubscribe(static_cast<std::shared_ptr<IOrderBookObserver>>(self));
    ticket_->GetFutureBook()->Unsubscribe(static_cast<std::shared_ptr<IOrderBookObserver>>(self));
}