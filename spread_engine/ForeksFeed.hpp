#pragma once

#include <string>
#include <unordered_map>
#include <optional>
#include <vector>
#include <cpr/cpr.h>
#include <nlohmann/json.hpp>

struct Security
{
    std::string ticker;
    std::string desc;
    std::string desc_en;
    std::string code;
    std::string isin;
    std::string currency;
    double multiplier;
};

class ForeksFeed
{
public:
    static ForeksFeed &GetInstance()
    {
        static ForeksFeed inst;
        return inst;
    }

    bool Init()
    {
        const std::string url = "https://feed-definition.foreks.com/symbol/search?domain=VIOP&exchange=BIST&securityType=Future&status=ACTIVE";

        auto r = cpr::Get(cpr::Url{url});
        if (r.status_code != 200)
        {
            return false;
        }

        try
        {
            auto json = nlohmann::json::parse(r.text);
            for (const auto &item : json)
            {
                Security s;
                s.ticker = item.value("ticker", "");
                s.desc = item.value("securityDesc", "");
                s.desc_en = item.value("securityDescEn", "");
                s.code = item.value("code", "");
                s.isin = item.value("ISIN", "");
                s.currency = item.value("currency", "");
                s.multiplier = item.value("multiplier", 1.0);

                data_[s.ticker] = s;
            }
            return true;
        }
        catch (...)
        {
            return false;
        }
    }

    std::optional<Security> Get(const std::string &ticker) const
    {
        auto it = data_.find(ticker);
        if (it != data_.end())
        {
            return it->second;
        }
        return std::nullopt;
    }

    const std::unordered_map<std::string, Security> &All() const
    {
        return data_;
    }

private:
    std::unordered_map<std::string, Security> data_;

    ForeksFeed() = default;
    ~ForeksFeed() = default;
    ForeksFeed(const ForeksFeed &) = delete;
    ForeksFeed &operator=(const ForeksFeed &) = delete;
};