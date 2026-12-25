
#include "OuchClient.hpp"
#include "SoupMessages.hpp"
#include <iostream>
#include <assert.h>
#include <arpa/inet.h>
#include <sys/epoll.h>
#include <cstring>
#include <netinet/tcp.h>
#include <sys/ioctl.h>
#include "OMOrderAccepted.hpp"
#include "OMOrderRejected.hpp"
#include "OMOrderReplaced.hpp"
#include "OMOrderCanceled.hpp"
#include "OMOrderExecuted.hpp"

#include "spreads/ticket_store.hpp"
#include "sequence_map.hpp"
#include "OrderBookStore.hpp"
#include <rte_ethdev.h>
#include <rte_mbuf.h>
#include <rte_ether.h>
#include <rte_ip.h>
#include <rte_udp.h>
#include <rte_spinlock.h>
#include <rte_flow.h>
#include "sp_common.hpp"

#include "bots/BotStore.hpp"

OuchClient::OuchClient(
    uint8_t core_id,
    int64_t account_id,
    std::string client_name,
    std::string host,
    int port,
    std::string user_name,
    std::string password,
    std::string account_no,
    std::string afk,
    uint8_t client_category,
    bool is_derivative,
    ReadMode mode) 
    : _cpu_core(core_id),
      _account_id(account_id),
      ClientName(client_name),
      RemoteAddress(host),
      Port(port),
      UserName(user_name),
      Password(password),
      AccountNo(account_no),
      AFK(afk),
      ClientCategory(client_category),
      _stopped(true),
      _completed(false), _connected(false), _login_sent(false),
      _socket(-1), _epfd(-1),
      _is_derivative(is_derivative),
        _read_mode(mode)
{
    logger = std::make_unique<Logger>(client_name, false);
    binary_logger = std::make_unique<BinaryLogger>(client_name);

    std::string dateStr = getCurrentDate_yyMMdd();

    std::string fileName = "/etc/spread_engine/seq/" + user_name + (is_derivative ? "_derivative_" : "_stock_") + dateStr + ".seq";
    sequence = std::make_unique<sequence_map>(fileName.c_str());

    _channel = _is_derivative ? "V" : "S";
}

OuchClient::~OuchClient()
{
    Stop();
}

bool OuchClient::Start()
{
    if (!_stopped.exchange(false))
    {
        return false; // Already started
    }
    _completed = false;
    _connected.exchange(false);
    _login_sent = false;
    _socket = -1;
    _epfd = -1;
    replace_requests.reserve(10000);
    _reader_running = true;

    if (_read_mode == ReadMode::NORMAL_SOCKET)
    {
        _reader_thread = std::thread(&OuchClient::ReaderLoop, this);
    }

    logger->info("{} - Starting connection to {}:{}", ClientName, RemoteAddress, Port);
    // _parser_thread = std::thread(&OuchClient::ParserLoop, this);
    _channel = _is_derivative ? "V" : "S";
    return true;
}


void OuchClient::ReaderLoop()
{
    cpu_set_t cpuset;
    CPU_ZERO(&cpuset);
    CPU_SET(_cpu_core, &cpuset);
    pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &cpuset);
    
    logger->info("{} - ReaderLoop started on core {}", ClientName, _cpu_core);
    
    uint8_t temp_buf[8192];

    while (_reader_running && !_completed.load())
    {
        if (!_connected.load() || _socket < 0)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }

        int bytes = recv(_socket, temp_buf, sizeof(temp_buf), MSG_DONTWAIT);

        if (bytes > 0)
        {
            if (!_ring_buffer.write(temp_buf, bytes))
            {
                logger->error("Ring buffer overflow! bytes: {}", bytes);
                // Buffer doldu - connection'ı reset et
                _connected.store(false);
                _completed = true;
                break;
            }
            ProcessBuffer();
        }
        else if (bytes == 0)
        {
            // Connection closed
            logger->warn("{} - Connection closed by server", ClientName);
            _connected.store(false);
            _completed = true;
            break;
        }
        else
        {
            // Error
            if (errno == EAGAIN || errno == EWOULDBLOCK)
            {
                _mm_pause();
                // Non-blocking socket, data yok
                // std::this_thread::sleep_for(std::chrono::microseconds(1));
               continue;
            }
            else
            {
                logger->error("{} - recv error: {}", ClientName, strerror(errno));
                _connected.store(false);
                _completed = true;
                break;
            }
        }
    }

    logger->info("{} - ReaderLoop stopped", ClientName);
}


void OuchClient::ProcessBuffer()
{
    // Ring buffer'dan mevcut tüm mesajları işle
    while (true)
    {
        // Önce 2-byte length okumayı dene
        if (_ring_buffer.size() < 2)
            return; // Yeterli data yok
        
        // Length'i peek et (consume etme)
        uint8_t len_bytes[2];
        if (!_ring_buffer.peek(len_bytes, 2))
            return;
       
        uint16_t msg_len = (len_bytes[0] << 8) | len_bytes[1];
        
        // Tam mesaj buffer'da var mı?
        if (_ring_buffer.size() < msg_len + 2)
            return; // Partial message, sonraki data'yı bekle
        
        // Mesajı oku (length + payload)
        std::vector<uint8_t> msg(msg_len + 2);
        _ring_buffer.peek(msg.data(), msg_len + 2);
        _ring_buffer.consume(msg_len + 2);
        
        // İşle
        ProcessSingleMessage(std::span<const uint8_t>(msg.data(), msg.size()));
    }
}

void OuchClient::ProcessSingleMessage(std::span<const uint8_t> msgData)
{
    if (msgData.empty())
        return;

    // parserdan buraya gelirken len zaten kontrol ediliyordu..
    // raw socketten gelirken parse edilmemiş datayı alıyoruz.. 2 byte len var başında..

    uint16_t msgLen = (msgData[0] << 8) | msgData[1];
    if (msgData.size() < msgLen + 2)
    {
        logger->error("small packet received..");
        return;
    }
    char msg_type = static_cast<char>(msgData[2]);
    std::span<const uint8_t> payload = msgData.subspan(3);
    binary_logger->log(Direction::IN, msgData.subspan(2).data(), msgLen);
    ProcessMessage(msg_type, payload);
}

void OuchClient::SendAsync(const std::vector<uint8_t> &data)
{
    if (!_connected.load()) //|| !_ring)
        return;
    SendDataUnsequenced(data);
}

void OuchClient::Run()
{
    if (_completed.load() || _stopped.load())
        return;

    try
    {
        if (_socket == -1)
        {
            InitializeConnection();
            return;
        }

        if (!_connected.load())
        {
            CheckConnection();
            return;
        }

        if (!_login_sent.load())
        {
            SendLogin();
            return;
        }

       if (_read_mode == ReadMode::RAW_SOCKET)
        {
            read_data_lazy(); // Socket bufferi boşalt zaten raw data geliyor
        }
    }
    catch (const std::exception &e)
    {
        logger->error("Exception in Run(): {}", e.what());
        _completed = true;
        CleanupConnection();
    }
}

