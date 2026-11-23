// DomainSocketGateway.cpp
#include "DSGateway.hpp"
#include "OrderBookStore.hpp"
#include "sp_common.hpp"
#include <cstring>
#include <cerrno>
#include <iostream>
#include <fstream>

using moodycamel::BlockingConcurrentQueue;

DSGateway::DSGateway(const std::string &socket_path)
    : socket_path_(socket_path), running_(false) {}

DSGateway::~DSGateway()
{
    stop();
}

void DSGateway::start()
{
    running_ = true;
    unlink(socket_path_.c_str());

    sockfd_ = socket(AF_UNIX, SOCK_STREAM, 0);
    if (sockfd_ < 0)
    {
        perror("socket");
        return;
    }

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, socket_path_.c_str(), sizeof(addr.sun_path) - 1);

    if (bind(sockfd_, (sockaddr *)&addr, sizeof(addr)) < 0)
    {
        perror("bind");
        close(sockfd_);
        return;
    }

    if (listen(sockfd_, 1) < 0)
    {
        perror("listen");
        close(sockfd_);
        return;
    }

    accept_thread_ = std::thread(&DSGateway::connection_loop, this);
}

void DSGateway::connection_loop()
{
    bind_to_core(gateway_cpu_core_id);
    while (running_)
    {
        app_logger->info("DSGateway: Waiting for client to connect...");
        client_fd_ = accept(sockfd_, nullptr, nullptr);
        if (client_fd_ < 0)
        {
            if (running_) perror("accept");
            continue;
        }

        app_logger->info("DSGateway: Client connected.");

        // İlk sync: tüm book’ları gönder
        auto books = OrderBookStore::GetInstance().GetAllBooks();
        for (const auto &book : books)
        {
            send_object(book);
        }

        app_logger->info("DSGateway: First book sent.");

        std::thread sender(&DSGateway::sender_loop, this);
        std::thread receiver(&DSGateway::receiver_loop, this);

        receiver.join(); // buraya geldiysek client koptu
        sender.join();   // sender da dönmüş olmalı

        app_logger->info("DSGateway: Client disconnected.");
        if (client_fd_ > 0)
            close(client_fd_);
        client_fd_ = -1;

        if (disconnect_handler_)
            disconnect_handler_();

        // Kuyruğu boşalt (BlockingConcurrentQueue clear yok)
        {
            std::shared_ptr<IGatewaySerializable> tmp;
            while (send_queue_.try_dequeue(tmp)) { /* drain */ }
        }
              
    }
}

void DSGateway::stop()
{
    running_ = false;

    // accept bekliyorsa uyansın diye dinleme soketini kapat
    if (sockfd_ != -1)
    {
        shutdown(sockfd_, SHUT_RDWR);
        close(sockfd_);
        sockfd_ = -1;
    }

    if (client_fd_ != -1)
    {
        shutdown(client_fd_, SHUT_RDWR);
        close(client_fd_);
        client_fd_ = -1;
    }

    if (accept_thread_.joinable())
        accept_thread_.join();

    unlink(socket_path_.c_str());
}

void DSGateway::send_object(std::shared_ptr<IGatewaySerializable> obj)
{
    if (!obj)
    {
        app_logger->warn("DSGateway: Tried to send null object to gateway.");
        return;
    }
    send_queue_.enqueue(std::move(obj));
}

void DSGateway::on_receive(IncomingMessageHandler handler)
{
    recv_handler_ = handler;
}

void DSGateway::on_disconnect(DisconnectHandler handler)
{
    disconnect_handler_ = handler;
}

bool DSGateway::accept_client_connection()
{
    app_logger->info("DSGateway: Waiting for client to connect...") ;
    client_fd_ = accept(sockfd_, nullptr, nullptr);
    if (client_fd_ < 0)
    {
        perror("accept");
        return false;
    }
    return true;
}

bool DSGateway::send_all(int fd, const uint8_t *data, size_t len)
{
    size_t sent = 0;
    while (sent < len)
    {
        ssize_t n = send(fd, data + sent, len - sent, MSG_NOSIGNAL);
        if (n < 0)
        {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) return false;
        sent += static_cast<size_t>(n);
    }
    return true;
}

void DSGateway::sender_loop()
{
    bind_to_core(gateway_cpu_core_id);

    // Küçük bir batch buffer ile throughput’u artır
    static constexpr size_t BATCH = 64;
    std::array<std::shared_ptr<IGatewaySerializable>, BATCH> batch;

    while (client_fd_ > 0)
    {
        std::shared_ptr<IGatewaySerializable> obj;

     
        if (!send_queue_.wait_dequeue_timed(obj, std::chrono::milliseconds(10)))
        {
            continue; // time-out: running_ tekrar kontrol et
        }
 
        size_t n = 0;
        batch[n++] = std::move(obj);
         
        for (; n < BATCH; ++n)
        {
            if (!send_queue_.try_dequeue(batch[n])) break;
        }
      
        for (size_t i = 0; i < n; ++i)
        {
            auto &item = batch[i];
            if (!item) continue;

            std::vector<uint8_t> payload = item->serialize();

            uint32_t len = htonl(static_cast<uint32_t>(payload.size()));
            uint8_t header[4];
            memcpy(&header[0], &len, sizeof(len));

            int fd = client_fd_;
            if (fd <= 0)
            {
                // Bağlantı yok: mesaj burada kayboluyor (failbuffer kaldırıldı).
                return;
            }

            if (!send_all(fd, header, sizeof(header)) ||
                !send_all(fd, payload.data(), payload.size()))
            {
                perror("send");
                close(fd);
                client_fd_ = -1;
                return;
            }
        }
    }
}

void DSGateway::receiver_loop()
{
    bind_to_core(gateway_cpu_core_id);
    while (client_fd_ > 0)
    {
        if (client_fd_ <= 0) return;

        uint8_t header[4];
        ssize_t n = recv(client_fd_, header, 4, MSG_WAITALL);
        if (n != 4)
        {
            app_logger->error("DSGateway: Header receive failed or client disconnected.");
            if (client_fd_ > 0)
            {
                close(client_fd_);
                client_fd_ = -1;
            }
            break;
        }

        uint32_t len;
        memcpy(&len, &header[0], 4);
        len = ntohl(len);

        std::vector<uint8_t> buf(len);
        ssize_t r = recv(client_fd_, buf.data(), len, MSG_WAITALL);
        if (r != static_cast<ssize_t>(len))
        {
            app_logger->error("DSGateway: Payload receive failed or client disconnected.");
            //std::cerr << "Payload receive failed.\n";
            if (client_fd_ >  0)
            {
                close(client_fd_);
                client_fd_ = -1;
            }
            return;
        }

        if (recv_handler_)
            recv_handler_(buf);
    }
}
