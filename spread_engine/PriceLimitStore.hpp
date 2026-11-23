#pragma once
#include <string>
#include <unordered_map>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <sstream>
#include <iomanip>
#include <cpr/cpr.h>
#include <nlohmann/json.hpp>
#include "sp_common.hpp"
#include "utils.hpp"

class PriceLimitStore
{
public:
    static PriceLimitStore &GetInstance()
    {
        static PriceLimitStore instance;
        return instance;
    }

    void Load(std::unordered_map<std::string, double> limits)
    {
        limits_ = std::move(limits);
    }

    // https://<host>/symbols adresinden ticker -> upperLimit map'ini çeker.
    // Başarılı olursa true döner ve store'u günceller.
    bool LoadFromApi(const std::string &url, const std::string &api_key)
    {
        auto r = cpr::Get(cpr::Url{url}, cpr::Header{{"X-Api-Key", api_key}}, cpr::VerifySsl{false});
        if (r.status_code != 200)
        {
            app_logger->error("PriceLimitStore: API request failed, status: {}, error: {}",
                              r.status_code, r.error.message);
            return false;
        }

        std::unordered_map<std::string, double> limits;
        if (!ParseLimitsJson(r.text, limits))
            return false;

        Load(std::move(limits));
        return true;
    }

    // data_path/book_limits/BookLimits_yyyyMMdd.json dosyasından okur.
    // Başarılı olursa true döner ve store'u günceller.
    bool LoadFromFile(const std::string &path)
    {
        std::ifstream file(path);
        if (!file.is_open())
            return false;

        std::stringstream buffer;
        buffer << file.rdbuf();

        std::unordered_map<std::string, double> limits;
        if (!ParseLimitsJson(buffer.str(), limits))
        {
            app_logger->error("PriceLimitStore: failed to parse limits file: {}", path);
            return false;
        }

        Load(std::move(limits));
        return true;
    }

    // Önce data_path/book_limits/BookLimits_yyyyMMdd.json dosyasına bakar, varsa oradan okur.
    // Yoksa API üzerinden okur.
    bool LoadDaily(const std::string &data_path, const std::string &url, const std::string &api_key)
    {
        std::string path = data_path + "/book_limits/BookLimits_" + getCurrentDate_yyyyMMdd() + ".json";
        if (std::filesystem::exists(path))
        {
            app_logger->info("PriceLimitStore: loading limits from file: {}", path);
            if (LoadFromFile(path))
                return true;
            app_logger->error("PriceLimitStore: file load failed, falling back to API: {}", path);
        }

        return LoadFromApi(url, api_key);
    }

    size_t Size() const
    {
        return limits_.size();
    }

    // Sembolün günlük tavan fiyatını döner, bulunamazsa 0.0
    double GetUpperLimit(const std::string &symbol) const
    {
        auto it = limits_.find(symbol);
        if (it != limits_.end())
            return it->second;
        return 0.0;
    }

private:
    PriceLimitStore() = default;

    static bool ParseLimitsJson(const std::string &text, std::unordered_map<std::string, double> &out)
    {
        try
        {
            auto json = nlohmann::json::parse(text);
            for (const auto &item : json)
            {
                std::string ticker = item.value("ticker", "");
                if (ticker.empty())
                    continue;
                out[ticker] = item.value("upperLimit", 0.0);
            }
        }
        catch (const std::exception &e)
        {
            app_logger->error("PriceLimitStore: failed to parse limits JSON: {}", e.what());
            return false;
        }
        return true;
    }

    std::unordered_map<std::string, double> limits_;
};
