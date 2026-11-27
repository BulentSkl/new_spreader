#pragma once

#include <fstream>
#include <iostream>
#include <vector>
#include <string>
#include <nlohmann/json.hpp>
#include <chrono>
#include <ctime>

using json = nlohmann::json;
 
struct PartitionConfig
{
    std::string partitionName;
    std::string multicastGroup;
    int multicastPort;
    std::string glimpseIP;
    int glimpsePort;
    std::string glimpseUser;
    std::string glimpsePass;
    int cpuCoreId;
    int share = 0; // Varsayılan olarak paylaşım yok
};

// Ham veri kaydı (capture) ayarları.
// config.json:
//   "capture": { "glimpse": false, "multicast": false,
//                "path": "/home/bulent/data/capture", "mmap_size_mb": 256 }
struct CaptureConfig
{
    bool glimpse = false;   // Glimpse snapshot TCP verisini <dir>/<partition>_GLMP.bin'e yaz
    bool multicast = false; // Partition multicast (MoldUDP64) paketlerini mmap logger ile yaz
    std::string path = "/home/bulent/data/capture";
    size_t mmap_size_mb = 256;
    int cpu_core_id = -1; // mmap logger thread'i; loggers_cpu_core_id'den set edilir
};

struct AppConfig
{
    std::string data_path;
    std::string db_path;
    uint8_t loggers_cpu_core_id;
    uint8_t gateway_cpu_core_id;
    uint8_t raw_packet_cpu_core_id;
    std::vector<PartitionConfig> partitions;
    std::vector<std::string> symbols;
    std::string raw_packet_interface;
    std::string pay_mcast_ip;
    std::string viop_mcast_ip;
    bool use_rte_flow = true;
    /// false: eşleşmeyen paketler düşürülmez, queue 0'a düşer ve teşhis logunda örneklenir
    bool rte_flow_drop_unmatched = true;
    CaptureConfig capture;
};

// Tüm capture dosyaları (glimpse + multicast) aynı oturum dizinine düşsün diye
// zaman damgası process başına bir kez hesaplanır: <path>/<YYYYmmdd_HHMM>
inline const std::string &captureSessionDir(const CaptureConfig &cc)
{
    static const std::string dir = [&]
    {
        auto t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
        struct tm ti;
        localtime_r(&t, &ti);
        char ts[32];
        strftime(ts, sizeof(ts), "%Y%m%d_%H%M", &ti);
        return cc.path + "/" + ts;
    }();
    return dir;
}

inline AppConfig readConfigFile(const std::string &filename)
{
    AppConfig config;

    try
    {
        // Dosyayı aç
        std::ifstream file(filename);
        if (!file.is_open())
        {
            std::cerr << "Konfigürasyon dosyası açılamadı: " << filename << std::endl;
            return config; // boş config döndür
        }

        json jsonData;
        file >> jsonData;
        config.data_path = jsonData["data_path"];
        config.db_path = jsonData["db"];
        config.loggers_cpu_core_id = jsonData["loggers_cpu_core_id"];
        config.gateway_cpu_core_id = jsonData["gateway_cpu_core_id"];
        config.raw_packet_interface = jsonData["raw_packet_interface"];
        config.raw_packet_cpu_core_id = jsonData["raw_packet_cpu_core_id"];       
        config.pay_mcast_ip = jsonData["pay_mcast_ip"];
        config.viop_mcast_ip = jsonData["viop_mcast_ip"];
        config.use_rte_flow = jsonData.value("use_rte_flow", true);
        config.rte_flow_drop_unmatched = jsonData.value("rte_flow_drop_unmatched", true);

        config.capture.cpu_core_id = config.loggers_cpu_core_id;
        if (jsonData.contains("capture") && jsonData["capture"].is_object())
        {
            const auto &c = jsonData["capture"];
            config.capture.glimpse = c.value("glimpse", false);
            config.capture.multicast = c.value("multicast", false);
            config.capture.path = c.value("path", config.capture.path);
            config.capture.mmap_size_mb = c.value("mmap_size_mb", config.capture.mmap_size_mb);
        }

        if (jsonData.contains("partitions") && jsonData["partitions"].is_array())
        {

            for (const auto &part : jsonData["partitions"])
            {
                PartitionConfig pconf;
                pconf.partitionName = part["partitionName"];
                pconf.multicastGroup = part["multicastGroup"];
                pconf.multicastPort = part["multicastPort"];
                pconf.glimpseIP = part["glimpseIP"];
                pconf.glimpsePort = part["glimpsePort"];
                pconf.glimpseUser = part["glimpseUser"];
                pconf.glimpsePass = part["glimpsePass"];
                pconf.share = part.value("share", 0);
                //pconf.cpuCoreId = part["cpuCoreId"];
                config.partitions.push_back(pconf);
            }
        }

        if (jsonData.contains("symbols") && jsonData["symbols"].is_array())
        {
            for (const auto &symbol : jsonData["symbols"])
            {
                config.symbols.push_back(symbol);
            }
        }
    }
    catch (const std::exception &e)
    {
        std::cerr << "Konfigürasyon dosyası okunurken hata oluştu: " << e.what() << std::endl;
    }

    return config;
}

inline bool validateConfig(const AppConfig &config)
{
    if (config.partitions.empty())
    {
        std::cerr << "Partition tanımları yapılmamış!" << std::endl;
        return false;
    }

    return true;
}

inline bool isSymbolsValid(const AppConfig &config)
{
    if (config.symbols.empty())
    {
        std::cerr << "Hata: Semboller belirtilmemiş" << std::endl;
        return false;
    }

    for (const auto &symbol : config.symbols)
    {
        if (symbol.empty())
        {
            std::cerr << "Hata: Geçersiz sembol: " << symbol << std::endl;
            return false;
        }
    }

    return true;
}
