// DomainSocketGateway.hpp
#pragma once

#include <thread>
#include <atomic>
#include <string>
#include <vector>
#include <queue>
#include <mutex>
#include <condition_variable>
#include <functional>
#include <cstdint>
#include <unordered_map>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <netinet/in.h> // htonl
#include <IGatewaySerializable.hpp>
#include "moodycamel/blockingconcurrentqueue.h"

// Mesaj tipi enum'u
enum class MessageType : uint8_t
{
    NONE = 0,
    MarketTime = 1,
    MarketData = 2,
    UpdateTicket = 3,
    CancelTicket = 4,
    TicketChanged = 5,
    CancelBistOrder = 6,
    ReplaceBistOrder = 7,
};

// Gelen mesajlar için callback tipi
using IncomingMessageHandler = std::function<void(const std::vector<uint8_t> &)>;
using DisconnectHandler      = std::function<void()>;
using moodycamel::BlockingConcurrentQueue;

class DSGateway
{
public:
    static DSGateway &instance(const std::string &socket_path = "/tmp/my_gateway_socket")
    {
        static DSGateway instance_(socket_path);
        return instance_;
    }

    void start();
    void stop();

    // void sendtogw(MessageType type, const std::vector<uint8_t> &payload);
    void on_receive(IncomingMessageHandler handler);
    void on_disconnect(DisconnectHandler handler);
    void send_object(std::shared_ptr<IGatewaySerializable> obj);

private:
    DSGateway(const std::string &socket_path);
    ~DSGateway();
    DSGateway(const DSGateway &) = delete;
    DSGateway &operator=(const DSGateway &) = delete;

    void sender_loop();
    void receiver_loop();
    bool accept_client_connection();
    void connection_loop();
    // MSG_NOSIGNAL bloklu send() bile kısmi yazabilir; tüm veri gidene kadar döner.
    // Bağlantı koparsa (hata veya fd kapanmışsa) false döner.
    bool send_all(int fd, const uint8_t *data, size_t len);

    std::string socket_path_;
    int sockfd_ = -1;    // server socket
    std::atomic<int> client_fd_{-1}; // accepted client socket

    std::atomic<bool> running_;
    std::thread sender_thread_;
    std::thread receiver_thread_;
    std::thread accept_thread_;

 
    moodycamel::BlockingConcurrentQueue<std::shared_ptr<IGatewaySerializable>> send_queue_;

    IncomingMessageHandler recv_handler_;
    DisconnectHandler      disconnect_handler_;

    void bind_to_core(int core_id)
    {
        cpu_set_t cpuset;
        CPU_ZERO(&cpuset);
        CPU_SET(core_id, &cpuset);
        pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &cpuset);
    }
};