void OuchClient::read_data_lazy()
{
    // burası sadece socket bufferi boşaltmak için.. data EnqueueRawPacket ile geliyor..
    if (!_connected.load() || _socket < 0)
        return;
    uint8_t tmp[4096];

    int bytes = recv(_socket, tmp, sizeof(tmp), 0);
}

void OuchClient::InitializeConnection()
{
    logger->info("Initializing connection...");

    // Create socket
    _socket = socket(AF_INET, SOCK_STREAM, 0);
    if (_socket < 0)
    {
        logger->error("Failed to create socket: " + std::string(strerror(errno)));
        _completed = true;
        return;
    }

    // Configure socket
    int on = 1;
    int rcvbuf = 50000000;
    setsockopt(_socket, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));
    setsockopt(_socket, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
    setsockopt(_socket, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));
    ioctl(_socket, FIONBIO, &on); // Non-blocking

    // Create epoll
    _epfd = epoll_create(MAX_EVENTS);
    if (_epfd < 0)
    {
        logger->error("Failed to create epoll: {}", strerror(errno));
        CleanupConnection();
        _completed = true;
        return;
    }

    // Prepare server address
    struct sockaddr_in server_addr{};
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(Port);

    if (inet_pton(AF_INET, RemoteAddress.c_str(), &server_addr.sin_addr) <= 0)
    {
        logger->error("Invalid address: {}", RemoteAddress);
        CleanupConnection();
        _completed = true;
        return;
    }

    // Add socket to epoll for connection monitoring
    struct epoll_event ev;
    ev.events = EPOLLOUT | EPOLLERR;
    ev.data.fd = _socket;

    if (epoll_ctl(_epfd, EPOLL_CTL_ADD, _socket, &ev) < 0)
    {
        logger->error("Failed to add socket to epoll: {}", strerror(errno));
        CleanupConnection();
        _completed = true;
        return;
    }

    // Start non-blocking connect
    int connect_result = connect(_socket, (struct sockaddr *)&server_addr, sizeof(server_addr));

    if (connect_result == 0)
    {
        // Connected immediately (rare)
        _connected = true;
        logger->info("Connected immediately");

        // Update epoll for reading
        ev.events = EPOLLIN | EPOLLERR;
        epoll_ctl(_epfd, EPOLL_CTL_MOD, _socket, &ev);
    }
    else if (errno == EINPROGRESS)
    {
        // Normal non-blocking connect in progress
        _connected.exchange(false);
        _deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(3000);
        logger->info("Connection in progress...");
    }
    else
    {
        logger->error("Connect failed: {}", strerror(errno));
        CleanupConnection();
        _completed = true;
    }
}
void OuchClient::CheckConnection()
{
    // Check timeout
    if (std::chrono::steady_clock::now() > _deadline)
    {
        logger->error("Connection timeout");
        CleanupConnection();
        _completed = true;
        return;
    }

    // Non-blocking epoll check
    struct epoll_event events[1];
    int nfds = epoll_wait(_epfd, events, 1, 0); // 0 timeout

    if (nfds > 0)
    {
        if (events[0].events & EPOLLOUT)
        {
            // Socket is writable - connection may be complete
            int socket_error = 0;
            socklen_t len = sizeof(socket_error);

            if (getsockopt(_socket, SOL_SOCKET, SO_ERROR, &socket_error, &len) == 0 && socket_error == 0)
            {
                // Connection successful
                _connected = true;
                _last_hb_sent = std::chrono::steady_clock::now();
                logger->info("Connection established");

                // Update epoll for reading
                struct epoll_event ev;
                ev.events = EPOLLIN | EPOLLERR;
                ev.data.fd = _socket;
                epoll_ctl(_epfd, EPOLL_CTL_MOD, _socket, &ev);
            }
            else
            {
                logger->error("Connection failed: {}", strerror(socket_error));
                CleanupConnection();
                _completed = true;
            }
        }
        else if (events[0].events & EPOLLERR)
        {
            _connected.exchange(false);

            logger->error("Socket error during connection");
            CleanupConnection();
            _completed = true;
        }
    }
    else if (nfds < 0 && errno != EINTR)
    {
        logger->error("Epoll error: {}", strerror(errno));
        CleanupConnection();
        _completed = true;
    }
}

void OuchClient::SendLogin()
{
    // Check if socket is writable - non-blocking
    fd_set writefds;
    FD_ZERO(&writefds);
    FD_SET(_socket, &writefds);
    struct timeval tv = {0, 0}; // No timeout

    int ret = select(_socket + 1, NULL, &writefds, NULL, &tv);
    if (ret > 0 && FD_ISSET(_socket, &writefds))
    {
        // SoupBinTCP login'deki alan "almak istedigim ILK mesajin sira numarasi".
        // sequence->current() ise "bugun kac sequenced mesaj isledim", yani son
        // alinanin numarasi. Bire bir gonderilirse son mesaj tekrar geliyor,
        // sayac bir ileri kayiyor ve bir sonraki restart'ta gercek bir mesaj
        // atlaniyordu. Karsilastirma icin: GlimpseClient ilk mesaji istemek
        // uzere 1 gonderiyor.
        auto loginPacket = CreateLoginRequest(sequence->current() + 1);
        int sent = send(_socket, loginPacket.data(), loginPacket.size(), 0);

        if (sent == (int)loginPacket.size())
        {
            _login_sent = true;
            logger->info("Login request sent");
        }
        else if (sent < 0 && errno != EAGAIN && errno != EWOULDBLOCK)
        {
            _connected.exchange(false);
            logger->error("Login send failed: {}", strerror(errno));
            _completed = true;
            CleanupConnection();
        }
        // EAGAIN case: try again in next Run() call
    }
}

void OuchClient::ProcessMessage(char msg_type, std::span<const uint8_t> payload)
{
    try
    {
        switch (msg_type)
        {
        case 'A':
            ParseLoginAccept(payload);
            break;
        case 'J':
            ParseLoginReject(payload);
            break;
        case 'H':
        {
            auto now = std::chrono::steady_clock::now();

            _prev_hb_received = now;
            _last_hb_received = now;
            break;
        }
        case 'Z':
            ParseEndOfSession(payload);
            break;
        case 'S':
            sequence->increment();
            ParseSequencedMessage(payload);
            break;
        case 'U':
            ParseUnSequencedMessage(payload);
            break;
        default:
            logger->warn("Unknown message type: {} ", msg_type);
            break;
        }
    }
    catch (const std::exception &e)
    {
        logger->error("Error parsing message type {} : {}", std::string(1, msg_type), e.what());
    }
}

