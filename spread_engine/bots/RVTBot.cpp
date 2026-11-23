#include "RVTBot.h"

RVTBot::RVTBot()
{
}

RVTBot::~RVTBot()
{
}

void RVTBot::Create(const long id, const long account_id, const std::string &name, const std::string &owner, const std::string &parameter_str, const std::string &report_str)
{
    id_ = id;
    accountID_ = account_id;
    name_ = name;
    owner_ = owner;
    parameter_ = std::make_shared<rvt_parameter>(parameter_str);
    report_ = std::make_shared<rvt_report>(report_str);
}

void RVTBot::Update(const std::string &status, const std::string &parameter_str)
{
    std::unique_lock<std::shared_mutex> lock(_mutex);

    if (!status.empty())
    {
        if (status == BotStatusRequest::Cancel)
        {
            status_ = BotStatus::Canceled;

            left_order_book_->Unsubscribe(shared_from_this());
            right_order_book_->Unsubscribe(shared_from_this());

            if (last_left_order)
                account_->GetVIOPClient()->CancelOrderByToken(last_left_order->OrigOrderToken);
            if (last_right_order)
                account_->GetVIOPClient()->CancelOrderByToken(last_right_order->OrigOrderToken);

            last_left_order = nullptr;
            last_right_order = nullptr;
        }
        else if (status == BotStatusRequest::Pause)
        {
            status_ = BotStatus::Paused;
        }
        else if (status == BotStatusRequest::Resume)
        {
            status_ = BotStatus::Running;
        }
    }

    if (!parameter_str.empty())
        parameter_ = std::make_shared<rvt_parameter>(parameter_str);

    DSGateway::instance().send_object(shared_from_this());
}

long RVTBot::GetID() const
{
    return id_;
}

long RVTBot::GetAccountID() const
{
    return accountID_;
}

BotType RVTBot::GetType() const
{
    return BotType::RVT;
}

std::string RVTBot::GetName() const
{
    return name_;
}

std::string RVTBot::GetOwner() const
{
    return owner_;
}

std::string RVTBot::GetStatus() const
{
    return status_;
}

const std::shared_ptr<Account> &RVTBot::GetAccount() const
{
    return account_;
}

std::shared_ptr<rvt_parameter> RVTBot::GetParameter() const
{
    return parameter_;
}

std::shared_ptr<rvt_report> RVTBot::GetReport() const
{
    return report_;
}

void RVTBot::HandleAccepted(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    printf("order accepted: %s\n", order->OrderToken.c_str());
    DSGateway::instance().send_object(order);
}

void RVTBot::HandleCanceled(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    DSGateway::instance().send_object(order);
}

void RVTBot::HandleExecution(const OrderTokenInfo &tokinfo, const std::shared_ptr<exch_order> &order, const std::shared_ptr<exch_execution> &transaction)
{
    DSGateway::instance().send_object(order);
    DSGateway::instance().send_object(transaction);

    if (tokinfo.Market == 'L')
    {
        report_->set_left_cum_qty(report_->left_cum_qty() + transaction->Quantity);
        left_executions_.push_back(transaction);

        if (order->LeavesQty == 0)
            last_left_order = nullptr;
    }
    else if (tokinfo.Market == 'R')
    {
        report_->set_right_cum_qty(report_->right_cum_qty() + transaction->Quantity);
        right_executions_.push_back(transaction);

        if (order->LeavesQty == 0)
            last_right_order = nullptr;
    }

    CalcReport();
}

void RVTBot::HandleReplaced(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    DSGateway::instance().send_object(order);
}

void RVTBot::HandleReplaceRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    DSGateway::instance().send_object(order);
}

void RVTBot::HandleOrderRejected(const OrderTokenInfo tokinfo, std::shared_ptr<exch_order> order)
{
    app_logger->warn("RVTBot: Order Rejected for Bot ID: {}, Token: {}, Reason: {}", GetID(), order->OrderToken, order->Description);
}

