
#include "logger/Logger.hpp"
#include <iostream>
#include <rte_eal.h>
#include <stdio.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <filesystem>
#include <csignal>
#include <string>
#include <rte_lcore.h>
#include <rte_log.h>

#include <fcntl.h>
#include <rte_ethdev.h>
#include <rte_mbuf.h>
#include <rte_ether.h>
#include <rte_ip.h>
#include <rte_udp.h>
#include <rte_spinlock.h>
#include <rte_flow.h>
#include <mold_udp.hpp>
#include <app_config.hpp>
#include <DSGateway.hpp>
#include <unordered_set>
#include <stop_watch.hpp>
#include <glimpse.hpp>
#include "PartitionManager.hpp"
#include <sp_common.hpp>
#include <fstream>
#include <mutex>

#include <spreadgw_generated.h>
#include <bots/BotFactory.hpp>

#include <ouch_client/OuchClient.hpp>
#include <spreads/ticket_store.hpp>
#include <spreads/BaseTicket.hpp>
#include <PairStore.hpp>
#include <ForeksFeed.hpp>
#include "spreads/ITicketRunner.hpp"
#include "MarketTimeManager.hpp"
#include "AccountManager.hpp"
// #include "RawPacketReader.hpp"
// #include "FeedManager.hpp"
#include "config.h"

#include "StopOrder.hpp"
#include "StopOrderManager.hpp"
#include "OrderBookStore.hpp"
#include "postgredb.hpp"
#include "PriceLimitStore.hpp"
#include "RestoreManager.hpp"

#define RX_RING_SIZE 2048
#define TX_RING_SIZE 256
#define NUM_MBUFS 32767
#define MBUF_CACHE_SIZE 250
#define BURST_SIZE 32

const uint16_t RX_PORT = 0;

constexpr int NUM_PARTITIONS = 4;
constexpr int MAX_PACKET_SIZE = 16384;
int sockets[4];
char buffers[4][MAX_PACKET_SIZE];

bool isEndOfDayHandled = false;

bool isGlimpseStarted = false;
bool isOuchStarted = false;

std::atomic<bool> running(true);

std::string app_log_path = "";
AppConfig config;

char *book_state_data;
size_t book_state_data_len;
uint32_t pay_mcast_ip_n;
uint32_t viop_mcast_ip_n;

struct rte_mempool *mbuf_pool;
struct rte_mempool *global_mbuf_pool = nullptr;
StopOrderManager stopOrderManager;
std::vector<std::unique_ptr<PartitionManager>> partitions;
struct DataSource
{
    uint32_t ip;   // network byte order
    uint16_t port; // network byte order
};

void signal_handler(int signal)
{
    if (signal == SIGINT || signal == SIGTERM)
    {
        app_logger->info("Signal {} received, shutting down...", signal);
        std::cout << "Signal " << signal << " received, shutting down..." << std::endl;
        running = false;
    }
}

std::string getGmtTimestamp()
{
    using namespace std::chrono;

    auto now = system_clock::now();
    auto us = duration_cast<microseconds>(now.time_since_epoch()) % 1s;
    auto in_time_t = system_clock::to_time_t(now);

    std::ostringstream ss;
    ss << std::put_time(std::gmtime(&in_time_t), "%Y%m%d-%H:%M:%S")
       << "." << std::setw(6) << std::setfill('0') << us.count(); // 6 basamaklı mikrosaniye
    return ss.str();
}

std::string getDateForFilename()
{
    auto now = std::chrono::system_clock::now();
    auto time_t_now = std::chrono::system_clock::to_time_t(now);
    struct tm *timeinfo = localtime(&time_t_now);

    std::ostringstream ss;
    ss << std::put_time(timeinfo, "%Y%m%d");
    return ss.str();
}

std::string ip_to_string(uint32_t ip)
{
    struct in_addr addr;
    addr.s_addr = ip;
    return std::string(inet_ntoa(addr));
}

uint64_t packet_count{0};
uint64_t byte_count{0};
std::mutex push_lock;

struct WorkerArgs
{
    uint16_t port_id;
    uint16_t queue_id;
    PartitionManager *partition;
};

void check_nic_capabilities(uint16_t port_id)
{
    struct rte_eth_dev_info dev_info;
    if (rte_eth_dev_info_get(port_id, &dev_info) != 0)
    {
        printf("Error getting device info\n");
        return;
    }

    printf("\n=== NIC Capabilities ===\n");
    printf("Driver name: %s\n", dev_info.driver_name);
    printf("Max RX queues: %u\n", dev_info.max_rx_queues);

    struct rte_flow_error error;
    struct rte_flow_attr attr = {};
    attr.ingress = 1;

    struct rte_flow_item pattern[2] = {};
    pattern[0].type = RTE_FLOW_ITEM_TYPE_ETH;
    pattern[1].type = RTE_FLOW_ITEM_TYPE_END;

    struct rte_flow_action_queue queue = {.index = 0};
    struct rte_flow_action action[2] = {};
    action[0].type = RTE_FLOW_ACTION_TYPE_QUEUE;
    action[0].conf = &queue;
    action[1].type = RTE_FLOW_ACTION_TYPE_END;

    int ret = rte_flow_validate(port_id, &attr, pattern, action, &error);
    if (ret == 0)
        printf("Flow API: SUPPORTED\n");
    else
        printf("Flow API: NOT SUPPORTED (%s)\n", error.message ? error.message : "unknown");
    printf("========================\n\n");
}