void OuchClient::ParseLoginAccept(std::span<const uint8_t> msg)
{
    if (msg.size() < 30)
        return; // session(10) + sequence(20)

    // Read session (10 bytes)
    _session = std::string(reinterpret_cast<const char *>(msg.data()), 10);
    _session.erase(_session.find_last_not_of(' ') + 1);

    // Read sequence number (20 bytes)
    std::string seq_str(reinterpret_cast<const char *>(msg.data() + 10), 20);
    seq_str.erase(seq_str.find_last_not_of(' ') + 1);

    //_last_seq_num = std::stoul(seq_str);

    // Sunucunun bildirdigi sira numarasi ile bizim saydigimizi karsilastir:
    // .seq dosyasi kaybolmus ya da kaymissa tek isaret bu.
    uint64_t server_seq = 0;
    try
    {
        if (!seq_str.empty())
            server_seq = std::stoull(seq_str);
    }
    catch (const std::exception &)
    {
        server_seq = 0;
    }

    _login_accepted.store(true, std::memory_order_relaxed);
    _last_seq_msg_ns.store(std::chrono::duration_cast<std::chrono::nanoseconds>(
                               std::chrono::steady_clock::now().time_since_epoch())
                               .count(),
                           std::memory_order_relaxed);

    logger->info("Login accepted. Session: {}, LocalSeq: {}, ServerSeq: {}",
                 _session, sequence->current(), server_seq);
}

void OuchClient::ParseLoginReject(std::span<const uint8_t> msg)
{
    if (!msg.empty())
    {
        char reason = static_cast<char>(msg[0]);
        logger->warn("Login rejected. Reason: {}", reason);
    }
    _completed = true;
}

void OuchClient::ParseEndOfSession(std::span<const uint8_t> msg)
{
    logger->info("End of session received");
    _completed = true;
}

std::shared_ptr<exch_order> OuchClient::UpdateToken(const std::string &prev_token, const std::string &new_token)
{
    std::lock_guard<std::mutex> lk(orders_mutex_);
    auto it = exch_orders.find(prev_token);
    if (it != exch_orders.end())
    {
        auto order_ptr = it->second;
        exch_orders.erase(it);
        exch_orders[new_token] = order_ptr;
        order_ptr->OrderToken = new_token;
        return order_ptr;
    }
    return nullptr;
}

void OuchClient::HandleOrderAccepted(const OMOrderAccepted &msg)
{
    std::shared_ptr<exch_order> order;
    {
        std::lock_guard<std::mutex> lk(orders_mutex_);
        auto it = exch_orders.find(msg.OrderToken);
        if (it != exch_orders.end())
            order = it->second;
    }
    if (order)
    {
        auto token_info = OrderTokenManager::ParseToken(msg.OrderToken);
        if (!token_info.IsManual)
        {
            if (token_info.JobType == 'B')
            {
                auto ticket = TicketStore::Instance().GetTicket(token_info.TicketID);
                if (ticket)
                {
                    auto runner = ticket->GetRunner();
                    if (runner)
                    {
                        order->OrderID = msg.OrderID;
                        order->Price = msg.Price;
                        order->TimeInForce = msg.TimeInForce;
                        order->OrderState = msg.OrderState;
                        order->TimeStamp = msg.TimeStamp;
                        order->OrderStatus = "N";
                        runner->HandleAccepted(token_info, order);
                    }
                    else
                    {
                        logger->warn("No runner found for ticket ID: {}", token_info.TicketID);
                    }
                }
                else
                {
                    logger->warn("Ticket not found for ID: {}", token_info.TicketID);
                }
            }
            else
            {
                auto bot = BotStore::Instance().GetBot(token_info.TicketID);
                if (bot)
                {
                    order->OrderID = msg.OrderID;
                    order->Price = msg.Price;
                    order->TimeInForce = msg.TimeInForce;
                    order->OrderState = msg.OrderState;
                    order->TimeStamp = msg.TimeStamp;
                    order->OrderStatus = "N";
                    bot->HandleAccepted(token_info, order);
                }
            }
        }
        else // manual order
        {
            order->OrderID = msg.OrderID;
            order->Price = msg.Price;
            order->TimeInForce = msg.TimeInForce;
            order->OrderState = msg.OrderState;
            order->TimeStamp = msg.TimeStamp;
            order->OrderStatus = "N";
        }
        logger->info("Order accepted: {}, ID: {}", msg.OrderToken, msg.OrderID);
        DSGateway::instance().send_object(order);
    }
    else
    {
        logger->error("[ERROR] Order not found in exch_orders for token: {}", msg.OrderToken);
    }
}

void OuchClient::HandleOrderReplaced(const OMOrderReplaced &msg)
{
    auto token_info = OrderTokenManager::ParseToken(msg.ReplacementOrderToken);
    logger->info("Order replaced: {}, Previous: {}", msg.ReplacementOrderToken, msg.PreviousOrderToken);
    //   auto rep_req = replace_requests.find(msg.ReplacementOrderToken);
    //   if (rep_req != replace_requests.end())

    auto order = UpdateToken(msg.PreviousOrderToken, msg.ReplacementOrderToken);
    if (order)
    {
        int64_t total_qty = 0;
        // Kilit yalnızca kaydı silerken tutulur. Aşağıdaki HandleReplaced içinden bot yeni bir Replace
        // gönderebilir; ReplaceOrder aynı kilidi alır (kilit açık kalırsa bu thread kendini kilitler).
        {
            std::lock_guard<std::mutex> lk(rep_token_mtx_);
            auto rep_req = replace_requests.find(msg.ReplacementOrderToken);
            if (rep_req != replace_requests.end())
            {
                total_qty = rep_req->second.Quantity;
                replace_requests.erase(rep_req);
            }
        }

        // Bizim istediğimiz toplam miktar esas alınır; msg.Quantity'nin toplam mı kalan mı olduğu
        // doğrulanmadı. İstek kaydı yoksa (restart sonrası replay) miktara dokunulmaz.
        const bool filled = total_qty > 0 && order->ApplyReplacedQuantity(total_qty);
        order->Price = msg.Price;
        order->TimeInForce = msg.TimeInForce;
        order->OrderState = msg.OrderState;
        order->TimeStamp = msg.TimeStamp;

        if (!token_info.IsManual)
        {
            if (token_info.JobType == 'B')
            {
                auto ticket = TicketStore::Instance().GetTicket(token_info.TicketID);
                if (ticket)
                {
                    //  std::cout << "Rep Order : Ticket found for ID: " << token_info.TicketID << std::endl;
                    auto runner = ticket->GetRunner();
                    if (runner)
                    {
                        //  std::cout << "Rep Order : Runner found for ticket ID: " << token_info.TicketID << std::endl;
                        runner->HandleReplaced(token_info, order);
                    }
                    else
                    {
                        logger->warn("No runner found for ticket ID: {}", token_info.TicketID);
                    }
                }
            }
            else
            {
                auto bot = BotStore::Instance().GetBot(token_info.TicketID);
                if (bot)
                {
                    bot->HandleReplaced(token_info, order);
                }
            }
        }

        DSGateway::instance().send_object(order);
        if (filled)
            RetireOrder(msg.ReplacementOrderToken);
    }
    else
    {
        logger->error("[ERROR] Replaced Order not found in exch_orders for token: {}", msg.PreviousOrderToken);
    }
}

