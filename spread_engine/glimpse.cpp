#include <iostream>
#include <fstream>
#include <chrono>
#include <cstring>
#include <glimpse.hpp>
#include <itch_messages.hpp>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/tcp.h>
#include <sys/ioctl.h>
#include <sys/epoll.h>
#include <atomic>
#include <mutex>
#include <condition_variable>
#include <postgredb.hpp>
#include <OrderBookStore.hpp>
#include "utils.hpp"
#include "ForeksFeed.hpp"

GlimpseClient::GlimpseClient(std::string &client_name)
    : ClientName(client_name), _stopped(true), _lastSeqNum(0), Port(0)
{
    logger = std::make_unique<Logger>(client_name);
}

GlimpseClient::~GlimpseClient()
{
    Stop();
}

std::string formatDate(int yyyymmdd)
{
    int year = yyyymmdd / 10000;
    int month = (yyyymmdd / 100) % 100;
    int day = yyyymmdd % 100;

    std::ostringstream oss;
    oss << std::setw(4) << std::setfill('0') << year << "-"
        << std::setw(2) << std::setfill('0') << month << "-"
        << std::setw(2) << std::setfill('0') << day;

    return oss.str();
}

void GlimpseClient::OpenBinaryFile()
{
   /* auto now = std::chrono::system_clock::now();
    auto time_t_now = std::chrono::system_clock::to_time_t(now);
    struct tm timeinfo;
    localtime_r(&time_t_now, &timeinfo);

    char timestamp[32];
    strftime(timestamp, sizeof(timestamp), "%Y%m%d_%H%M", &timeinfo);
    std::string base_dir = "/home/bulent/data/capture/" + std::string(timestamp);

    _binaryFileName = base_dir + "/" + ClientName + "_GLMP.bin";
    _binaryFile.open(_binaryFileName, std::ios::binary | std::ios::out);

    if (_binaryFile.is_open())
    {
        logger->info(ClientName + " - Binary capture file opened: " + _binaryFileName);
    }
    else
    {
        logger->error(ClientName + " - Failed to open binary capture file: " + _binaryFileName);
    }*/
}

void GlimpseClient::CloseBinaryFile()
{
  /*  if (_binaryFile.is_open())
    {
        _binaryFile.close();
        logger->info(ClientName + " - Binary capture file closed: " + _binaryFileName);
    }*/
}

bool updateOrderBook(const IMOrderBookDir &dir, const uint32_t isSpreadTicker)
{
    std::ostringstream oss;

    std::string symbol = dir.getSymbol();
    if (symbol.substr(symbol.size() - 2) == ".E")
        symbol = symbol.substr(0, symbol.size() - 2);
    std::string longName(dir.LongName.data(), strnlen(dir.LongName.data(), dir.LongName.size()));
    longName = trim(longName);
    std::string expireDate = formatDate(dir.ExpireDate);

    size_t pos = longName.find('_');
    std::string underlying = "";

    if (pos != std::string::npos)
    {
        underlying = longName.substr(0, pos);
    }

    int32_t contract_size = 1;

    auto foreks_def = ForeksFeed::GetInstance().Get(symbol);
    if (foreks_def)
    {
        contract_size = static_cast<int32_t>(std::round(foreks_def->multiplier));
    }

    oss << "INSERT INTO orderbooks (orderBookid, symbol, longname, underlyingsec, expiredate, product, contractsize, decimalinprice, isspreadticker) "
        << "VALUES (" << dir.OrderBookID << ", "
        << "'" << symbol << "', "
        << "'" << longName << "', "
        << "'" << underlying << "', "
        << "'" << expireDate << "', "
        << static_cast<int>(dir.Product) << ", "
        << contract_size << ","
        << dir.NoDecimalInPrice << ","
        << isSpreadTicker << ") "
        << "ON CONFLICT(orderBookid) DO UPDATE SET "
        << "symbol='" << symbol << "', "
        << "longname='" << longName << "', "
        << "underlyingsec='" << underlying << "', "
        << "expiredate='" << expireDate << "', "
        << "isspreadticker='" << isSpreadTicker << "', "
        << "product=" << static_cast<int>(dir.Product) << ", "
        << "contractsize=" << contract_size << ", "
        << "decimalinprice=" << dir.NoDecimalInPrice << ";";

    return PostgreDB::getInstance().execute(oss.str());
}