// Her partition için multicast IP + UDP dst_port eşleşen paketleri NIC seviyesinde
// doğrudan o partition'a ayrılmış queue'ya yönlendirir (RSS hash'e gerek kalmaz).
static bool setup_rte_flow_rules(uint16_t port_id, const std::vector<PartitionConfig> &partition_configs, bool drop_unmatched)
{
    struct rte_flow_error error;

    for (size_t i = 0; i < partition_configs.size(); i++)
    {
        const auto &pconf = partition_configs[i];

        struct rte_flow_attr attr = {};
        attr.ingress = 1;
        attr.priority = 0;

        struct rte_flow_item_ipv4 ipv4_spec = {}, ipv4_mask = {};
        inet_pton(AF_INET, pconf.multicastGroup.c_str(), &ipv4_spec.hdr.dst_addr);
        ipv4_mask.hdr.dst_addr = 0xFFFFFFFF;

        struct rte_flow_item_udp udp_spec = {}, udp_mask = {};
        udp_spec.hdr.dst_port = rte_cpu_to_be_16(static_cast<uint16_t>(pconf.multicastPort));
        udp_mask.hdr.dst_port = 0xFFFF;

        struct rte_flow_item pattern[] = {
            {RTE_FLOW_ITEM_TYPE_ETH, nullptr, nullptr, nullptr},
            {RTE_FLOW_ITEM_TYPE_IPV4, &ipv4_spec, nullptr, &ipv4_mask},
            {RTE_FLOW_ITEM_TYPE_UDP, &udp_spec, nullptr, &udp_mask},
            {RTE_FLOW_ITEM_TYPE_END, nullptr, nullptr, nullptr},
        };

        struct rte_flow_action_queue queue_action = {.index = static_cast<uint16_t>(i)};
        struct rte_flow_action actions[] = {
            {RTE_FLOW_ACTION_TYPE_QUEUE, &queue_action},
            {RTE_FLOW_ACTION_TYPE_END, nullptr},
        };

        struct rte_flow *flow = rte_flow_create(port_id, &attr, pattern, actions, &error);
        if (!flow)
        {
            printf("rte_flow_create failed for partition %zu (%s): %s\n",
                   i, pconf.partitionName.c_str(), error.message ? error.message : "unknown");
            return false;
        }
        printf("rte_flow rule: %s (%s:%d) -> queue %zu\n",
               pconf.partitionName.c_str(), pconf.multicastGroup.c_str(), pconf.multicastPort, i);
    }

    if (!drop_unmatched)
    {
        app_logger->warn("rte_flow: catch-all DROP kapalı; eşleşmeyen paketler queue 0'da örneklenecek");
        return true;
    }

    // Catch-all DROP — eşleşmeyen tüm paketleri düşür
    struct rte_flow_attr drop_attr = {};
    drop_attr.ingress = 1;
    drop_attr.priority = 1;

    struct rte_flow_item drop_pattern[] = {
        {RTE_FLOW_ITEM_TYPE_END, nullptr, nullptr, nullptr},
    };
    struct rte_flow_action drop_actions[] = {
        {RTE_FLOW_ACTION_TYPE_DROP, nullptr},
        {RTE_FLOW_ACTION_TYPE_END, nullptr},
    };

    struct rte_flow *drop_flow = rte_flow_create(port_id, &drop_attr, drop_pattern, drop_actions, &error);
    if (!drop_flow)
        printf("Warning: catch-all DROP rule could not be created: %s\n",
               error.message ? error.message : "unknown");
    else
        printf("rte_flow catch-all DROP rule created\n");

    return true;
}

// rte_flow modunda her queue kendi partition'ına adanmıştır; IP/port'a göre partition arama gerekmez.
int rte_flow_queue_worker(void *arg)
{
    WorkerArgs *args = (WorkerArgs *)arg;
    PartitionManager *partition = args->partition;
    const uint16_t expected_port = static_cast<uint16_t>(partition->GetPort());

    struct rte_mbuf *bufs[BURST_SIZE];
    uint64_t stray_count = 0;

    while (running)
    {
        uint16_t nb_rx = rte_eth_rx_burst(args->port_id, args->queue_id,
                                          bufs, BURST_SIZE);

        for (uint16_t i = 0; i < nb_rx; i++)
            rte_prefetch0(rte_pktmbuf_mtod(bufs[i], void *));

        for (uint16_t i = 0; i < nb_rx; i++)
        {
            struct rte_mbuf *m = bufs[i];
            uint8_t *data = rte_pktmbuf_mtod(m, uint8_t *);
            struct rte_ether_hdr *eth = (struct rte_ether_hdr *)data;

            if (unlikely(rte_be_to_cpu_16(eth->ether_type) != RTE_ETHER_TYPE_IPV4))
            {
                if (stray_count < 10)
                    app_logger->warn("STRAY [{} q{}] IPv4 olmayan çerçeve: ether_type=0x{:04x} len={}{}", partition->GetPartitionName(),
                                     args->queue_id, rte_be_to_cpu_16(eth->ether_type), rte_pktmbuf_pkt_len(m),
                                     rte_be_to_cpu_16(eth->ether_type) == 0x8100 ? " (VLAN etiketli!)" : "");
                stray_count++;
                partition->AddStray();
                rte_pktmbuf_free(m);
                continue;
            }

            struct rte_ipv4_hdr *iph = (struct rte_ipv4_hdr *)(eth + 1);

            if (unlikely(iph->next_proto_id != IPPROTO_UDP))
            {
                stray_count++;
                partition->AddStray();
                rte_pktmbuf_free(m);
                continue;
            }

            uint8_t ihl = (iph->version_ihl & 0x0F) << 2; // options dahil IP header uzunluğu
            struct rte_udp_hdr *udph = (struct rte_udp_hdr *)((uint8_t *)iph + ihl);

            // rte_flow doğru yönlendirdi mi? (sanity check)
            uint16_t dst_port = rte_be_to_cpu_16(udph->dst_port);
            if (unlikely(dst_port != expected_port))
            {
                if (stray_count < 10)
                {
                    char dst[INET_ADDRSTRLEN], src[INET_ADDRSTRLEN];
                    inet_ntop(AF_INET, &iph->dst_addr, dst, sizeof(dst));
                    inet_ntop(AF_INET, &iph->src_addr, src, sizeof(src));
                    app_logger->warn("STRAY [{} q{}] {} -> {}:{} (beklenen port {})", partition->GetPartitionName(),
                                     args->queue_id, src, dst, dst_port, expected_port);
                }
                stray_count++;
                partition->AddStray();
                rte_pktmbuf_free(m);
                continue;
            }

            uint16_t udp_len = rte_be_to_cpu_16(udph->dgram_len);
            if (unlikely(udp_len < sizeof(struct rte_udp_hdr)))
            {
                rte_pktmbuf_free(m);
                continue;
            }

            uint8_t *udp_payload = (uint8_t *)(udph + 1);
            uint16_t udp_payload_len = udp_len - sizeof(struct rte_udp_hdr);

            partition->processPacket(udp_payload, udp_payload_len);
            rte_pktmbuf_free(m);
        }
    }

    if (stray_count > 0)
        printf("[Queue %u / %s] Toplam stray packet: %lu\n",
               args->queue_id, partition->GetPartitionName().c_str(), stray_count);

    return 0;
}

