#pragma once

#include <string>
#include <nlohmann/json.hpp>

// One-click bracket botu (OCT) parametreleri. Bir bot = bir tıklama; açıldıktan sonra değişmez.
struct oct_parameter
{
    std::string symbol;         // VİOP kontrat kodu (ör. F_AKBNK1226)
    std::string side = "B";     // B: alış ile giriş, S: satış ile giriş
    std::string entry = "limit"; // limit: kendi tarafın en iyi fiyatı, market: karşı fiyat
    int64_t qty = 0;            // kontrat
    int tp_ticks = 0;           // TP: ortalama gerçekleşme ± kademe
    int sl_ticks = 0;           // SL: ortalama gerçekleşme ∓ kademe
    int cancel_ticks = 0;       // >0: bekleyen giriş, fiyat bu kadar kademe uzaklaşınca iptal (0: kapalı)
    bool dry_run = true;        // emir göndermez; dolumları anlık fiyattan simüle eder
    // Endeks tetiği (boş: yok). Doluysa bot önce "armed" bekler; sentetik endeks trigger_window_ms içinde
    // vadelinin trigger_ticks kademesi kadar hareket edince o yönde giriş açılır (side yok sayılır).
    std::string trigger_index;
    int trigger_ticks = 2;
    int trigger_window_ms = 50;

    static constexpr int64_t kMaxQty = 10000;
    static constexpr int kMaxTicks = 500;

    // Geçersizse boş olmayan hata metni döner
    static std::string Parse(const std::string &str, oct_parameter &out)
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

        oct_parameter p;
        try
        {
            p.symbol = j.value("symbol", p.symbol);
            p.side = j.value("side", p.side);
            p.entry = j.value("entry", p.entry);
            p.qty = j.value("qty", p.qty);
            p.tp_ticks = j.value("tp_ticks", p.tp_ticks);
            p.sl_ticks = j.value("sl_ticks", p.sl_ticks);
            p.cancel_ticks = j.value("cancel_ticks", p.cancel_ticks);
            p.dry_run = j.value("dry_run", p.dry_run);
            p.trigger_index = j.value("trigger_index", p.trigger_index);
            p.trigger_ticks = j.value("trigger_ticks", p.trigger_ticks);
            p.trigger_window_ms = j.value("trigger_window_ms", p.trigger_window_ms);
        }
        catch (const std::exception &e)
        {
            return std::string("Parametre tipi hatalı: ") + e.what();
        }

        if (p.symbol.empty())
            return "Kontrat boş";
        if (p.side != "B" && p.side != "S")
            return "Yön B ya da S olmalı";
        if (p.entry != "limit" && p.entry != "market")
            return "Giriş tipi limit ya da market olmalı";
        if (p.qty <= 0 || p.qty > kMaxQty)
            return "Miktar 1–" + std::to_string(kMaxQty) + " arasında olmalı";
        if (p.tp_ticks <= 0 || p.tp_ticks > kMaxTicks)
            return "TP kademe 1–" + std::to_string(kMaxTicks) + " arasında olmalı";
        if (p.sl_ticks <= 0 || p.sl_ticks > kMaxTicks)
            return "SL kademe 1–" + std::to_string(kMaxTicks) + " arasında olmalı";

        if (p.cancel_ticks < 0 || p.cancel_ticks > kMaxTicks)
            return "İptal kademe 0–" + std::to_string(kMaxTicks) + " arasında olmalı";

        if (!p.trigger_index.empty())
        {
            if (p.trigger_ticks < 1 || p.trigger_ticks > 100)
                return "Tetik kademe 1–100 arasında olmalı";
            if (p.trigger_window_ms < 5 || p.trigger_window_ms > 10000)
                return "Tetik penceresi 5–10000 ms arasında olmalı";
        }

        out = std::move(p);
        return {};
    }

    nlohmann::json to_json() const
    {
        return {{"symbol", symbol},     {"side", side},         {"entry", entry},     {"qty", qty},
                {"tp_ticks", tp_ticks}, {"sl_ticks", sl_ticks}, {"cancel_ticks", cancel_ticks},
                {"dry_run", dry_run},   {"trigger_index", trigger_index}, {"trigger_ticks", trigger_ticks},
                {"trigger_window_ms", trigger_window_ms}};
    }

    std::string to_string() const { return to_json().dump(); }
};