void RVTBot::NotifyOrderBookUpdate(uint64_t order_book_id, uint8_t change_type)
{
    std::unique_lock<std::shared_mutex> lock(_mutex);

    if (status_ == BotStatus::Paused || status_ == BotStatus::Canceled || status_ == BotStatus::Done)
        return;

    if (last_left_order && last_left_order->LeavesQty > 0)
        return;

    if (last_right_order && last_right_order->LeavesQty > 0)
        return;

    if (left_order_book_->getState() != "VIOP_SUREKLI_MZYD" || right_order_book_->getState() != "VIOP_SUREKLI_MZYD")
    {
        //  std::cout << "!VIOP_SUREKLI_MZYD\n";
        return;
    }

    auto qty = parameter_->target_left_quantity();
    if (qty <= 0)
    {
        qty = parameter_->target_amount() / (left_order_book_->Bid() * left_order_book_->ContractSize);
    }
    auto remaining_left_qty = qty - report_->left_cum_qty();
    if (remaining_left_qty <= 0)
    {
        std::cout << "RVT Done\n";
        status_ = BotStatus::Done;
        left_order_book_->Unsubscribe(shared_from_this());
        right_order_book_->Unsubscribe(shared_from_this());
        DSGateway::instance().send_object(shared_from_this());
    }

    if (parameter_->side() == 0) // BUY
    {
        auto ratio = left_order_book_->Ask() / right_order_book_->Bid();

        if (ratio <= parameter_->target_ratio())
        {
            auto remaining_left_qty = qty - report_->left_cum_qty();

            if (left_order_book_->AskSize > 0 && right_order_book_->BidSize > 0)
            {
                auto left_trade_qty = std::min(left_order_book_->AskSize, remaining_left_qty);

                // Hedef toplam sağ miktarı hesapla
                auto target_total_right_qty = static_cast<long>(round((report_->left_cum_qty() + left_trade_qty) * parameter_->right_hedge_qty()));

                // Bu işlemde satılması gereken sağ miktar
                auto right_trade_qty = target_total_right_qty - report_->right_cum_qty();

                // Sağ tarafta yeterli likidite var mı kontrol et
                right_trade_qty = std::min(right_trade_qty, right_order_book_->BidSize);

                // Eğer sağ taraf yetersizse, sol tarafı da ona göre ayarla
                if (right_trade_qty <= 0)
                {
                    return; // Bu işlemi atla
                }

                // Sol tarafı sağ tarafa göre yeniden hesapla
                auto new_target_total_right = report_->right_cum_qty() + right_trade_qty;
                auto required_left_total = static_cast<long>(round(new_target_total_right / parameter_->right_hedge_qty()));
                left_trade_qty = required_left_total - report_->left_cum_qty();

                left_trade_qty = std::min(left_trade_qty, left_order_book_->AskSize);
                left_trade_qty = std::min(left_trade_qty, remaining_left_qty);

                if (left_trade_qty <= 0)
                {
                    return; // Bu işlemi atla
                }

                // Debug çıktısı
                printf("Left: %ld (Total: %ld), Right: %ld (Total: %ld), Current Ratio: %.3f\n",
                       left_trade_qty, report_->left_cum_qty() + left_trade_qty,
                       right_trade_qty, report_->right_cum_qty() + right_trade_qty,
                       (double)(report_->right_cum_qty() + right_trade_qty) / (report_->left_cum_qty() + left_trade_qty));

                // emirleri gönder...

                report_->set_trade_count(report_->trade_count() + 1);
                auto left_token = OrderTokenManager::GenerateBotToken('R', 'L', GetID(), report_->trade_count());
                auto right_token = OrderTokenManager::GenerateBotToken('R', 'R', GetID(), report_->trade_count());
                std::cout << "Left trade qty:" << left_trade_qty << std::endl;
                if (left_trade_qty > 0)
                {
                    last_left_order = account_->GetVIOPClient()->SendOrder(
                        left_order_book_->OrderBookID,
                        GetID(),
                        left_trade_qty,
                        left_order_book_->RawAsk(),
                        left_token, // token
                        "B",
                        left_order_book_->Sym,
                        "", // customer info
                        0,  // time in force
                        left_order_book_->PriceMultiplier(),
                        left_order_book_->ContractSize);
                }

                if (right_trade_qty > 0)
                {
                    last_right_order = account_->GetVIOPClient()->SendOrder(
                        right_order_book_->OrderBookID,
                        GetID(),
                        right_trade_qty,
                        right_order_book_->RawBid(),
                        right_token, // token
                        "S",
                        right_order_book_->Sym,
                        "", // customer info
                        0,  // time in force
                        right_order_book_->PriceMultiplier(),
                        right_order_book_->ContractSize);
                }
            }
        }
    }
    else
    {
        auto ratio = left_order_book_->Ask() / right_order_book_->Bid();
        // sell (sell herzaman right alir, left satar)

        if (ratio >= parameter_->target_ratio())
        {
            auto remaining_left_qty = qty - report_->left_cum_qty();

            if (left_order_book_->BidSize > 0 && right_order_book_->AskSize > 0)
            {
                auto left_trade_qty = std::min(left_order_book_->BidSize, remaining_left_qty);

                // Hedef toplam sağ miktarı hesapla
                auto target_total_right_qty = static_cast<long>(round((report_->left_cum_qty() + left_trade_qty) * parameter_->right_hedge_qty()));

                // Bu işlemde alınması gereken sağ miktar
                auto right_trade_qty = target_total_right_qty - report_->right_cum_qty();

                // Sağ tarafta yeterli likidite var mı kontrol et
                right_trade_qty = std::min(right_trade_qty, right_order_book_->AskSize);

                // Eğer sağ taraf yetersizse, bu işlemi atla
                if (right_trade_qty <= 0)
                {
                    return;
                }

                // Sol tarafı sağ tarafa göre yeniden hesapla
                auto new_target_total_right = report_->right_cum_qty() + right_trade_qty;
                auto required_left_total = static_cast<long>(round(new_target_total_right / parameter_->right_hedge_qty()));
                left_trade_qty = required_left_total - report_->left_cum_qty();

                left_trade_qty = std::min(left_trade_qty, left_order_book_->BidSize);
                left_trade_qty = std::min(left_trade_qty, remaining_left_qty);

                if (left_trade_qty <= 0)
                {
                    return;
                }

                // Debug çıktısı
                printf("SELL - Left: %ld (Total: %ld), Right: %ld (Total: %ld), Current Ratio: %.3f\n",
                       left_trade_qty, report_->left_cum_qty() + left_trade_qty,
                       right_trade_qty, report_->right_cum_qty() + right_trade_qty,
                       (double)(report_->right_cum_qty() + right_trade_qty) / (report_->left_cum_qty() + left_trade_qty));

                // emirleri gönder...
                report_->set_trade_count(report_->trade_count() + 1);
                auto left_token = OrderTokenManager::GenerateBotToken('R', 'L', GetID(), report_->trade_count());
                auto right_token = OrderTokenManager::GenerateBotToken('R', 'R', GetID(), report_->trade_count());

                if (left_trade_qty > 0)
                {
                    last_left_order = account_->GetVIOPClient()->SendOrder(
                        left_order_book_->OrderBookID,
                        GetID(),
                        left_trade_qty,
                        left_order_book_->RawBid(),
                        left_token, // token
                        "S",        // SELL
                        left_order_book_->Sym,
                        "", // customer info
                        0,  // time in force
                        left_order_book_->PriceMultiplier(),
                        left_order_book_->ContractSize);
                }

                if (right_trade_qty > 0)
                {
                    last_right_order = account_->GetVIOPClient()->SendOrder(
                        right_order_book_->OrderBookID,
                        GetID(),
                        right_trade_qty,
                        right_order_book_->RawAsk(),
                        right_token, // token
                        "B",         // BUY
                        right_order_book_->Sym,
                        "", // customer info
                        0,  // time in force
                        right_order_book_->PriceMultiplier(),
                        right_order_book_->ContractSize);
                }
            }
        }
    }
}