int rss_queue_worker(void *arg)
{
    WorkerArgs *args = (WorkerArgs *)arg;
    struct rte_mbuf *bufs[BURST_SIZE];

    while (running)
    {
        uint16_t nb_rx = rte_eth_rx_burst(args->port_id, args->queue_id,
                                          bufs, BURST_SIZE);

        for (uint16_t i = 0; i < nb_rx; i++)
        {
            struct rte_mbuf *m = bufs[i];

            uint8_t *data = rte_pktmbuf_mtod(m, uint8_t *);
            struct rte_ether_hdr *eth = (struct rte_ether_hdr *)data;
            struct rte_ipv4_hdr *iph = (struct rte_ipv4_hdr *)(eth + 1);
            struct rte_udp_hdr *udph = (struct rte_udp_hdr *)((uint8_t *)iph +
                                                              sizeof(struct rte_ipv4_hdr));

            uint16_t dst_port = rte_be_to_cpu_16(udph->dst_port);
            // std::cout << "packet received " << dst_port << std::endl;
            if (iph->dst_addr == pay_mcast_ip_n)
            {
                uint8_t *udp_payload = (uint8_t *)(udph + 1);
                uint16_t udp_payload_len = rte_be_to_cpu_16(udph->dgram_len) -
                                           sizeof(struct rte_udp_hdr);

                for (auto &pt : partitions)
                {
                    if (pt->GetPort() == dst_port)
                    {
                        pt->processPacket(udp_payload, udp_payload_len);
                        break;
                    }
                }

                //                partitions[dst_port]->processPacket(udp_payload, udp_payload_len);
            }

            rte_pktmbuf_free(m); // her koşulda mbuf free
        }
    }

    return 0;
}

void cancel_all_tickets()
{
    auto tickets = TicketStore::Instance().GetAllTickets();
    for (auto ticket : tickets)
    {
        if (ticket->GetLeavesQty() > 0)
        {
            ticket->GetRunner()->Cancel("EOD");
        }
    }
}

/* Gün sonu kontrolleri yapiliyor.. Acik ticketlar iptal edilip program kapatilacak.. */
void CheckEOD()
{
    if (!isEndOfDayHandled && MarketTimeManager::instance().GetHour() == 17 && MarketTimeManager::instance().GetMinute() == 57)
    {
        isEndOfDayHandled = true;
        cancel_all_tickets();
    }
    else if (isEndOfDayHandled && MarketTimeManager::instance().GetHour() == 17 && MarketTimeManager::instance().GetMinute() == 59)
    {
        running = false; // bu loop_func da handle edilir..
    }
}

long loop_counter(0);

std::chrono::steady_clock::time_point targetExecutionTime = std::chrono::steady_clock::time_point::min();
std::chrono::milliseconds oneSecond(1000);
auto lastTimeChecked = std::chrono::steady_clock::now();

uint64_t prev_rte_tsc = 0;
bool all_glimpse_completed = false;

struct rte_eth_stats stats;
int glimpse_cnt = 0;
int ouch_cnt = 0;
int ms100_cnt = 0;

void main_loop_tick(uint64_t now_cycles, uint64_t &last_ts, uint64_t hz)
{
    if (now_cycles - prev_rte_tsc >= ms_cycles)
    {
        prev_rte_tsc = now_cycles;

        ouch_cnt++;
        ms100_cnt++;

        if (ms100_cnt == 100)
        {
            ms100_cnt = 0;

            // CheckEOD();
        }

        if (ouch_cnt == 500)
        {
            ouch_cnt = 0;
            auto accounts = AccountManager::GetInstance().GetAllAccounts();
            for (auto &acc : accounts)
            {
                if (acc->IsEnabled())
                {
                    if (acc->GetVIOPClient() != nullptr)
                        acc->GetVIOPClient()->Run();

                    if (acc->GetPAYClient() != nullptr)
                        acc->GetPAYClient()->Run();
                }
            }
        }

        auto nowx = std::chrono::steady_clock::now();
        if (targetExecutionTime == std::chrono::steady_clock::time_point::min() ||
            nowx >= targetExecutionTime)
        {

            auto accounts = AccountManager::GetInstance().GetAllAccounts();
            for (auto &acc : accounts)
            {
                if (acc->IsEnabled())
                {
                    if (acc->GetVIOPClient() != nullptr)
                        acc->GetVIOPClient()->CheckHeartbeat(nowx);

                    if (acc->GetPAYClient() != nullptr)
                        acc->GetPAYClient()->CheckHeartbeat(nowx);
                }
            }

            targetExecutionTime = nowx + oneSecond;

            // Restart mutabakati: replay susunca geri kurulan ticket'lari
            // kapatir. Isini bitirince kendisi no-op olur.
            RestoreManager::GetInstance().Sweep();

            auto sys_now = std::chrono::system_clock::now();
            std::time_t now_time = std::chrono::system_clock::to_time_t(sys_now);
            std::tm *local_time = std::localtime(&now_time);

            // çıkış saati kontrolü
            if (local_time->tm_hour == 21 && local_time->tm_min == 50)
            {
                app_logger->info("Time to terminate spread engine");
                running = false;
                return;
            }

            //  std::cout << packet_count << " packets, " << byte_count << " bytes received so far." << std::endl;
        }
    }
}