void GlimpseClient::ProcessSingleMessage(std::span<const uint8_t> msgData)
{
    if (msgData.empty())
        return;

    char packType = static_cast<char>(msgData[0]);
    char msgType = static_cast<char>(msgData[1]);

    std::span<const uint8_t> msgContent = msgData.subspan(2);

    switch (packType)
    {
    case 'A':
        logger->info(ClientName + " - LoginAccept received");
        break;
    case 'J':
        ParseLoginReject(msgContent);
        break;
    case 'H':
        // Heartbeat - sessiz işle
        break;
    case 'S':
        ProcessSequencedMessage(msgType, msgContent);
        break;
    case 'Z':
        logger->info(ClientName + " - EndOfSession received");
        _completed = true;
        break;
    default:
        break;
    }
}

void GlimpseClient::ParseLoginReject(std::span<const uint8_t> msg)
{
    if (!msg.empty())
    {
        char reason = static_cast<char>(msg[0]);
        logger->info("!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!");
        logger->warn("Login rejected. Reason: {}", reason);
        logger->info("!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!");
    }
    _completed = true;
}

void GlimpseClient::CheckCompletionStatus()
{
    // Non-blocking completion check
    if (_endOfSnapshotReceived && bytes_received > 0)
    {
        auto now = std::chrono::high_resolution_clock::now();
        auto durationMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - _last_receive_time).count();

        // EndOfSnapshot sonrası 50ms yeterli
        if (durationMs >= 50)
        {
            logger->info(ClientName + " - Snapshot completed");
            _completed = true;
        }
    }
}

void GlimpseClient::ProcessSequencedMessage(char msgType, std::span<const uint8_t> msgContent)
{
    /*if (!needParse(msgContent, msgType))
    {
        return;
    }*/

    switch (msgType)
    {
    case AddOrder:
    {
        IMAddOrder addOrder(msgContent.data());
        partition->AddSnapshotOrder(addOrder);
        break;
    }

    
    case OrderBookDirectory:
    {
        IMOrderBookDir obd(msgContent.data());
        // Symbol filtering - inline processing
        bool isValidSymbol = std::any_of(validSymbols->begin(), validSymbols->end(),
                                         [&obd](const std::string &s)
                                         {
                                             if (s.back() == '*')
                                             {
                                                 std::string prefix = s.substr(0, s.size() - 1);
                                                 return obd.getSymbol().rfind(prefix, 0) == 0;
                                             }
                                             else
                                             {
                                                 return s == obd.getSymbol();
                                             }
                                         });

        obd.PartitionName = partition->GetPartitionName();

        if (isValidSymbol)
        {
            OrderBookStore::GetInstance().AddBook(obd);
            updateOrderBook(obd, 1);
        }
        else
        {
            std::string sym = obd.getSymbol();

            if ((obd.Product == 5 && sym.substr(sym.size() - 2) == ".E") || obd.Product == 3)
            {
                updateOrderBook(obd, 0);
            }
        }
        break;
    }
    case OrderBookState:
    {
        IMOrderBookState obs(msgContent.data());
        // İhtiyaca göre işle
        auto obook = OrderBookStore::GetInstance().GetBookByID(obs.OrderBookID);
        if (obook != nullptr)
        {
            obook->State = std::string(obs.StateName.data(), obs.StateName.size());
            // std::cout << "BookState received: " << obook->OrderBookID << " State: " << obook->State << std::endl;
        }
        break;
    }
    case EndOfSnapshot:
    {
        IMEndOfSnapshot endOfSnapshot(msgContent.data());
        partition->setReady(endOfSnapshot.getSeqNum());
        _endOfSnapshotReceived = true;
        logger->info(ClientName + " - EndOfSnapshot received: " + std::to_string(endOfSnapshot.getSeqNum()));
        break;
    }
    case TickSize:
    {
        IMTickSizeTableEntry entry (msgContent.data());
        auto obook = OrderBookStore::GetInstance().GetBookByID(entry.OrderBookID);
        if (obook)
        {
            obook->AddTickSizeEntry(entry);
        }

        break;
    }
    case ShortSellStatus:
    {
        IMShortSellStatus shortSellStatusMsg(msgContent.data());
        auto obook = OrderBookStore::GetInstance().GetBookByID(shortSellStatusMsg.OrderBookID);
        if (obook)
        {
            obook->ShortSellRestriction = shortSellStatusMsg.Restriction;
        }

        break;
    }
    default:
        //  std::cout << "Undefined Glimpse Msg: " <<  msgType << std::endl;
        break;
    }
}