std::vector<uint8_t> RVTBot::serialize() const
{
    flatbuffers::FlatBufferBuilder builder;
    auto botOffset = spreadgw::CreateJob(
        builder,
        id_,
        builder.CreateString("RVT"),
        accountID_,
        builder.CreateString(owner_),
        builder.CreateString(name_),
        builder.CreateString(status_),                 // status
        builder.CreateString(parameter_->to_string()), // parameter
        builder.CreateString(report_->to_string()));   // report

    spreadgw::EnvelopeBuilder env_builder(builder);

    env_builder.add_timestamp(std::chrono::duration_cast<std::chrono::milliseconds>(
                                  std::chrono::system_clock::now().time_since_epoch())
                                  .count());
    env_builder.add_content_type(spreadgw::MessageContent_Job);
    env_builder.add_content(botOffset.Union());
    auto envelope_offset = env_builder.Finish();

    builder.Finish(envelope_offset);

    uint8_t *buf = builder.GetBufferPointer();
    size_t size = builder.GetSize();
    return std::vector<uint8_t>(buf, buf + size);
}

void RVTBot::CalcReport()
{
    auto total_avg_price = 0.0;
    for (const auto &execution : left_executions_)
        total_avg_price += (left_order_book_->ToDouble(execution->Price) * execution->Quantity);

    if (!left_executions_.empty())
        report_->set_avg_left_prc(total_avg_price / report_->left_cum_qty());

    total_avg_price = 0.0;
    for (const auto &execution : right_executions_)
        total_avg_price += (right_order_book_->ToDouble(execution->Price) * execution->Quantity);

    if (!right_executions_.empty())
        report_->set_avg_right_prc(total_avg_price / report_->right_cum_qty());

    report_->set_avg_ratio(report_->avg_left_prc() / report_->avg_right_prc());
    DSGateway::instance().send_object(shared_from_this());
}