void OuchClient::HandleOrderExecuted(const OMOrderExecuted &msg)
{
    auto token_info = OrderTokenManager::ParseToken(msg.OrderToken);
    if (!token_info.IsManual)
    {
        if (token_info.JobType == 'B')
        {
            auto ticket = TicketStore::Instance().GetTicket(token_info.TicketID);
            if (ticket)
            {
                auto runner = ticket->GetRunner();
                if (runner)
                {
                    std::shared_ptr<exch_order> order;
                    {
                        std::lock_guard<std::mutex> lk(orders_mutex_);
                        auto it = exch_orders.find(msg.OrderToken);
                        if (it != exch_orders.end())
                            order = it->second;
                    }
                    if (order)
                    {
                        auto transaction = std::make_shared<exch_execution>(
                            msg.OrderToken,
                            order->OrderID,
                            ticket->GetAccountID(),
                            token_info.TicketID,
                            ticket->GetPairID(),
                            msg.OrderBookID,
                            order->Symbol,
                            msg.TradeQuantity,
                            msg.TradePrice, /// order->PriceMultiplier,
                            msg.MatchID,
                            msg.TimeStamp,
                            order->Side,
                            std::string(1, token_info.Market),
                            order->ContractSize);
                           // std::cout << "Execution received for order: " << msg.OrderToken << ", TradeQty: " << msg.TradeQuantity << ", MatchID: " << msg.MatchID << ", TradePrice: " << msg.TradePrice << std::endl;
                        // Order already exists, update it
                        order->AddExecution(transaction);

                        runner->HandleExecution(token_info, order, transaction);

                        DSGateway::instance().send_object(transaction);
                        DSGateway::instance().send_object(order);

                        if (order->LeavesQty == 0)
                            RetireOrder(msg.OrderToken);
                    }
                    else
                    {
                        HandleOrphanExecution(token_info, msg);
                    }
                }
                else
                {
                    HandleOrphanExecution(token_info, msg);
                }
            }
            else
            {
                HandleOrphanExecution(token_info, msg);
            }
        }
        else
        {
            auto bot = BotStore::Instance().GetBot(token_info.TicketID);
            if (bot)
            {
                std::shared_ptr<exch_order> order;
                {
                    std::lock_guard<std::mutex> lk(orders_mutex_);
                    auto it = exch_orders.find(msg.OrderToken);
                    if (it != exch_orders.end())
                        order = it->second;
                }
                if (order)
                {
                    auto transaction = std::make_shared<exch_execution>(
                        msg.OrderToken,
                        order->OrderID,
                        bot->GetAccountID(),
                        token_info.TicketID,
                        0,
                        msg.OrderBookID,
                        order->Symbol,
                        msg.TradeQuantity,
                        msg.TradePrice, /// order->PriceMultiplier,
                        msg.MatchID,
                        msg.TimeStamp,
                        order->Side,
                        std::string(1, token_info.Market),
                        order->ContractSize);

                    // Order already exists, update it
                    order->AddExecution(transaction);
                    bot->HandleExecution(token_info, order, transaction);
                    DSGateway::instance().send_object(transaction);
                    DSGateway::instance().send_object(order);

                    if (order->LeavesQty == 0)
                        RetireOrder(msg.OrderToken);
                }
                else
                {
                    HandleOrphanExecution(token_info, msg);
                }
            }
            else
            {
                HandleOrphanExecution(token_info, msg);
            }
        }
    }
    else
    {
        logger->info("Manual order executed: {}", msg.OrderToken);
        std::shared_ptr<exch_order> order;
        {
            std::lock_guard<std::mutex> lk(orders_mutex_);
            auto it = exch_orders.find(msg.OrderToken);
            if (it != exch_orders.end())
                order = it->second;
        }
        if (order)
        {
            auto transaction = std::make_shared<exch_execution>(
                msg.OrderToken,
                order->OrderID,
                _account_id,
                token_info.TicketID,
                token_info.PairID,
                msg.OrderBookID,
                order->Symbol,
                msg.TradeQuantity,
                msg.TradePrice, /// order->PriceMultiplier,
                msg.MatchID,
                msg.TimeStamp,
                order->Side,
                std::string(1, token_info.Market),
                order->ContractSize);

            order->AddExecution(transaction);
            DSGateway::instance().send_object(transaction);
            DSGateway::instance().send_object(order);

            if (order->LeavesQty == 0)
                RetireOrder(msg.OrderToken);
        }
        else
        {
            logger->info("[ERROR] Order not found in exch_orders for token: {}", msg.OrderToken);
        }
    }
}

void OuchClient::HandleOrphanExecution(const OrderTokenInfo &token, const OMOrderExecuted &msg)
{
    std::shared_ptr<exch_order> order;
    {
        std::lock_guard<std::mutex> lk(orders_mutex_);
        auto it = exch_orders.find(msg.OrderToken);
        if (it != exch_orders.end())
            order = it->second;
    }
    if (!order)
    {
        // Gerçekleşme mesajında taraf (B/S) yok; emir bilinmeden işlem üretilemez.
        logger->error("Orphan execution NOT forwarded, order unknown: {}, OrderBookID: {}, Quantity: {}, Price: {}, MatchID: {}",
                      msg.OrderToken, msg.OrderBookID, msg.TradeQuantity, msg.TradePrice, msg.MatchID);
        return;
    }

    auto transaction = std::make_shared<exch_execution>(
        msg.OrderToken,
        order->OrderID,
        _account_id,
        token.TicketID,
        0, // pair bilinmiyor: yalnızca sembol pozisyonuna işlenir
        msg.OrderBookID,
        order->Symbol,
        msg.TradeQuantity,
        msg.TradePrice,
        msg.MatchID,
        msg.TimeStamp,
        order->Side,
        std::string(1, token.Market),
        order->ContractSize);

    if (!order->AddExecution(transaction))
        return; // tekrar (replay)

    logger->warn("Orphan execution (no ticket/bot {}) forwarded to gateway: {}, {} {}, Quantity: {}, Price: {}, MatchID: {}",
                 token.TicketID, msg.OrderToken, order->Side, order->Symbol, msg.TradeQuantity, msg.TradePrice, msg.MatchID);
    DSGateway::instance().send_object(transaction);
    DSGateway::instance().send_object(order);

    if (order->LeavesQty == 0)
        RetireOrder(msg.OrderToken);
}