void GlimpseClient::ProcessAvailableMessages()
{
    size_t processed = 0;
    logger->info("ProcessAvailableMessages started");
    while (totalBuffer.size() >= processed + 2)
    {
        size_t offset = processed;
        uint16_t msgLen = (totalBuffer[offset] << 8) | totalBuffer[offset + 1];

        // Tam mesaj var mı?
        if (offset + 2 + msgLen <= totalBuffer.size())
        {
            if (msgLen > 0)
            {
                std::span<const uint8_t> msgData(totalBuffer.data() + offset + 2, msgLen);
                ProcessSingleMessage(msgData);
            }
            processed += 2 + msgLen;
        }
        else
        {
            // Incomplete message - daha fazla veri bekle
            logger->info("incomplete message");
            break;
        }
    }

    if (processed > 0)
    {
        totalBuffer.erase(totalBuffer.begin(), totalBuffer.begin() + processed);
    }
}

void GlimpseClient::ProcessData()
{

    struct epoll_event events[MAX_EVENTS];
    std::vector<uint8_t> receiveBuffer(128 * 1024); // Daha küçük buffer

    OpenBinaryFile();

    int zero_byte_count = 0;

    int bytesReceived = 0;
    while (true)
    {
        int nfds = epoll_wait(_epfd, events, MAX_EVENTS, 0); // 0 timeout - hiç bekleme!
        if (nfds < 0 && errno != EINTR)
        {
            logger->error("Epoll wait error: " + std::string(strerror(errno)));
            return;
        }

        if (nfds > 0 && (events[0].events & EPOLLIN))
        {

            bytesReceived = recv(_ffSocket, receiveBuffer.data(), receiveBuffer.size(), 0);
            if (bytesReceived > 0)
            {
                logger->info("{} bytes received", bytesReceived);

                // Binary dosyaya yaz
              /*  if (_binaryFile.is_open())
                {
                    _binaryFile.write(reinterpret_cast<const char *>(receiveBuffer.data()),
                                      bytesReceived);
                    _binaryFile.flush(); // Her yazımdan sonra flush (opsiyonel)
                }
*/
                totalBuffer.insert(totalBuffer.end(), receiveBuffer.begin(), receiveBuffer.begin() + bytesReceived);
                // _last_receive_time = std::chrono::high_resolution_clock::now();
                bytes_received += bytesReceived;

                // Hemen mesaj işlemeye geç
            }
            else if (bytesReceived == 0)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                zero_byte_count++;
                if (zero_byte_count >= 5)
                {
                    logger->info("Connection closed by server");

                    break;
                }
            }
            else if (errno != EAGAIN && errno != EWOULDBLOCK)
            {
                logger->error("Recv error: " + std::string(strerror(errno)));

                break;
            }
        }
        else
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            std::this_thread::yield();
        }
    }
    CloseBinaryFile();

    logger->info("Processing available data");
    ProcessAvailableMessages();

    logger->info("Checking completion status");
    CheckCompletionStatus();
    logger->info("Data processing finished. {} bytes received", bytes_received);
    _completed = true;
}