// Önceden serialize edilmiş bir payload'ı kuyruğa sokmak için
struct RawPayload : IGatewaySerializable
{
    explicit RawPayload(std::vector<uint8_t> d) : data_(std::move(d)) {}
    std::vector<uint8_t> serialize() const override { return data_; }
    std::vector<uint8_t> data_;
};

void handle_gateway_msg(const std::vector<uint8_t> &data)
{
    // Envelope deserialization
    const spreadgw::Envelope *env = flatbuffers::GetRoot<spreadgw::Envelope>(data.data());

    if (!env || !env->content())
    {
        app_logger->error("handle_gateway_msg: Envelope or content is invalid.");
        return;
    }

    auto content_type = env->content_type();
    //  const void *content_ptr = env->content();

    switch (content_type)
    {

    case spreadgw::MessageContent_Job:
    {
        auto job = env->content_as_Job();
        if (!job)
        {
            app_logger->error("Job content is invalid.");
            return;
        }

        auto bot = BotStore::Instance().GetBot(job->JobID());
        if (bot)
        {
            BotFactory::UpdateBot(job);
            app_logger->info("Bot updated: ID={}, Name={}, Type={}", bot->GetID(), bot->GetName(), static_cast<int>(bot->GetType()));
            return;
        }
        else
        {
            bot = BotFactory::CreateBot(job);
            if (bot)
            {
                BotStore::Instance().AddBot(bot);
                bot->Start();
                app_logger->info("Bot created: ID={}, Name={}, Type={}", bot->GetID(), bot->GetName(), static_cast<int>(bot->GetType()));
            }
            else
            {
                app_logger->error("Failed to create bot from job: ID={}, Name={}", job->JobID(), job->Name()->str());
            }
        }
        break;
    }

    case spreadgw::MessageContent_NewTicket:
    {
        auto upticket = env->content_as_NewTicket();

        if (!upticket)
        {
            app_logger->error("NewTicket content is invalid.");
            return;
        }

        auto ticket = TicketStore::Instance().GetTicket(upticket->ticket_id());
        if (ticket == nullptr)
        {
            ticket = std::make_shared<BaseTicket>();
            ticket->SetTicketID(upticket->ticket_id());
            ticket->SetAccountID(upticket->account_id());
            ticket->SetTicker(upticket->ticker()->str());
            ticket->SetPairID(upticket->pair_id());
            ticket->SetSide(upticket->side()->str());
            ticket->SetQuantity(upticket->quantity());
            ticket->SetLeavesQty(upticket->quantity());
            ticket->SetSpread(upticket->spread());
            ticket->SetTimeStamp(std::chrono::system_clock::now());
            ticket->SetOwner(upticket->owner()->str());
            ticket->SetExecType(ToExecutionType(upticket->exec_type()));
            ticket->SetExecParams(upticket->exec_param()->str());
            // std::cout << "New Ticket Received: " << ticket->GetTicketID() << ", Ticker: " << ticket->GetTicker() << ", Side: " << ticket->GetSide() << ", Qty: " << ticket->GetQuantity() << std::endl;
            auto pairDef = PairStore::GetInstance().GetPairByID(ticket->GetPairID());

            if (pairDef != nullptr)
            {
                auto obook = OrderBookStore::GetInstance().GetBookByID(pairDef->SpotOBookID);
                if (obook != nullptr)
                {
                    if (pairDef->PairType == 0)
                    {
                        //   std::cout << "book state: " << obook->getState() << std::endl;
                        if (ticket->GetAtMarketOpen() == 0 && obook->getState() != "P_SUREKLI_ISLEM")
                        {
                            ticket->SetLeavesQty(0);
                            ticket->SetStatus("Rejected");
                            ticket->SetReason("Book is closed");
                            DSGateway::instance().send_object(ticket);
                            return;
                        }
                    }
                }
                // aciga satis gönderilmiş fakat book aciga satisa kapali
                if (ticket->IsShortSell() && obook->ShortSellRestriction == 1)
                {
                    ticket->SetLeavesQty(0);
                    ticket->SetStatus("Rejected");
                    ticket->SetReason("Short Sell is not allowed for this symbol");
                    DSGateway::instance().send_object(ticket);
                    return;
                }

                auto account = AccountManager::GetInstance().GetAccountById(upticket->account_id());
                if (account == nullptr)
                {
                    app_logger->error("Account definition not found: {}", upticket->account_id());
                    ticket->SetLeavesQty(0);
                    ticket->SetStatus("Rejected");
                    ticket->SetReason("Account definition not found");
                    DSGateway::instance().send_object(ticket);
                    return;
                }
                else if (!account->IsEnabled())
                {
                    ticket->SetLeavesQty(0);
                    ticket->SetStatus("Rejected");
                    ticket->SetReason("Account is disabled");
                    DSGateway::instance().send_object(ticket);
                    return;
                }
                // Runner'lar emir gonderirken client'i null kontrolu yapmadan
                // kullaniyor; gereken kanal kapaliysa ticket'i burada reddet.
                // spot_future (0): VIOP + PAY, future_future: yalnizca VIOP.
                else if (account->GetVIOPClient() == nullptr ||
                         (pairDef->PairType == 0 && account->GetPAYClient() == nullptr))
                {
                    app_logger->error("Ticket {} rejected: required OUCH channel disabled for account {}",
                                      ticket->GetTicketID(), account->GetAccountName());
                    ticket->SetLeavesQty(0);
                    ticket->SetStatus("Rejected");
                    ticket->SetReason("OUCH channel is disabled");
                    DSGateway::instance().send_object(ticket);
                    return;
                }

                ticket->CreateRunner();
                auto runner = ticket->GetRunner();
                if (!runner)
                {
                    app_logger->error("[FATAL] ticket {} has no runner. CreateRunner probably failed.", ticket->GetTicketID());
                    return;
                }

                if (ticket->GetAtMarketOpen() == 1 && obook->getState() != "P_SUREKLI_ISLEM")
                {
                    ticket->SetReady(false);
                    ticket->SetStatus("Waiting M.O.");
                }
                else
                {
                    ticket->SetReady(true);
                    ticket->SetStatus("New");
                }

                TicketStore::Instance().AddTicket(ticket);
                ticket->GetRunner()->Run();
                DSGateway::instance().send_object(ticket);
            }
        }
        else
        {
            app_logger->error("Ticket already exists! ID: {}", upticket->ticket_id());
            return;
        }

        break;
    }

    case spreadgw::MessageContent_ReplaceTicket:
    {
        auto upticket = env->content_as_ReplaceTicket();

        if (!upticket)
        {
            app_logger->error("ReplaceTicket content is invalid.");
            return;
        }

        auto ticket = TicketStore::Instance().GetTicket(upticket->ticket_id());
        if (ticket == nullptr)
        {
            app_logger->error("Ticket not found! Replace failed! {}", upticket->ticket_id());
            return;
        }
        ticket->SetSpread(upticket->spread());
        auto runner = ticket->GetRunner();
        if (runner)
        {
            runner->Run();
        }
        DSGateway::instance().send_object(ticket);

        break;
    }
    case spreadgw::MessageContent_CancelTicket:
    {
        auto ticket = TicketStore::Instance().GetTicket(env->content_as_CancelTicket()->ticket_id());
        if (ticket == nullptr)
        {
            app_logger->error("CancelTicket content is invalid or Ticket not found: {}", env->content_as_CancelTicket()->ticket_id());
            return;
        }

        auto runner = ticket->GetRunner();

        if (runner)
        {
            runner->Cancel("Canceled by user");
            DSGateway::instance().send_object(ticket);
        }
        else
        {
            std::cerr << "Runner null \n";
        }
        break;
    }

    case spreadgw::MessageContent_CancelBistOrder:
    {
        auto man_cancel = env->content_as_CancelBistOrder();
        if (!man_cancel)
        {
            app_logger->error("CancelBistOrder content is invalid.");
            return;
        }
        std::string token = man_cancel->OrderToken()->c_str();
        std::string channel = man_cancel->Channel()->str();
        app_logger->info("Manual Cancel Received : {}", token);
        auto acc = AccountManager::GetInstance().GetAccountById(man_cancel->AccountID());
        if (acc)
        {
            acc->ManualCancelOrder(token, channel);
        }
        else
        {
            app_logger->warn("Account definition not found.");
        }
        break;
    }

    case spreadgw::MessageContent_ManualOrder:
    {
        auto man_order = env->content_as_ManualOrder();

        if (!man_order)
        {
            app_logger->error("ManualOrder content is invalid.");
            return;
        }

        app_logger->info("Manual Order Received : {}, {}, Qty: {}", man_order->Side()->c_str(), man_order->OrderbookID(), man_order->Qty());

        auto acc = AccountManager::GetInstance().GetAccountById(man_order->AccountID());
        if (acc)
        {
            auto &OrderBookStore = OrderBookStore::GetInstance();
            auto obook = OrderBookStore.GetBookByID(static_cast<uint32_t>(man_order->OrderbookID()));
            if (obook)
            {
                std::string market = obook->Product == 3 ? "V" : "S";
                std::string token = OrderTokenManager::GenerateToken(market[0], 0, 0, true, man_order->PairID());
                acc->SendManualBISTOrder(market,
                                         token,
                                         man_order->OrderbookID(),
                                         man_order->Side()->str(),
                                         man_order->Price(),
                                         man_order->Qty());
            }
        }
        else
        {
            app_logger->warn("Account definition not found.");
        }
        break;
    }

    case spreadgw::MessageContent_ReplaceBistOrder:
    {
        auto rep_order = env->content_as_ReplaceBistOrder();

        if (unlikely(!rep_order))
        {
            app_logger->error("ReplaceBistOrder content is invalid.");
            return;
        }

        auto acc = AccountManager::GetInstance().GetAccountById(rep_order->AccountID());
        if (likely(acc))
        {
            std::string token = rep_order->OrderToken()->c_str();
            std::string side = rep_order->Side()->c_str();
            std::string channel = rep_order->Channel()->str();

            acc->ReplaceBISTOrder(token, static_cast<uint32_t>(rep_order->OrderbookID()), side, rep_order->Price(), rep_order->Qty(), channel);
        }

        app_logger->info("received Replace BIST Order {}", rep_order->OrderToken()->c_str());
        break;
    }

    case spreadgw::MessageContent_StopOrderUpdate:
    {
        auto stop_order = env->content_as_StopOrderUpdate();

        if (unlikely(!stop_order))
        {
            app_logger->error("StopOrderUpdate content is invalid.");
            return;
        }

        app_logger->info("Stop Order Update Received : ID {}, Status {}", stop_order->StopOrderID(), stop_order->Status());

        auto existing_so = stopOrderManager.Get(stop_order->StopOrderID());
        if (existing_so)
        {
            stopOrderManager.Update(stop_order);
            existing_so->CheckRules();
            DSGateway::instance().send_object(existing_so);
        }
        else
        {
            auto new_so = stopOrderManager.Add(stop_order);
            new_so->Start();
            DSGateway::instance().send_object(new_so);
        }
        break;
    }
    case spreadgw::MessageContent_CancelStopOrder:
    {
        auto cancel_msg = env->content_as_CancelStopOrder();

        if (unlikely(!cancel_msg))
        {
            app_logger->error("CancelStopOrder content is invalid.");
            return;
        }

        app_logger->info("Stop Order cancel Received : ID {}", cancel_msg->stop_order_id());

        auto existing_so = stopOrderManager.Get(cancel_msg->stop_order_id());
        if (existing_so)
        {
            existing_so->Cancel();
            DSGateway::instance().send_object(existing_so);
        }
        else
        {
            app_logger->info("Stop Order not found to cancel. ID {}", cancel_msg->stop_order_id());
        }
        break;
    }
    case spreadgw::MessageContent_LadderSubscribe:
    {
        auto req = env->content_as_LadderSubscribe();
        if (!req)
            break;

        long book_id = req->orderbook_id();
        auto books = (book_id == 0)
                         ? OrderBookStore::GetInstance().GetAllBooks()
                         : std::vector<std::shared_ptr<OrderBook>>{OrderBookStore::GetInstance().GetBookByID(book_id)};

        for (auto &book : books)
        {
            if (!book)
                continue;
            auto batch = book->GetLadderBatch();
            if (!batch)
                continue;

            // Önce snapshot gönder, sonra delta akışını aç
            auto snap_payload = std::make_shared<RawPayload>(batch->serializeSnapshot());
            DSGateway::instance().send_object(snap_payload);
            batch->subscribe();
        }
        app_logger->info("LadderSubscribe: book_id={}", book_id);
        break;
    }

    case spreadgw::MessageContent_LadderUnsubscribe:
    {
        auto req = env->content_as_LadderUnsubscribe();
        if (!req)
            break;

        long book_id = req->orderbook_id();
        auto books = (book_id == 0)
                         ? OrderBookStore::GetInstance().GetAllBooks()
                         : std::vector<std::shared_ptr<OrderBook>>{OrderBookStore::GetInstance().GetBookByID(book_id)};

        for (auto &book : books)
        {
            if (!book)
                continue;
            auto batch = book->GetLadderBatch();
            if (batch)
                batch->unsubscribe();
        }
        app_logger->info("LadderUnsubscribe: book_id={}", book_id);
        break;
    }

    case spreadgw::MessageContent_GenericMsg:
    {
        auto req = env->content_as_GenericMsg();
        if (!req)
            break;
        auto msg = req->msg()->str();
        auto params = req->parameters()->str();
        app_logger->info("GenericMsg received: {}, params: {}", msg, params);
        if (msg == "reload_pairs")
        {
            PairStore::GetInstance().Init();
            app_logger->info("Pairs reloaded.");
        }
        break;
    }
    default:
        app_logger->error("Unknown content_type: {}", static_cast<int>(content_type));
        break;
    }
}