/*
void OuchClient::HandleOrderRejected(const OMOrderRejected &msg)
{
    auto token_info = OrderTokenManager::ParseToken(msg.OrderToken);
    if (!token_info.IsManual)
    {
        auto ticket = TicketStore::Instance().GetTicket(token_info.TicketID);
        if (ticket)
        {
            auto runner = ticket->GetRunner();
            if (runner)
            {
                auto it = exch_orders.find(msg.OrderToken);
                if (it != exch_orders.end())
                {
                    it->second->OrderStatus = "R"; // Mark as rejected
                    it->second->CancelReason = msg.RejectCode;
                    runner->HandleOrderRejected(token_info, it->second);
                    logger->warn("Order rejected: {}, Code: {}", msg.OrderToken, msg.RejectCode);
                    DSGateway::instance().send_object(it->second);
                    // std::cout << "[WARN] Order rejected: " << msg.OrderToken << ", Code: " << msg.RejectCode << std::endl;
                }
                else
                {
                    std::lock_guard<std::mutex> lk(rep_token_mtx_);
                    auto rep_req = replace_requests.find(msg.OrderToken);
                    if (rep_req != replace_requests.end())
                    {
                        logger->warn("Replace rejected: {}, Code: {}", msg.OrderToken, msg.RejectCode);
                        // std::cout << "[WARN] Replace rejected: " << msg.OrderToken << ", Code: " << msg.RejectCode << std::endl;
                        // std::lock_guard<std::mutex> lk(ord_token_mtx_);
                        auto it = exch_orders.find(rep_req->second);
                        if (it != exch_orders.end())
                        {
                            runner->HandleReplaceRejected(token_info, it->second);
                        }
                        else
                            std::cout << "[WARN] Replace reject received but order not found!";
                        replace_requests.erase(msg.OrderToken);
                    }
                    else
                    {
                        logger->warn("Replace rejected but request not found for token: {}", msg.OrderToken);
                        std::cout << "[WARN] Replace rejected but request not found!";
                    }
                }
            }
            else
            {
                //  Trace("No runner found for ticket ID: " + std::to_string(token_info.TicketID));
                logger->warn("No runner found for ticket ID: {}", token_info.TicketID);
            }
        }
    }
    else
    {
        // Manual order rejection
        if (exch_orders.find(msg.OrderToken) != exch_orders.end())
        {
            std::cout << "Manual order rejected message received: " << msg.OrderToken << ", Code: " << msg.RejectCode << std::endl;
            auto &order = exch_orders[msg.OrderToken];
            order->OrderStatus = "R"; // Mark as rejected
            order->CancelReason = msg.RejectCode;
            DSGateway::instance().send_object(order);
            logger->warn("Manual order rejected: {}, Code: {}", msg.OrderToken, msg.RejectCode);
        }
        else
        {
            logger->warn("Manual order rejected but not found: {}", msg.OrderToken);
        }
    }
}
*/

// -420395: Short Sell < Last traded price, -420613: Short Sell price < Last traded price + 1 tick
// (neutral/falling market). Her iki durumda da "son işlem fiyatı + 1 tick" hedefi her iki kuralı
// da sağlar, bu yüzden piyasa yönünü (rising/falling) ayrıca izlemeye gerek yok.
std::optional<uint32_t> OuchClient::TryGetShortSellRepriceTarget(const std::string &orig_token, uint32_t order_book_id, int32_t reject_code)
{
    if (reject_code != REJ_SHORTSELL_LAST_PRICE && reject_code != REJ_SHORTSELL_UPTICK)
        return std::nullopt;

    int &attempts = reprice_retry_count_[orig_token];
    if (attempts >= SHORTSELL_REPRICE_MAX_ATTEMPTS)
        return std::nullopt;

    auto ob = OrderBookStore::GetInstance().GetBookByID(order_book_id);
    if (!ob)
        return std::nullopt;

    uint32_t last_trade = ob->GetLastTradePrice();
    if (last_trade == 0) // Bu kitapta henüz execution görülmedi, güvenli bir hedef hesaplanamaz
        return std::nullopt;

    double last_trade_dbl = ob->ToDouble(last_trade);
    double tick = ob->GetPriceStep(last_trade_dbl);
    uint32_t new_price = ob->ToInt(last_trade_dbl + tick);

    ++attempts;
    return new_price;
}

std::string OuchClient::GenerateRetryToken(const OrderTokenInfo &info)
{
    if (info.IsManual)
        return OrderTokenManager::GenerateToken(info.Market, 0, 0, true, info.PairID);

    // Runner/bot'un kendi order_no sayaçlarıyla çakışma ihtimalini azaltmak için sabit bir ofset eklenir.
    if (info.JobType == 'B')
        return OrderTokenManager::GenerateToken(info.Market, info.TicketID, (info.OrderNo + 5000) % 10000, false);

    return OrderTokenManager::GenerateBotToken(info.JobType, info.Market, info.TicketID, (info.OrderNo + 0x5000) % 0x10000);
}

void OuchClient::ResendOrderWithNewPrice(std::shared_ptr<exch_order> order, const std::string &new_token, uint32_t new_price)
{
    std::string old_token = order->OrderToken;

    SMEnterOrder ouch_req;
    ouch_req.OrderToken = new_token;
    ouch_req.OrderBookID = order->OrderBookID;
    ouch_req.Side = order->WireSide;
    ouch_req.Quantity = order->Quantity;
    ouch_req.Price = new_price;
    ouch_req.TimeInForce = static_cast<uint8_t>(order->TimeInForce);
    ouch_req.CustomerInfo = order->AlgoRef;
    ouch_req.Client_Account = _is_derivative ? AccountNo : AFK;
    ouch_req.ExchangeInfo = !_is_derivative ? AccountNo : "";
    ouch_req.DisplayQuantity = 0;
    ouch_req.ClientCategory = _is_derivative ? 0 : ClientCategory;
    ouch_req.OffHours = 0;

    order->Price = new_price;
    order->LeavesQty = order->Quantity;
    order->OrderStatus = "P";

    UpdateToken(old_token, new_token);

    uint8_t send_buffer[SMEnterOrder::TotalSize];
    ouch_req.WriteToWithHeader(std::span(send_buffer, SMEnterOrder::TotalSize));
    SendPacketDirect(send_buffer, SMEnterOrder::TotalSize);
    logger->info("Short sell reprice retry sent: {} -> {}, New Price: {}", old_token, new_token, new_price);
    DSGateway::instance().send_object(order);
}