void GlimpseClient::CheckConnection()
{
    // Timeout kontrolü
    if (std::chrono::steady_clock::now() > deadline)
    {
        logger->error(ClientName + " - Connection timeout");
        CleanupConnection();
        _completed = true;
        return;
    }

    // Non-blocking epoll check
    struct epoll_event events[1];
    int nfds = epoll_wait(_epfd, events, 1, 0); // 0 timeout!

    if (nfds > 0)
    {
        if (events[0].events & EPOLLOUT)
        {
            // Socket yazılabilir - bağlantı tamamlanmış olabilir
            int socket_error = 0;
            socklen_t len = sizeof(socket_error);

            if (getsockopt(_ffSocket, SOL_SOCKET, SO_ERROR, &socket_error, &len) == 0 && socket_error == 0)
            {
                // Bağlantı başarılı
                _connected = true;
                logger->info(ClientName + " - Connection established");

                // Epoll'u okuma için güncelle
                struct epoll_event ev;
                ev.events = EPOLLIN | EPOLLERR;
                ev.data.fd = _ffSocket;
                epoll_ctl(_epfd, EPOLL_CTL_MOD, _ffSocket, &ev);
            }
            else
            {
                // Bağlantı hatası
                logger->error(ClientName + " - Connection failed: " + std::string(strerror(socket_error)));
                CleanupConnection();
                _completed = true;
            }
        }
        else if (events[0].events & EPOLLERR)
        {
            // Socket hatası
            logger->error(ClientName + " - Socket error during connection");
            CleanupConnection();
            _completed = true;
        }
    }
    else if (nfds < 0 && errno != EINTR)
    {
        logger->error(ClientName + " - Epoll error: " + std::string(strerror(errno)));
        CleanupConnection();
        _completed = true;
    }
    // nfds == 0 ise henüz bağlantı tamamlanmamış, bir sonraki Run()'da tekrar kontrol et
}

void GlimpseClient::Run()
{
    if (!logger)
        logger = std::make_unique<Logger>(ClientName);

    if (_completed.load())
        return;

    // try
    //{
    if (_ffSocket == -1)
    {
        InitializeConnection();
        return;
    }

    if (!_connected)
    {
        CheckConnection();
        return;
    }

    if (!_login_sent.load())
    {
        SendLogin();
        return;
    }

    if (!_data_receive_started.load())
    {
        _data_receive_started = true;
        ProcessData();
    }
    /* }
     catch (const std::exception &e)
     {
         logger->error(ClientName + " - Exception in Run(): " + e.what());
         _completed = true;
     }*/
}

void GlimpseClient::CleanupConnection()
{
    if (_ffSocket >= 0)
    {
        if (_epfd >= 0)
        {
            epoll_ctl(_epfd, EPOLL_CTL_DEL, _ffSocket, nullptr);
            close(_epfd);
            _epfd = -1;
        }
        close(_ffSocket);
        _ffSocket = -1;
    }
    _connected = false;
    _login_sent = false;
}

void GlimpseClient::InitializeConnection()
{
    logger->info(ClientName + " - Initializing connection to " + RemoteAddress + ":" + std::to_string(Port));

    // Socket oluştur
    _ffSocket = socket(AF_INET, SOCK_STREAM, 0);
    if (_ffSocket < 0)
    {
        logger->error(ClientName + " - Failed to create socket: " + std::string(strerror(errno)));
        _completed = true;
        return;
    }

    int recv_buffer_size = 128 * 1024;
    if (setsockopt(_ffSocket, SOL_SOCKET, SO_RCVBUF, &recv_buffer_size, sizeof(recv_buffer_size)) < 0)
    {
        logger->warn(ClientName + " - Failed to set receive buffer size: " + std::string(strerror(errno)));
    }

    // Socket'i non-blocking yap
    int on = 1;
    setsockopt(_ffSocket, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
    setsockopt(_ffSocket, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));
    ioctl(_ffSocket, FIONBIO, &on);

    // Epoll oluştur
    _epfd = epoll_create(MAX_EVENTS);
    if (_epfd < 0)
    {
        logger->error(ClientName + " - Failed to create epoll: " + std::string(strerror(errno)));
        close(_ffSocket);
        _ffSocket = -1;
        _completed = true;
        return;
    }

    // Server adresini hazırla
    struct sockaddr_in server_addr{};
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(Port);

    if (inet_pton(AF_INET, RemoteAddress.c_str(), &server_addr.sin_addr) <= 0)
    {
        logger->error(ClientName + " - Invalid address: " + RemoteAddress);
        CleanupConnection();
        _completed = true;
        return;
    }

    // Epoll'e socket'i ekle - EPOLLOUT (yazılabilir) için dinle
    struct epoll_event ev;
    ev.events = EPOLLOUT | EPOLLERR;
    ev.data.fd = _ffSocket;

    if (epoll_ctl(_epfd, EPOLL_CTL_ADD, _ffSocket, &ev) < 0)
    {
        logger->error(ClientName + " - Failed to add socket to epoll: " + std::string(strerror(errno)));
        CleanupConnection();
        _completed = true;
        return;
    }

    // Non-blocking connect başlat
    int connect_result = connect(_ffSocket, (struct sockaddr *)&server_addr, sizeof(server_addr));

    if (connect_result == 0)
    {
        // Hemen bağlandı (nadir)
        _connected = true;
        logger->info(ClientName + " - Connected immediately");

        // Epoll'u okuma için güncelle
        ev.events = EPOLLIN | EPOLLERR;
        epoll_ctl(_epfd, EPOLL_CTL_MOD, _ffSocket, &ev);
    }
    else if (errno == EINPROGRESS)
    {
        // Normal non-blocking connect - devam ediyor
        _connected = false;
        deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(3000);
        logger->info(ClientName + " - Connection in progress...");
    }
    else
    {
        // Bağlantı hatası
        logger->error(ClientName + " - Connect failed: " + std::string(strerror(errno)));
        CleanupConnection();
        _completed = true;
    }
}