int main(int argc, char *argv[])
{
    if (mlockall(MCL_CURRENT | MCL_FUTURE) != 0)
    {
        perror("mlockall failed");
        exit(1);
    }

    std::signal(SIGINT, signal_handler);  // Signal handler bağlanıyor
    std::signal(SIGTERM, signal_handler); // Signal handler bağlanıyor
    std::signal(SIGPIPE, SIG_IGN);        // Karşı taraf soketi kapatınca process'in ölmesini önle

    // Log dizinleri oluştur

    const std::string filename = "/etc/spread_engine/config.json";
    config = readConfigFile(filename);
    loggers_cpu_core_id = config.loggers_cpu_core_id;
    gateway_cpu_core_id = config.gateway_cpu_core_id;
    app_logger = std::make_shared<Logger>("app", true, LogLevel::INFO);

    auto &gateway = DSGateway::instance();
    gateway.on_receive(handle_gateway_msg);
    gateway.on_disconnect([]()
                          {
        // Client kopunca tüm ladder aboneliklerini sıfırla
        for (auto &book : OrderBookStore::GetInstance().GetAllBooks())
        {
            auto batch = book->GetLadderBatch();
            if (batch) batch->unsubscribe();
        }
        app_logger->info("DSGateway: All ladder subscriptions reset."); });

    std::thread startup_thread([]
                               { DSGateway::instance().start(); });

    if (validateConfig(config))
    {
        std::filesystem::create_directories(config.data_path);
        app_logger->info("******** Application started *************** ");
    }
    else
    {
        app_logger->error("Invalid configuration!");
        std::cerr << "Geçersiz konfigürasyon!" << std::endl;
        return 1;
    }

    /*auto &feedManager = FeedManager::getInstance();
    if (!feedManager.initFromConfig(filename))
    {
        std::cerr << "Failed to initialize FeedManager" << std::endl;
        return 1;
    }*/

    struct in_addr addr;
    inet_pton(AF_INET, config.pay_mcast_ip.c_str(), &addr);
    pay_mcast_ip_n = addr.s_addr;

    struct in_addr viop_addr;
    inet_pton(AF_INET, config.viop_mcast_ip.c_str(), &viop_addr);
    viop_mcast_ip_n = viop_addr.s_addr;

    app_logger->info("PAY Multicast IP: {} -> 0x{:08x}",
                     config.pay_mcast_ip, pay_mcast_ip_n);

    inet_pton(AF_INET, config.viop_mcast_ip.c_str(), &addr);
    viop_mcast_ip_n = addr.s_addr;

    app_logger->info("VIOP Multicast IP: {} -> 0x{:08x}",
                     config.viop_mcast_ip, viop_mcast_ip_n);

    for (auto &pconf : config.partitions)
    {
        std::cout << "Partition starting " << pconf.partitionName << std::endl;
        partitions.emplace_back(std::make_unique<PartitionManager>(pconf.partitionName, pconf.multicastPort, config.capture));
    }

    PairStore::GetInstance().Init();
    if (!ForeksFeed::GetInstance().Init())
    {
        std::cout << "Foreks verisi alınamadı.\n";
        app_logger->error("Foreks web service call failed.");
    }

    std::cout << "Initializing DPDK ..." << std::endl;

    int ret_init = rte_eal_init(argc, argv);
    if (ret_init < 0)
        rte_exit(EXIT_FAILURE, "EAL initialization failed\n");

    // dpdk nin kullandigi argümanları at
    argc -= ret_init;
    argv += ret_init;

    std::string price_limit_date; // boş = CURRENT_DATE, dolu = "YYYY-MM-DD"
    for (int i = 1; i < argc; i++)
    {
        if (strcmp(argv[i], "-date") == 0 && i + 1 < argc)
        {
            price_limit_date = argv[i + 1];
            i++;
        }
    }

    /*---------------------------------------------------------------*/

    hz = rte_get_tsc_hz();
    ms_cycles = hz / 1000;
    us_cycles = hz / 1000000;
    uint64_t last_ts = rte_get_timer_cycles(); // başlangıç timestamp'i

    global_mbuf_pool = rte_pktmbuf_pool_create("MBUF_POOL", NUM_MBUFS,
                                               MBUF_CACHE_SIZE, 0, RTE_MBUF_DEFAULT_BUF_SIZE, rte_socket_id());

    int num_queues = config.partitions.size();

    const bool use_rte_flow = config.use_rte_flow;

    struct rte_eth_conf port_conf = {};
    port_conf.rxmode.max_lro_pkt_size = RTE_ETHER_MAX_LEN;
    port_conf.rxmode.offloads = 0;
    port_conf.link_speeds = RTE_ETH_LINK_SPEED_AUTONEG;
    port_conf.intr_conf.lsc = 0; // Link status change
    port_conf.intr_conf.rxq = 0; // RX queue interrupt kapali
    port_conf.intr_conf.rmv = 0; // Device removal

    if (use_rte_flow)
    {
        // rte_flow modunda RSS hash gerekmez; flow kuralları paketi doğrudan queue'ya yönlendirir
        port_conf.rxmode.mq_mode = rte_eth_rx_mq_mode::RTE_ETH_MQ_RX_NONE;
        printf("Mode: rte_flow (NIC-level multicast filtering)\n");
    }
    else
    {
        // RSS ayarı.. her udp port için bir kuyruk
        port_conf.rxmode.mq_mode = rte_eth_rx_mq_mode::RTE_ETH_MQ_RX_RSS;
        port_conf.rx_adv_conf.rss_conf.rss_key = NULL;
        port_conf.rx_adv_conf.rss_conf.rss_key_len = 0;
        port_conf.rx_adv_conf.rss_conf.rss_hf =
            RTE_ETH_RSS_UDP |
            RTE_ETH_RSS_NONFRAG_IPV4_UDP;
        printf("Mode: RSS\n");
    }

    struct rte_eth_rxconf rx_conf = {};
    rx_conf.rx_drop_en = 1; // Drop yerine discard yap

    int ret = rte_eth_dev_configure(RX_PORT, num_queues, 1, &port_conf);
    if (ret < 0)
        rte_exit(EXIT_FAILURE, "rte_eth_dev_configure() failed\n");
    for (int q = 0; q < num_queues; q++)
    {
        ret = rte_eth_rx_queue_setup(RX_PORT, q, RX_RING_SIZE,
                                     rte_eth_dev_socket_id(RX_PORT),
                                     nullptr, global_mbuf_pool);
        if (ret < 0)
            rte_exit(EXIT_FAILURE, "rte_eth_rx_queue_setup() failed for queue %d: %s\n", q, rte_strerror(-ret));
    }
    // TX queue setup
    ret = rte_eth_tx_queue_setup(RX_PORT, 0, TX_RING_SIZE,
                                 rte_eth_dev_socket_id(RX_PORT),
                                 nullptr);
    if (ret < 0)
        rte_exit(EXIT_FAILURE, "rte_eth_tx_queue_setup() failed\n");

    ret = rte_eth_dev_start(RX_PORT);
    if (ret < 0)
        rte_exit(EXIT_FAILURE, "rte_eth_dev_start() failed: %s\n", rte_strerror(-ret));
    rte_eth_promiscuous_enable(RX_PORT);

    check_nic_capabilities(RX_PORT);

    if (use_rte_flow)
    {
        if (!setup_rte_flow_rules(RX_PORT, config.partitions, config.rte_flow_drop_unmatched))
            rte_exit(EXIT_FAILURE, "rte_flow rule setup failed\n");

        // Port start ile flow kurulumu arasında, kural yokken tüm trafik queue 0'a düşer
        // (MQ_RX_NONE). Worker'lar başlamadan bu birikmiş paketleri at; aksi halde
        // queue 0'ın worker'ı bunları STRAY olarak görür.
        uint64_t drained_total = 0;
        struct rte_mbuf *drain_bufs[BURST_SIZE];
        for (int q = 0; q < num_queues; q++)
        {
            uint64_t drained = 0;
            uint16_t n;
            while ((n = rte_eth_rx_burst(RX_PORT, q, drain_bufs, BURST_SIZE)) > 0)
            {
                rte_pktmbuf_free_bulk(drain_bufs, n);
                drained += n;
            }
            if (drained > 0)
                printf("rte_flow: queue %d -> flow kurulumu öncesi %lu paket atıldı\n", q, drained);
            drained_total += drained;
        }
        app_logger->info("rte_flow: flow kurulumu öncesi biriken {} paket atıldı", drained_total);
    }

    std::cout << "Started DPDK receiver on port " << RX_PORT << std::endl;
    app_logger->info("Started DPDK receiver on port {}", RX_PORT);
    uint16_t rx_port = 0;

    unsigned main_lcore = rte_get_main_lcore();
    unsigned rx_core = rte_get_next_lcore(main_lcore, 1, 0);

    // rte_eal_remote_launch(packet_receiver, &rx_port, rx_core);
    // Her queue için AYRI THREAD başlat
    unsigned lcore_id;
    int queue_id = 0;


    RTE_LCORE_FOREACH_WORKER(lcore_id)
    {
        if (queue_id >= num_queues)
            break;

        // rte_flow modunda her queue belirli bir partition'a adanmış (partitions[i] <-> queue i)
        WorkerArgs *args = new WorkerArgs{RX_PORT, (uint16_t)queue_id,
                                          use_rte_flow ? partitions[queue_id].get() : nullptr};

        // Her worker kendi queue'sunu okur
        rte_eal_remote_launch(use_rte_flow ? rte_flow_queue_worker : rss_queue_worker, args, lcore_id);

        printf("Thread baslatildi: Queue %d -> Core %u (%s)\n",
               queue_id, lcore_id,
               use_rte_flow ? partitions[queue_id]->GetPartitionName().c_str() : "RSS");

        queue_id++;
    }

    struct rte_eth_link link;
    rte_eth_link_get_nowait(rx_port, &link);
    if (link.link_status)
        printf("Link is UP\n");
    else
        printf("Link is DOWN\n");

    int i = 0;
    RTE_LCORE_FOREACH(i)
    {
        std::cout << "Enabled lcore: " << i << std::endl;
    }

    //    auto reader = std::make_unique<RawPacketReader>("ens1f0np0");
    // auto reader = std::make_unique<RawPacketReader>(config.raw_packet_interface, config.raw_packet_cpu_core_id);

    // OUCH hesaplari burada yalnizca KURULUYOR; baglanti glimpse snapshot'i
    // ve restore tamamlandiktan sonra aciliyor. Eskiden StartAllAccounts
    // hemen burada cagriliyordu: login'den sonra gelen replay, order book'lar
    // ve ticket'lar henuz yokken akip bosa gidiyordu.
    const std::string accounts_file = "/etc/spread_engine/accounts.json";
    AccountManager::GetInstance().Init(accounts_file);

    {
        if (!price_limit_date.empty())
        {
            // -date verildiyse (geliştirme/test amaçlı) DB'den oku
            auto limits = PostgreDB::getInstance().getDailyPriceLimits(price_limit_date);
            app_logger->info("Loaded {} daily price limits from DB (date: {})",
                             limits.size(), price_limit_date);
            PriceLimitStore::GetInstance().Load(std::move(limits));
        }
        else
        {
            // Önce data_path/book_limits altındaki günlük dosyaya bakılır, yoksa API'den okunur
            const std::string url = "https://45.132.181.116:4431/symbols";
            const std::string api_key = "bw_api_67db8bdf-dfbf-4b0a-8523-37154484f85c";
            bool ok = PriceLimitStore::GetInstance().LoadDaily(config.data_path, url, api_key);
            app_logger->info("Loaded {} daily price limits (success: {})",
                             PriceLimitStore::GetInstance().Size(), ok);
        }
    }

    std::vector<std::unique_ptr<GlimpseClient>> glimpse_clients;

    for (auto &part_conf : config.partitions)
    {
        std::string pname = part_conf.partitionName;
        std::string glimpse_name = part_conf.partitionName;
        auto gc = std::make_unique<GlimpseClient>(glimpse_name);
        gc->captureEnabled = config.capture.glimpse;
        gc->captureDir = captureSessionDir(config.capture);
        gc->RemoteAddress = part_conf.glimpseIP;
        gc->Port = part_conf.glimpsePort;
        gc->UserName = part_conf.glimpseUser;
        gc->Password = part_conf.glimpsePass;
        for (auto &pt : partitions)
        {
            if (pt->GetPort() == part_conf.multicastPort)
            {
                gc->partition = pt.get();
                break;
            }
        }
        gc->validSymbols = &config.symbols;
        glimpse_clients.push_back(std::move(gc));
    }

    /*Tüm glimpse lerin snapshotları tamamlanınca devam edicez*/
    bool all_done = false;
    while (!all_done)
    {
        all_done = true;

        for (auto &client : glimpse_clients)
        {
            client->Run();
            if (!client->IsCompleted())
                all_done = false;
        }
    }
    /**************************************/
    OrderBookStore::GetInstance().InitPrevCloses();
    stopOrderManager.InitFromDB();

    // Order book'lar hazir, OUCH oturumu henuz acilmadi: restart oncesinden
    // kalan ticket/emir/gerceklesme durumunu simdi geri kur ki borsanin
    // replay'i bos bir dunyaya dusmesin.
    RestoreManager::GetInstance().Load(price_limit_date);

    AccountManager::GetInstance().StartAllAccounts();

    std::cout << "Starting main loop..." << std::endl;
    app_logger->info("Starting main loop...");
    auto last_diag = std::chrono::steady_clock::now();
    while (running)
    {
        //  loop_counter++;
        uint64_t now = rte_get_timer_cycles();
        main_loop_tick(now, last_ts, hz);

        // Teşhis: 10 sn'de bir NIC ve partition başına multicast/işleme sayaçları
        if (std::chrono::steady_clock::now() - last_diag >= std::chrono::seconds(10))
        {
            last_diag = std::chrono::steady_clock::now();
            struct rte_eth_stats st{};
            struct rte_eth_link link{};
            rte_eth_link_get_nowait(RX_PORT, &link);
            if (rte_eth_stats_get(RX_PORT, &st) == 0)
            {
                // ipackets kümülatif; queue başına sayılar partition DIAG satırlarındaki pkts değerleridir
                app_logger->info("DIAG NIC link={} speed={} ipackets={} ibytes={} imissed={} ierrors={} nombuf={}",
                                 link.link_status ? "UP" : "DOWN", link.link_speed, st.ipackets, st.ibytes,
                                 st.imissed, st.ierrors, st.rx_nombuf);
            }
            for (auto &pt : partitions)
                pt->LogDiagnostics();
        }
        // std::this_thread::yield();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    app_logger->info("Exiting main loop...");

    /*  reader->Stop();
      reader.reset();*/
    AccountManager::GetInstance().StopAllAccounts();

    std::cout << "All accounts are stopped..." << std::endl;
    gateway.stop();
    std::cout << "Gateway stopped..." << std::endl;
    //  startup_thread.join();
    rte_eal_wait_lcore(rx_core);
    rte_eth_dev_stop(RX_PORT);
    rte_eth_dev_close(RX_PORT);
    app_logger->info("Application terminated.");
    app_logger.reset();
    return EXIT_SUCCESS;
}