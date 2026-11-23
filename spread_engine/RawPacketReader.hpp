#pragma once

#include <thread>
#include <atomic>
#include <unordered_map>
#include <memory>
#include <string>
#include <netinet/ip.h>
#include <netinet/tcp.h>
#include <linux/if_packet.h>
#include <netinet/if_ether.h>
#include <net/if.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <cstring>
#include <unistd.h>
#include <mutex>
//#include "FeedManager.hpp"
#include "ouch_client/OuchClient.hpp"
#include "config.h"
class RawPacketReader
{
public:
    explicit RawPacketReader(const std::string &iface, uint8_t core_id = 15)
        : _iface(iface), _core_id(core_id), _running(false) {}

    ~RawPacketReader()
    {
        Stop();
    }

    void AddClient(uint16_t src_port, std::shared_ptr<OuchClient> client)
    {
        _client_map[src_port] = client;
    }

    void Start()
    {
        if (_running.exchange(true))
            return;
        _thread = std::thread(&RawPacketReader::ReadLoop, this);
    }

    void Stop()
    {
        if (!_running.exchange(false))
            return;

        if (sockfd >= 0)
        {
            close(sockfd);
        }

        if (_thread.joinable())
            _thread.join();
    }

private:
    uint8_t _core_id = 15;
    int sockfd = 0;
    void ReadLoop()
    {
        cpu_set_t cpuset;
        CPU_ZERO(&cpuset);
        CPU_SET(_core_id, &cpuset);
        pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &cpuset);

        auto &feedManager = FeedManager::getInstance();
        uint8_t buf[2048];
        sockfd = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));
        if (sockfd < 0)
        {
            app_logger->error("Failed to create raw socket: {}", strerror(errno));
            return;
        }

        struct sockaddr_ll sll = {};
        sll.sll_family = AF_PACKET;
        sll.sll_ifindex = if_nametoindex(_iface.c_str());
        if (bind(sockfd, (struct sockaddr *)&sll, sizeof(sll)) < 0)
        {
            close(sockfd);
            return;
        }

        while (_running.load(std::memory_order_relaxed))
        {
            int len = recv(sockfd, buf, sizeof(buf), 0);
            if (len > 0)
            {
                struct ethhdr *eth = (struct ethhdr *)buf;
                if (ntohs(eth->h_proto) != ETH_P_IP)
                    continue;

                struct iphdr *ip = (struct iphdr *)(buf + sizeof(struct ethhdr));
                if (ip->protocol != IPPROTO_TCP)
                    continue;

                struct tcphdr *tcp = (struct tcphdr *)(buf + sizeof(struct ethhdr) + ip->ihl * 4);
                uint16_t src_port = ntohs(tcp->source);
                uint16_t ip_total_len = ntohs(ip->tot_len);
                uint8_t ip_header_len = ip->ihl * 4;
                uint8_t tcp_header_len = tcp->doff * 4;
                int tcp_payload_len = ip_total_len - ip_header_len - tcp_header_len;

                if (tcp_payload_len > 0)
                {
                    uint8_t *payload = buf + sizeof(struct ethhdr) + ip_header_len + tcp_header_len;
                 
                    feedManager.enqueue(src_port, payload, tcp_payload_len);                                
                }
            }
            #ifdef DEBUG_MODE
                std::this_thread::sleep_for(std::chrono::microseconds(100));
            #endif
        }
        close(sockfd);
    }

private:
    std::string _iface;
    std::atomic<bool> _running;
    std::thread _thread;

    std::unordered_map<uint16_t, std::shared_ptr<OuchClient>> _client_map;
};