void RVTBot::Start()
{
    auto lsym = parameter_->left_symbol();
    auto rsym = parameter_->right_symbol();

    left_order_book_ = OrderBookStore::GetInstance().GetBookBySymbol(lsym);
    right_order_book_ = OrderBookStore::GetInstance().GetBookBySymbol(rsym);

    account_ = AccountManager::GetInstance().GetAccountById(accountID_);
    if (!account_)
    {
        app_logger->error("Account not found for id:  {}", accountID_);
            return;
    }

    if (!account_->GetVIOPClient())
    {
        app_logger->error("RVTBot: VIOP OUCH client disabled for account {}", accountID_);
        return;
    }

    if (!left_order_book_)
    {
        app_logger->error("RVTBot: Left OrderBook not found for Symbol: {}", lsym);
        return;
    }

    if (!right_order_book_)
    {
        app_logger->error("RVTBot: Right OrderBook not found for Symbol: {}", rsym);
        return;
    }

    auto self = shared_from_this();

    left_order_book_->Subscribe(static_cast<std::shared_ptr<IOrderBookObserver>>(self));
    right_order_book_->Subscribe(static_cast<std::shared_ptr<IOrderBookObserver>>(self));

    BotStore::Instance().AddBot(self);

    status_ = BotStatus::Running;

    DSGateway::instance().send_object(self);
}

void RVTBot::Stop()
{
    auto self = shared_from_this();

    left_order_book_->Unsubscribe(static_cast<std::shared_ptr<IOrderBookObserver>>(self));
    right_order_book_->Unsubscribe(static_cast<std::shared_ptr<IOrderBookObserver>>(self));

    status_ = BotStatus::Stopped;

    BotStore::Instance().RemoveBot(GetID());
    DSGateway::instance().send_object(self);
}

void RVTBot::HandleBookStateChanged(int64_t bookID, const std::string &newState)
{
    if (left_order_book_->OrderBookID == bookID || right_order_book_->OrderBookID == bookID)
    {
        if (newState != "VIOP_SUREKLI_MZYD")
        {
            status_ = BotStatus::Canceled;
            DSGateway::instance().send_object(shared_from_this());
        }
    }
}