void GlimpseClient::Stop()
{
    if (!_stopped.exchange(true))
    {
        while (!_completed.load())
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }

        if (_ffSocket >= 0)
        {
            epoll_ctl(_epfd, EPOLL_CTL_DEL, _ffSocket, nullptr);

            close(_epfd);
            close(_ffSocket);
        }
    }
}

void GlimpseClient::SendLogin()
{
    // Socket yazılabilir mi kontrol et - non-blocking
    fd_set writefds;
    FD_ZERO(&writefds);
    FD_SET(_ffSocket, &writefds);
    struct timeval tv = {0, 0}; // No timeout

    int ret = select(_ffSocket + 1, NULL, &writefds, NULL, &tv);
    if (ret > 0 && FD_ISSET(_ffSocket, &writefds))
    {
        auto loginPacket = CreateLoginRequest(1);
        int sent = send(_ffSocket, loginPacket.data(), loginPacket.size(), 0);
        if (sent == (int)loginPacket.size())
        {
            _login_sent = true;
            logger->info(ClientName + " - Login sent successfully");
        }
        else if (sent < 0 && errno != EAGAIN && errno != EWOULDBLOCK)
        {
            logger->error(ClientName + " - Login send failed: " + std::string(strerror(errno)));
            _completed = true;
        }
        // EAGAIN durumunda bir sonraki Run()'da tekrar dener
    }
}

std::vector<uint8_t> GlimpseClient::CreateLoginRequest(uint64_t startSeq) const
{
    // Username ve password alanlarını belirli uzunluğa tamamla
    auto PadRight = [](const std::string &str, size_t length) -> std::string
    {
        if (str.length() >= length)
            return str.substr(0, length);
        return str + std::string(length - str.length(), ' ');
    };

    auto PadLeft = [](const std::string &str, size_t length) -> std::string
    {
        if (str.length() >= length)
            return str.substr(0, length);
        return std::string(length - str.length(), ' ') + str;
    };

    std::string un = PadRight(UserName, 6);
    std::string pw = PadRight(Password, 10);
    std::string ses = PadRight("", 10); // Boş session
    std::string sq = PadLeft(std::to_string(startSeq), 20);

    uint16_t pLen = 47;
    std::vector<uint8_t> packet(pLen + 2);

    packet[0] = (pLen >> 8) & 0xFF;
    packet[1] = pLen & 0xFF;
    packet[2] = 'L'; // Login message type

    std::memcpy(&packet[3], un.c_str(), 6);
    std::memcpy(&packet[9], pw.c_str(), 10);
    std::memcpy(&packet[19], ses.c_str(), 10);
    std::memcpy(&packet[29], sq.c_str(), 20);

    return packet;
}
