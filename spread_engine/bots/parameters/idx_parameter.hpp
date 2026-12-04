#pragma once

#include <string>
#include <nlohmann/json.hpp>

// Endeks arbitraj botu (IDX) parametreleri. Baz puan cinsinden:
//   açılış:  vadeli_bid − endeks_ask ≥ open_basis   → vadeli short + sepet alış
//   kapanış: vadeli_ask − endeks_bid ≤ close_basis  → vadeli alış + sepet satış
struct idx_parameter
{
    std::string index = "XU030";   // indices.indice_name
    std::string future;            // vadeli kontrat sembolü (bir instance = bir vade)
    double open_basis = 0;         // puan
    double close_basis = 0;        // puan
    int64_t max_contracts = 0;     // en fazla açık kontrat
    int64_t batch_contracts = 0;   // tek partide gönderilecek kontrat
    int ticks = 3;                 // aktif fiyat ± kademe (tavan/taban ile sınırlı)
    bool close_only = false;       // yeni pozisyon açma
    int close_only_days = 2;       // vadeye bu kadar iş günü (ve daha az) kala otomatik close-only
    bool dry_run = true;           // emir göndermez; dolumları anlık fiyattan simüle eder
    double multiplier = 10;        // 1 kontrat = multiplier × endeks
    int max_retries = 5;           // dolmayan bacaklar için en fazla yeniden deneme turu
    int retry_delay_ms = 200;      // turlar arası bekleme
    int batch_interval_ms = 1000;  // tamamlanan partiden sonra yeni parti için bekleme

    // Geçersizse boş olmayan hata metni döner
    static std::string Parse(const std::string &str, idx_parameter &out)
    {
        nlohmann::json j;
        try
        {
            j = nlohmann::json::parse(str.empty() ? "{}" : str);
        }
        catch (const std::exception &e)
        {
            return std::string("Parametre JSON hatalı: ") + e.what();
        }
        if (!j.is_object())
            return "Parametre bir JSON nesnesi olmalı";

        idx_parameter p;
        try
        {
            p.index = j.value("index", p.index);
            p.future = j.value("future", p.future);
            p.open_basis = j.value("open_basis", p.open_basis);
            p.close_basis = j.value("close_basis", p.close_basis);
            p.max_contracts = j.value("max_contracts", p.max_contracts);
            p.batch_contracts = j.value("batch_contracts", p.batch_contracts);
            p.ticks = j.value("ticks", p.ticks);
            p.close_only = j.value("close_only", p.close_only);
            p.close_only_days = j.value("close_only_days", p.close_only_days);
            p.dry_run = j.value("dry_run", p.dry_run);
            p.multiplier = j.value("multiplier", p.multiplier);
            p.max_retries = j.value("max_retries", p.max_retries);
            p.retry_delay_ms = j.value("retry_delay_ms", p.retry_delay_ms);
            p.batch_interval_ms = j.value("batch_interval_ms", p.batch_interval_ms);
        }
        catch (const std::exception &e)
        {
            return std::string("Parametre tipi hatalı: ") + e.what();
        }

        if (p.index.empty())
            return "Endeks adı boş";
        if (p.future.empty())
            return "Vadeli sembolü boş";
        if (p.max_contracts <= 0)
            return "Maksimum kontrat > 0 olmalı";
        if (p.batch_contracts <= 0 || p.batch_contracts > p.max_contracts)
            return "Parti büyüklüğü 1 ile maksimum kontrat arasında olmalı";
        if (!(p.open_basis > p.close_basis))
            return "Açılış bazı kapanış bazından büyük olmalı";
        if (p.ticks < 0 || p.ticks > 20)
            return "Kademe 0–20 arasında olmalı";
        if (p.close_only_days < 0 || p.close_only_days > 30)
            return "Close-only gün sayısı 0–30 arasında olmalı";
        if (!(p.multiplier > 0))
            return "Kontrat çarpanı > 0 olmalı";
        if (p.max_retries < 0 || p.max_retries > 100)
            return "Yeniden deneme 0–100 arasında olmalı";
        if (p.retry_delay_ms < 0 || p.batch_interval_ms < 0)
            return "Bekleme süreleri negatif olamaz";

        out = std::move(p);
        return {};
    }

    nlohmann::json to_json() const
    {
        return {{"index", index},
                {"future", future},
                {"open_basis", open_basis},
                {"close_basis", close_basis},
                {"max_contracts", max_contracts},
                {"batch_contracts", batch_contracts},
                {"ticks", ticks},
                {"close_only", close_only},
                {"close_only_days", close_only_days},
                {"dry_run", dry_run},
                {"multiplier", multiplier},
                {"max_retries", max_retries},
                {"retry_delay_ms", retry_delay_ms},
                {"batch_interval_ms", batch_interval_ms}};
    }

    std::string to_string() const { return to_json().dump(); }
};