void OuchClient::HandleNewOrderRejected(OrderTokenInfo token, std::shared_ptr<exch_order> order, int32_t reject_code)
{
    auto retry_price = TryGetShortSellRepriceTarget(order->OrigOrderToken, order->OrderBookID, reject_code);
    if (retry_price)
    {
        auto retry_token = GenerateRetryToken(token);
        ResendOrderWithNewPrice(order, retry_token, *retry_price);
        return;
    }

    order->OrderStatus = "R"; // Mark as rejected
    order->CancelReason = reject_code;
    order->LeavesQty = 0; // Set leaves quantity to 0 on rejection
    logger->warn("Order rejected: {}, Code: {}", order->OrderToken, reject_code);

    if (!token.IsManual)
    {
        if (token.JobType == 'B')
        {
            auto ticket = TicketStore::Instance().GetTicket(token.TicketID);
            if (ticket)
            {
                auto runner = ticket->GetRunner();
                if (runner)
                {
                    runner->HandleOrderRejected(token, order);
                }
            }
        }
        else
        {
            auto bot = BotStore::Instance().GetBot(token.TicketID);
            if (bot)
            {
                bot->HandleOrderRejected(token, order);
            }
        }
    }
    // manual order da degisik bir sey yapmiyoruz..

    DSGateway::instance().send_object(order);
    RetireOrder(order->OrderToken);
}

void OuchClient::HandleReplaceRejected(OrderTokenInfo token, const OMOrderRejected &rej_msg)
{
    std::string existing_token;
    int64_t quantity = 0;
    bool has_rep_req = false;
    {
        std::lock_guard<std::mutex> lk(rep_token_mtx_);
        auto rep_req = replace_requests.find(rej_msg.OrderToken);
        if (rep_req != replace_requests.end())
        {
            existing_token = rep_req->second.ExistingToken;
            quantity = rep_req->second.Quantity;
            has_rep_req = true;
        }
    }

    if (has_rep_req)
    {
        logger->warn("Replace rejected: old token:{}, new token:{}, Code: {}", existing_token, rej_msg.OrderToken, rej_msg.RejectCode);

        std::shared_ptr<exch_order> order;
        {
            std::lock_guard<std::mutex> lk(orders_mutex_);
            auto it = exch_orders.find(existing_token);
            if (it != exch_orders.end())
                order = it->second;
        }
        if (order)
        {
            auto retry_price = TryGetShortSellRepriceTarget(order->OrigOrderToken, order->OrderBookID, rej_msg.RejectCode);
            if (retry_price)
            {
                {
                    std::lock_guard<std::mutex> lk(rep_token_mtx_);
                    replace_requests.erase(rej_msg.OrderToken);
                }
                auto retry_token = GenerateRetryToken(token);
                ReplaceOrder(existing_token, retry_token, *retry_price, quantity);
                return;
            }

            if (!token.IsManual)
            {
                if (token.JobType == 'B')
                {
                    auto ticket = TicketStore::Instance().GetTicket(token.TicketID);
                    if (ticket)
                    {
                        auto runner = ticket->GetRunner();
                        if (runner)
                        {
                            runner->HandleReplaceRejected(token, order);
                        }
                    }
                }
                else
                {
                    auto bot = BotStore::Instance().GetBot(token.TicketID);
                    if (bot)
                    {
                        bot->HandleReplaceRejected(token, order);
                    }
                }
            }
        }
        else
            std::cout << "[WARN] Replace reject received but order not found!";

        std::lock_guard<std::mutex> lk(rep_token_mtx_);
        replace_requests.erase(rej_msg.OrderToken);
    }
    else
    {
        logger->warn("Replace rejected but request not found for token: {}", rej_msg.OrderToken);
    }
}

void OuchClient::HandleOrderRejected(const OMOrderRejected &msg)
{
    auto token_info = OrderTokenManager::ParseToken(msg.OrderToken);

    std::shared_ptr<exch_order> order;
    {
        std::lock_guard<std::mutex> lk(orders_mutex_);
        auto it = exch_orders.find(msg.OrderToken);
        if (it != exch_orders.end())
            order = it->second;
    }
    if (order)
    {
        // order rejected
        HandleNewOrderRejected(token_info, order, msg.RejectCode);
    }
    else
    {
        bool has_rep_req = false;
        {
            std::lock_guard<std::mutex> lk(rep_token_mtx_);
            has_rep_req = replace_requests.find(msg.OrderToken) != replace_requests.end();
        }
        if (has_rep_req)
        {
            // replace rejected
            HandleReplaceRejected(token_info, msg);
        }
        else
        {
            logger->warn("New Order or Replace rejected but request not found for token: {}", msg.OrderToken);
        }
    }
}

void OuchClient::HandleOrderCanceled(const OMOrderCanceled &msg)
{
    std::shared_ptr<exch_order> order;
    {
        std::lock_guard<std::mutex> lk(orders_mutex_);
        auto it = exch_orders.find(msg.OrderToken);
        if (it != exch_orders.end())
            order = it->second;
    }
    if (order)
    {
        // Order already exists, update it
        order->OrderStatus = "C";
        order->OrderState = 2; // not_on_book;
        order->CancelReason = msg.Reason;
        order->TimeStamp = msg.TimeStamp;
        order->LeavesQty = 0; // Set leaves quantity to 0 on cancel

        auto token_info = OrderTokenManager::ParseToken(msg.OrderToken);
        if (token_info.JobType == 'B')
        {
            auto ticket = TicketStore::Instance().GetTicket(token_info.TicketID);
            if (ticket)
            {
                auto runner = ticket->GetRunner();
                if (runner)
                {
                    runner->HandleCanceled(token_info, order);
                }
                else
                {
                    // Trace("No runner found for ticket ID: " + std::to_string(token_info.TicketID));
                    logger->warn("No runner found for ticket ID: {}", token_info.TicketID);
                }
            }
        }
        else if (token_info.JobType != 'M') // manual değilse
        {
            auto bot = BotStore::Instance().GetBot(token_info.TicketID);
            if (bot)
            {
                bot->HandleCanceled(token_info, order);
            }
        }
        DSGateway::instance().send_object(order);
        RetireOrder(msg.OrderToken);

        logger->info("Order canceled: {}, Reason: {}", msg.OrderToken, msg.Reason);
    }
}

