
#include "StopOrder.hpp"

StopOrder::StopOrder(
    long StopOrderId,
    long OrderbookId,
    const std::string &Side,
    int Qty,
    int RuleType,
    double RuleValue,
    int Status,
    long accountID) : stop_order_id(StopOrderId), orderbook_id(OrderbookId), side(Side), qty(Qty),
                      rule_type(RuleType), rule_value(RuleValue), status(Status), account_id(accountID)
{
}

void StopOrder::NotifyOrderBookUpdate(uint64_t order_book_id, uint8_t change_type)
{
    if (status == 1) // is running
    {
        auto book = orderbook.lock();
        CheckRules();
    }
}

void StopOrder::CheckRules()
{
    auto book = orderbook.lock();
    // seans başlamadıysa çık
    if (((book->Product == 3 || book->Product == 1) && book->getState() != "VIOP_SUREKLI_MZYD")   // viop
        || (book->Product == 5 && book->getState() != "P_SUREKLI_ISLEM")) // hisse
        return;

    auto bid_ = book->Bid();
    auto ask_ = book->Ask();
    auto pc_ = book->GetPrevClose();
    auto change = ((bid_ - pc_) / pc_) * 100;
    std::cout << "ID: " << stop_order_id << " Ch: " << change << std::endl;
    if (side == "B" && change >= rule_value)
    {
        status = 3; // triggered
        OuchClient *ouch = nullptr;

        if (book->Product == 3 || book->Product == 1)
            ouch = account_->GetVIOPClient();
        else if (book->Product == 5)
            ouch = account_->GetPAYClient();

        if (!ouch)
        {
            app_logger->error("No OUCH client for product {} (stop order {}). Stop order canceled.",
                              book->Product, stop_order_id);
            status = 2; // canceled
            DSGateway::instance().send_object(shared_from_this());
            return;
        }

        std::string token = OrderTokenManager::GenerateToken('T', stop_order_id, 1, true);
        std::string algo_ref = side == "S" ? "V" : "SPD.STP.";
        u_int32_t price = book->ToInt(book->AdjustPriceToNearestTick(pc_ * 1.08));
        auto order = ouch->SendOrder(
            book->OrderBookID,
            0,
            qty,
            price,
            token,
            "B",
            book->Sym,
            algo_ref,
            0,
            book->PriceMultiplier(),
            book->ContractSize);
        DSGateway::instance().send_object(order);
        DSGateway::instance().send_object(shared_from_this());
        std::cout << "BUY " << pc_ << " , " << price << std::endl;
    }
    else if (side == "S" && change <= rule_value)
    {
        status = 3; // triggered
        OuchClient *ouch = nullptr;

        if (book->Product == 3 || book->Product == 1)
            ouch = account_->GetVIOPClient();
        else if (book->Product == 5)
            ouch = account_->GetPAYClient();

        if (!ouch)
        {
            app_logger->error("No OUCH client for product {} (stop order {}). Stop order canceled.",
                              book->Product, stop_order_id);
            status = 2; // canceled
            DSGateway::instance().send_object(shared_from_this());
            return;
        }

        std::string token = OrderTokenManager::GenerateToken('T', stop_order_id, 1, true);
        std::string algo_ref = side == "S" ? "V" : "SPD.STP.";
        u_int32_t price = book->ToInt(book->AdjustPriceToNearestTick(book->GetPrevClose() - book->GetPrevClose() * 0.08));

        auto order = ouch->SendOrder(
            book->OrderBookID,
            0,
            qty,
            price,
            token,
            "S",
            book->Sym,
            algo_ref,
            0,
            book->PriceMultiplier(),
            book->ContractSize);
 
        DSGateway::instance().send_object(order);
        DSGateway::instance().send_object(shared_from_this());
    }
}

void StopOrder::Start()
{
    orderbook = OrderBookStore::GetInstance().GetBookByID(orderbook_id);
    auto mybook = orderbook.lock();

    if (mybook)
    {
        mybook->Subscribe(shared_from_this());
        if (mybook->GetPrevClose() <= 0)
        {
            app_logger->error("Prev.Close price not found for related instrument {}.. Stop order canceled ({}). ", orderbook_id, stop_order_id);
            status = 2; // canceled
            DSGateway::instance().send_object(shared_from_this());
            return;
        }

        status = 1; // Set status to running
        app_logger->info("Stop Order started: ID {}, BookID {}, Side {}, Qty {}, RuleType {}, RuleValue {}, Status {}",
                          stop_order_id, orderbook_id, side, qty, rule_type, rule_value, status);
    }
    else
    {
        app_logger->error("Orderbook not found {}.. Stop order canceled ({}). ", orderbook_id, stop_order_id);
        status = 2; // canceled
        DSGateway::instance().send_object(shared_from_this());
        return;
    }

    auto self = shared_from_this();
    account_ = AccountManager::GetInstance().GetAccountById(account_id);
    if (!account_)
    {
        app_logger->error("Account not found for id:  {},  Stop order canceled ({}).", account_id, stop_order_id);
        status = 2; // canceled
        DSGateway::instance().send_object(shared_from_this());
        return;
    }

    OuchClient *ouch = nullptr;
    if (mybook->Product == 3 || mybook->Product == 1)
        ouch = account_->GetVIOPClient();
    else if (mybook->Product == 5)
        ouch = account_->GetPAYClient();

    if (!ouch)
    {
        app_logger->error("No OUCH client for product {} (account {}). Stop order canceled ({}).",
                          mybook->Product, account_id, stop_order_id);
        status = 2; // canceled
        DSGateway::instance().send_object(shared_from_this());
        return;
    }
}

void StopOrder::Cancel()
{
    status = 2; // canceled
    if (orderbook.lock())
    {
        orderbook.lock()->Unsubscribe(shared_from_this());
    }
}