void OuchClient::ParseSequencedMessage(std::span<const uint8_t> msg)
{
    // Replay'in ne zaman tukendigini anlamak icin son sequenced mesajin
    // zamani tutuluyor; bkz. SinceLastSequencedMessage.
    _last_seq_msg_ns.store(std::chrono::duration_cast<std::chrono::nanoseconds>(
                               std::chrono::steady_clock::now().time_since_epoch())
                               .count(),
                           std::memory_order_relaxed);

    char msg_type = static_cast<char>(msg[0]);
    std::span<const uint8_t> payload = msg.subspan(1);
    switch (msg_type)
    {
    case 'A':
    {
        OMOrderAccepted accept_msg;
        accept_msg.Parse(payload);
        HandleOrderAccepted(accept_msg);
        break;
    }

    case 'U':
    {
        OMOrderReplaced replace_msg;
        replace_msg.Parse(payload);
        HandleOrderReplaced(replace_msg);
        break;
    }
    case 'E':
    {
        OMOrderExecuted exec_msg;
        exec_msg.Parse(payload);
        HandleOrderExecuted(exec_msg);
        logger->info("Order executed: {}, Quantity: {}, Price: {}", exec_msg.OrderToken, exec_msg.TradeQuantity, exec_msg.TradePrice);
        break;
    }

    case 'J':
    {
        OMOrderRejected rej_msg;
        rej_msg.Parse(payload);       
        HandleOrderRejected(rej_msg);
        break;
    }

    case 'C':
    {
        OMOrderCanceled cancel_msg;
        cancel_msg.Parse(payload);
        HandleOrderCanceled(cancel_msg);

        break;
    }
    }
}

void OuchClient::ParseUnSequencedMessage(std::span<const uint8_t> msg)
{
}

void OuchClient::CheckHeartbeat(std::chrono::time_point<std::chrono::steady_clock> curTime)
{
    if (!_connected.load())
        return;

    auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(curTime - _last_hb_sent).count();
    if (elapsed >= 1)
    {
        _last_hb_sent = curTime;
        SendHeartbeat();
    }
}

void OuchClient::SendHeartbeat()
{
    if (_socket >= 0)
    {
        // Simple heartbeat message: length(2) + type(1)
        uint8_t hb_packet[3] = {0x00, 0x01, 'R'}; // 1 byte payload, type 'R'

        int sent = send(_socket, hb_packet, sizeof(hb_packet), 0);
        if (sent <= 0 && errno != EAGAIN && errno != EWOULDBLOCK)
        {
            _connected.exchange(false);

            logger->error("Heartbeat send failed: {}", strerror(errno));
        }
    }
}

// Emri silinmek uzere kuyruga alir. Silme islemi kRetireGraceNs sonra,
// PurgeRetiredOrders icinde yapilir.
void OuchClient::RetireOrder(const std::string &token)
{
    uint64_t now_ns = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());

    std::lock_guard<std::mutex> lk(orders_mutex_);
    retire_queue_.emplace_back(token, now_ns);
    PurgeRetiredOrders();
}

// orders_mutex_ tutulurken cagrilmali. Kuyrugun basi zaman sirali oldugu icin
// ilk "henuz vakti gelmemis" kaydta durulur: cagri basina amortize O(1).
void OuchClient::PurgeRetiredOrders()
{
    if (retire_queue_.empty())
        return;

    uint64_t now_ns = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());

    while (!retire_queue_.empty() && now_ns - retire_queue_.front().second >= kRetireGraceNs)
    {
        exch_orders.erase(retire_queue_.front().first);
        retire_queue_.pop_front();
    }
}

void OuchClient::SendPacketDirect(const uint8_t *packet, size_t packet_len)
{
    if (_socket < 0 || !_connected.load())
        return;

    int sent = send(_socket, packet, packet_len, 0);
    if (sent > 0)
    {
        binary_logger->log(Direction::OUT, packet + 2, packet_len - 2); // 'U' + payload
    }
    else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
    {
        _connected.store(false);
        logger->error("Send error: {}", strerror(errno));
    }
}

void OuchClient::SendDataUnsequenced(const std::vector<uint8_t> &data)
{
    if (_socket < 0 || !_connected.load())
        return;
    assert(!data.empty());

    std::vector<uint8_t> packet(data.size() + 3);

    // Length (2 bytes, big endian)
    uint16_t len = data.size() + 1;
    packet[0] = (len >> 8) & 0xFF;
    packet[1] = len & 0xFF;

    // Message type
    packet[2] = 'U';

    // Copy payload
    std::memcpy(packet.data() + 3, data.data(), data.size());

    // Send directly without select()
    int sent = send(_socket, packet.data(), packet.size(), 0);
    if (sent > 0)
    {
        binary_logger->log(Direction::OUT, packet.data() + 2, packet.size() - 2); // 'U' + payload
    }
    else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
    {
        _connected.store(false);
        logger->error("Send error: {}", strerror(errno));
    }
}

std::vector<uint8_t> OuchClient::CreateLoginRequest(uint64_t startSeq) const
{
    std::vector<uint8_t> packet(49); // 2 bytes length + 47 bytes payload

    // Length (big endian)
    packet[0] = 0x00;
    packet[1] = 0x2F; // 47

    // Message type
    packet[2] = 'L';

    // Username (6 bytes, right-padded with spaces)
    std::string padded_user = UserName;
    padded_user.resize(6, ' ');
    std::memcpy(&packet[3], padded_user.c_str(), 6);

    // Password (10 bytes, right-padded with spaces)
    std::string padded_pass = Password;
    padded_pass.resize(10, ' ');
    std::memcpy(&packet[9], padded_pass.c_str(), 10);

    // Session (10 bytes, empty)
    std::memset(&packet[19], ' ', 10);

    // Sequence number (20 bytes, left-padded with spaces)
    std::string seq_str = std::to_string(startSeq);
    std::string padded_seq(20 - seq_str.length(), ' ');
    padded_seq += seq_str;
    std::memcpy(&packet[29], padded_seq.c_str(), 20);

    return packet;
}

void OuchClient::CleanupConnection()
{
    if (_socket >= 0)
    {
        if (_epfd >= 0)
        {
            epoll_ctl(_epfd, EPOLL_CTL_DEL, _socket, nullptr);
            close(_epfd);
            _epfd = -1;
        }
        close(_socket);
        _socket = -1;
    }
    _connected.exchange(false);
    _login_sent = false;
}

void OuchClient::Stop()
{
    if (!_stopped.exchange(true))
    {
        _reader_running = false;
        CleanupConnection();

        if (_reader_thread.joinable())
            _reader_thread.join();

        _completed = true;
        logger->info("Client Stopped");
    }
}

void OuchClient::ReplaceOrder(
    const std::string &existing_token,
    const std::string &new_token,
    const uint32_t price,
    const int64_t quantity)
{
    SMReplaceOrder rep_req;
    rep_req.ClientCategory = 0;
    rep_req.ExistingOrderToken = existing_token;
    rep_req.ReplacementOrderToken = new_token;
    rep_req.Price = price;
    rep_req.Quantity = quantity;
    std::lock_guard<std::mutex> lk(rep_token_mtx_);
    replace_requests.insert_or_assign(new_token, PendingReplace{existing_token, quantity});
    uint8_t send_buffer[SMReplaceOrder::TotalSize];
    rep_req.WriteToWithHeader(std::span(send_buffer, SMReplaceOrder::TotalSize));
    SendPacketDirect(send_buffer, SMReplaceOrder::TotalSize);
    logger->info("Replace Sent:  {}, {}, Quantity: {}, Price: {}", existing_token, new_token, quantity, price);
}

std::shared_ptr<exch_order> OuchClient::SendOrder(
    const uint32_t order_book_id,
    const int64_t ticket_id,
    const int64_t quantity,
    const uint32_t price,
    const std::string &token,
    const std::string &side,
    const std::string &symbol,
    const std::string &customer_info,
    //    const std::string &account,
    //    const std::string &afk,
    //    const uint8_t client_category,
    const uint8_t time_in_force,
    const double price_multiplier,
    const int32_t contract_size)
{
    if (!_connected.load())
    {
        logger->warn("Cannot send order, not connected");
        throw std::runtime_error("OuchClient is not connected");
    }

    SMEnterOrder ouch_req;
    ouch_req.OrderToken = token;
    ouch_req.OrderBookID = order_book_id;
    ouch_req.Side = side.at(0);
    ouch_req.Quantity = quantity;
    ouch_req.Price = price;
    ouch_req.TimeInForce = time_in_force;
    ouch_req.CustomerInfo = customer_info;
    ouch_req.Client_Account = _is_derivative ? AccountNo : AFK;
    ouch_req.ExchangeInfo = !_is_derivative ? AccountNo : "";
    ouch_req.DisplayQuantity = 0;
    ouch_req.ClientCategory = _is_derivative ? 0 : ClientCategory;
    ouch_req.OffHours = 0;

    auto ord = std::make_shared<exch_order>();
    ord->TicketID = ticket_id;
    ord->AlgoRef = customer_info;
    ord->LeavesQty = quantity;
    ord->Quantity = quantity;
    ord->Price = price;
    ord->TimeInForce = time_in_force;
    ord->OrderToken = token;
    ord->OrigOrderToken = token;
    ord->AccountID = _account_id;
    ord->WireSide = side.at(0);
    ord->Side = side == "T" ? "S" : side;
    ord->Symbol = symbol;
    ord->ClientAccount = AccountNo;
    ord->TimeStamp = std::chrono::system_clock::now().time_since_epoch().count();
    ord->OrderBookID = order_book_id;
    ord->OrderStatus = "P";
    ord->ContractSize = contract_size;
    ord->PriceMultiplier = price_multiplier;
    ord->Channel = _channel;

    {
        std::lock_guard<std::mutex> lk(orders_mutex_);
        PurgeRetiredOrders();
        exch_orders[token] = ord;
    }

    uint8_t send_buffer[SMEnterOrder::TotalSize];
    ouch_req.WriteToWithHeader(std::span(send_buffer, SMEnterOrder::TotalSize));

    SendPacketDirect(send_buffer, SMEnterOrder::TotalSize);

    logger->info("Order Sent:  {}, Quantity: {}, Price: {}", token, quantity, price);

    return ord;
}

void OuchClient::RestoreOrder(const std::shared_ptr<exch_order> &order)
{
    if (!order || order->OrderToken.empty())
        return;

    std::lock_guard<std::mutex> lk(orders_mutex_);
    exch_orders[order->OrderToken] = order;
}

std::chrono::milliseconds OuchClient::SinceLastSequencedMessage() const
{
    const int64_t last = _last_seq_msg_ns.load(std::memory_order_relaxed);
    if (last == 0)
        return std::chrono::milliseconds::max();

    const int64_t now = std::chrono::duration_cast<std::chrono::nanoseconds>(
                            std::chrono::steady_clock::now().time_since_epoch())
                            .count();
    return std::chrono::milliseconds((now - last) / 1000000);
}

void OuchClient::CancelOrderByToken(const std::string &token)
{
    SMCancelOrderByToken cancel_req;
    cancel_req.OrderToken = token;
    uint8_t send_buffer[SMCancelOrderByToken::TotalSize];
    cancel_req.WriteToWithHeader(std::span(send_buffer, SMCancelOrderByToken::TotalSize));
    SendPacketDirect(send_buffer, SMCancelOrderByToken::TotalSize);
    logger->info("Cancel Sent:  Token: {} ", token);
}

void OuchClient::CancelOrderByOrderID(const uint64_t &order_id)
{
    SMCancelOrderByOrderID cancel_req;
    cancel_req.OrderID = order_id;
    uint8_t send_buffer[SMCancelOrderByOrderID::TotalSize];
    cancel_req.WriteToWithHeader(std::span(send_buffer, SMCancelOrderByOrderID::TotalSize));
    SendPacketDirect(send_buffer, SMCancelOrderByOrderID::TotalSize);
    logger->info("Cancel Sent:  OrderID: {} ", order_id);
}

void OuchClient::EnqueueRawPacket(std::vector<uint8_t> &&data)
{
    messageQueue.enqueue(std::move(data));
}
/*
void OuchClient::feed(const uint8_t *data, size_t length)
{
    if (length < 3) // Minimum: 2 bytes length + 1 byte message type
    {
        logger->error("Received data too short: {}", length);
        return;
    }

    size_t offset = 0;
 
    while (offset + 2 < length)
    {
        // Parse message length (2 bytes, big endian)
        uint16_t msgLen = (data[offset] << 8) | data[offset + 1];

        if (offset + 2 + msgLen > length)
        {
            logger->error("Incomplete message received. Expected: {}, Available: {}",
                          msgLen, length - offset - 2);
            break;
        }

        // Extract message type and payload
        char msg_type = static_cast<char>(data[offset + 2]);
        const uint8_t *payload_start = data + offset + 3;
        size_t payload_size = msgLen - 1; // msgLen includes message type

        // Log binary data
        binary_logger->log(Direction::IN, data + offset + 2, msgLen);

        // Inline message processing (former ProcessMessage logic)
        try
        {
            switch (msg_type)
            {
            case 'S':
                sequence->increment();
                ParseSequencedMessage(std::span<const uint8_t>(payload_start, payload_size));
                break;

            case 'A':
                ParseLoginAccept(std::span<const uint8_t>(payload_start, payload_size));
                break;

            case 'J':
                ParseLoginReject(std::span<const uint8_t>(payload_start, payload_size));
                break;

            case 'H':
            {
                auto now = std::chrono::steady_clock::now();
                _prev_hb_received = now;
                _last_hb_received = now;
                break;
            }

            case 'Z':
                ParseEndOfSession(std::span<const uint8_t>(payload_start, payload_size));
                break;

            case 'U':
                ParseUnSequencedMessage(std::span<const uint8_t>(payload_start, payload_size));
                break;

            default:
                logger->warn("Unknown message type: {}", msg_type);
                break;
            }
        }
        catch (const std::exception &e)
        {
            logger->error("Error parsing message type {}: {}", msg_type, e.what());
        }

        // Move to next message
        offset += 2 + msgLen;
    }
}*/