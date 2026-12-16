#pragma once
#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
#include <cpr/cpr.h>
#include <zlib.h>
#include "sp_common.hpp"

// Günlük tavan/taban fiyatları Borsa İstanbul'un yayınladığı dosyalardan yüklenir:
//   Pay  : https://borsaistanbul.com/data/thm/YYYY/MM/thmYYYYMMDD1.zip
//          (ISLEM KODU, ALT/UST LIMIT FIYATI, REFERANS FIYATI)
//   VİOP : https://www.borsaistanbul.com/data/vadeli/viopms_YYYYMMDD.csv
//          (SOZLESME KODU, ALT/UST LIMIT, SON UZLASMA FIYATI)
// Dosyalar işlem gününün tarihini taşır (hafta sonu/tatil için yayınlanmaz).
// İndirilen dosyalar <data_path>/book_limits/ altında saklanır; aynı gün yeniden
// başlatmada tekrar indirilmez.
struct PriceLimit
{
    double lower = 0.0;
    double upper = 0.0;
    double reference = 0.0; // Pay: REFERANS FIYATI, VİOP: SON UZLASMA FIYATI
};

class PriceLimitStore
{
public:
    static PriceLimitStore &GetInstance()
    {
        static PriceLimitStore instance;
        return instance;
    }

    // date: YYYYMMDD. Pay (.E) ve VİOP (F_) limitlerini yükler; ikisi de başarılıysa true.
    // Biri başarısız olsa bile diğerinin limitleri yüklenmiş olarak kalır.
    bool LoadDaily(const std::string &data_path, const std::string &date)
    {
        limits_.clear();
        const std::string dir = data_path + "/book_limits";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);

        const std::string y = date.substr(0, 4), m = date.substr(4, 2);

        // Pay piyasası
        bool eq_ok = false;
        {
            const std::string name = "thm" + date + "1.zip";
            std::string zip, csv;
            if (Fetch("https://borsaistanbul.com/data/thm/" + y + "/" + m + "/" + name, dir + "/" + name, zip) &&
                ExtractFirstFile(zip, csv))
            {
                size_t n = ParseCsv(csv, "ISLEM KODU", "ALT LIMIT FIYATI", "UST LIMIT FIYATI", "REFERANS FIYATI",
                                    [](const std::string &c) { return EndsWith(c, ".E"); });
                app_logger->info("PriceLimitStore: pay marj dosyası {} -> {} sembol", name, n);
                eq_ok = n > 0;
                if (eq_ok)
                    SaveCache(dir + "/" + name, zip);
            }
        }

        // VİOP (şimdilik sadece vadeli: F_)
        bool viop_ok = false;
        {
            const std::string name = "viopms_" + date + ".csv";
            std::string csv;
            if (Fetch("https://www.borsaistanbul.com/data/vadeli/" + name, dir + "/" + name, csv))
            {
                size_t n = ParseCsv(csv, "SOZLESME KODU", "ALT LIMIT", "UST LIMIT", "SON UZLASMA FIYATI",
                                    [](const std::string &c) { return c.rfind("F_", 0) == 0; });
                app_logger->info("PriceLimitStore: VİOP sözleşme dosyası {} -> {} kontrat", name, n);
                viop_ok = n > 0;
                if (viop_ok)
                    SaveCache(dir + "/" + name, csv);
            }
        }

        return eq_ok && viop_ok;
    }

    size_t Size() const { return limits_.size(); }

    // Sembolün günlük tavan fiyatı, bulunamazsa 0.0
    double GetUpperLimit(const std::string &symbol) const
    {
        auto it = limits_.find(symbol);
        return it != limits_.end() ? it->second.upper : 0.0;
    }

    // Günlük limitlerin dayandığı önceki gün fiyatı (pay: referans, VİOP: son uzlaşma), bulunamazsa 0.0
    double GetReferencePrice(const std::string &symbol) const
    {
        auto it = limits_.find(symbol);
        return it != limits_.end() ? it->second.reference : 0.0;
    }

    // Sembolün günlük taban fiyatı, bulunamazsa 0.0
    double GetLowerLimit(const std::string &symbol) const
    {
        auto it = limits_.find(symbol);
        return it != limits_.end() ? it->second.lower : 0.0;
    }

private:
    PriceLimitStore() = default;

    std::unordered_map<std::string, PriceLimit> limits_;

    // Önce yereldeki kopyaya bakar, yoksa indirir. İndirilen içerik ancak
    // başarıyla işlendikten sonra SaveCache ile diske yazılır.
    bool Fetch(const std::string &url, const std::string &cache_path, std::string &out)
    {
        if (std::filesystem::exists(cache_path))
        {
            std::ifstream f(cache_path, std::ios::binary);
            std::stringstream ss;
            ss << f.rdbuf();
            out = ss.str();
            if (!out.empty())
            {
                app_logger->info("PriceLimitStore: yerel dosya kullanılıyor: {}", cache_path);
                return true;
            }
        }

        app_logger->info("PriceLimitStore: indiriliyor: {}", url);
        auto r = cpr::Get(cpr::Url{url}, cpr::Header{{"User-Agent", "Mozilla/5.0"}}, cpr::Timeout{30000});
        if (r.status_code != 200 || r.text.empty())
        {
            app_logger->error("PriceLimitStore: indirilemedi ({}): status={} {}", url, r.status_code,
                              r.error.message);
            return false;
        }
        out = std::move(r.text);
        return true;
    }

    static void SaveCache(const std::string &path, const std::string &data)
    {
        if (std::filesystem::exists(path))
            return;
        const std::string tmp = path + ".tmp";
        {
            std::ofstream f(tmp, std::ios::binary);
            f.write(data.data(), static_cast<std::streamsize>(data.size()));
            if (!f)
                return;
        }
        std::error_code ec;
        std::filesystem::rename(tmp, path, ec);
    }

    // ';' ayraçlı, ilk satırı Türkçe başlık olan dosyayı okur. Kolonlar başlık adıyla bulunur;
    // ikinci satır (İngilizce başlık) sayısal olmadığından accept/limit kontrolünde elenir.
    template <typename Accept>
    size_t ParseCsv(const std::string &csv, const char *code_col, const char *lower_col, const char *upper_col,
                    const char *ref_col, Accept accept)
    {
        std::vector<std::string_view> lines;
        for (auto line : Split(csv, '\n'))
        {
            if (!line.empty() && line.back() == '\r')
                line.remove_suffix(1);
            if (!line.empty())
                lines.push_back(line);
        }
        if (lines.size() < 2)
        {
            app_logger->error("PriceLimitStore: dosya boş");
            return 0;
        }

        auto headers = Split(lines[0], ';');
        auto col = [&](const char *name) -> int
        {
            for (size_t i = 0; i < headers.size(); ++i)
                if (NormalizeHeader(headers[i]) == name)
                    return static_cast<int>(i);
            return -1;
        };
        const int c_code = col(code_col), c_lower = col(lower_col), c_upper = col(upper_col), c_ref = col(ref_col);
        if (c_code < 0 || c_lower < 0 || c_upper < 0 || c_ref < 0)
        {
            app_logger->error("PriceLimitStore: beklenen kolon yok ({}, {}, {}, {}): {}", code_col, lower_col, upper_col,
                              ref_col, std::string(lines[0]));
            return 0;
        }
        const size_t min_cols = static_cast<size_t>(std::max({c_code, c_lower, c_upper, c_ref})) + 1;

        size_t count = 0;
        for (size_t i = 1; i < lines.size(); ++i)
        {
            auto cols = Split(lines[i], ';');
            if (cols.size() < min_cols)
                continue;
            std::string code = Trim(cols[c_code]);
            if (!accept(code))
                continue;
            PriceLimit l{ParseDouble(cols[c_lower]), ParseDouble(cols[c_upper]), ParseDouble(cols[c_ref])};
            if (l.upper <= 0.0)
                continue;
            limits_[code] = l;
            ++count;
        }
        return count;
    }

    // Zip'teki ilk .csv dosyasını (yoksa ilk dosyayı) açar. Boyutlar central directory'den
    // okunur; local header'daki boyutlar data descriptor'lı zip'lerde 0 olabilir.
    static bool ExtractFirstFile(const std::string &zip, std::string &out)
    {
        auto fail = [](const char *why)
        {
            app_logger->error("PriceLimitStore: zip açılamadı: {}", why);
            return false;
        };
        if (zip.size() < 22)
            return fail("dosya çok kısa");

        size_t eocd = std::string::npos;
        size_t min_pos = zip.size() > 65557 ? zip.size() - 65557 : 0;
        for (size_t i = zip.size() - 22 + 1; i-- > min_pos;)
        {
            if (ReadU32(zip, i) == 0x06054b50)
            {
                eocd = i;
                break;
            }
        }
        if (eocd == std::string::npos)
            return fail("EOCD bulunamadı");

        uint16_t entries = ReadU16(zip, eocd + 10);
        size_t pos = ReadU32(zip, eocd + 16);

        bool found = false;
        uint16_t method = 0;
        uint32_t comp_size = 0, uncomp_size = 0, local_offset = 0;
        for (uint16_t e = 0; e < entries; ++e)
        {
            if (pos + 46 > zip.size() || ReadU32(zip, pos) != 0x02014b50)
                return fail("central directory bozuk");
            uint16_t name_len = ReadU16(zip, pos + 28);
            uint16_t extra_len = ReadU16(zip, pos + 30);
            uint16_t comment_len = ReadU16(zip, pos + 32);
            if (pos + 46 + name_len > zip.size())
                return fail("central directory bozuk");
            std::string name = zip.substr(pos + 46, name_len);
            std::transform(name.begin(), name.end(), name.begin(), ::tolower);

            if (!found || EndsWith(name, ".csv"))
            {
                method = ReadU16(zip, pos + 10);
                comp_size = ReadU32(zip, pos + 20);
                uncomp_size = ReadU32(zip, pos + 24);
                local_offset = ReadU32(zip, pos + 42);
                found = true;
                if (EndsWith(name, ".csv"))
                    break;
            }
            pos += 46 + name_len + extra_len + comment_len;
        }
        if (!found || local_offset + 30 > zip.size() || ReadU32(zip, local_offset) != 0x04034b50)
            return fail("local header bulunamadı");

        size_t data = local_offset + 30 + ReadU16(zip, local_offset + 26) + ReadU16(zip, local_offset + 28);
        if (data + comp_size > zip.size())
            return fail("veri sınır dışı");

        if (method == 0)
        {
            out.assign(zip, data, comp_size);
            return true;
        }
        if (method != 8)
            return fail("desteklenmeyen sıkıştırma yöntemi");

        out.resize(uncomp_size);
        z_stream zs{};
        if (inflateInit2(&zs, -MAX_WBITS) != Z_OK)
            return fail("inflateInit2");
        zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(zip.data() + data));
        zs.avail_in = comp_size;
        zs.next_out = reinterpret_cast<Bytef *>(out.data());
        zs.avail_out = uncomp_size;
        int rc = inflate(&zs, Z_FINISH);
        inflateEnd(&zs);
        if (rc != Z_STREAM_END)
            return fail("inflate");
        out.resize(zs.total_out);
        return true;
    }

    static uint16_t ReadU16(const std::string &s, size_t pos)
    {
        return static_cast<uint8_t>(s[pos]) | (static_cast<uint8_t>(s[pos + 1]) << 8);
    }

    static uint32_t ReadU32(const std::string &s, size_t pos)
    {
        return static_cast<uint32_t>(ReadU16(s, pos)) | (static_cast<uint32_t>(ReadU16(s, pos + 2)) << 16);
    }

    static std::string Trim(std::string_view v)
    {
        while (!v.empty() && std::isspace(static_cast<unsigned char>(v.front())))
            v.remove_prefix(1);
        while (!v.empty() && std::isspace(static_cast<unsigned char>(v.back())))
            v.remove_suffix(1);
        return std::string(v);
    }

    // Büyük harf, ardışık boşluklar tek boşluk (pay dosyasında "ISLEM  KODU" çift boşluklu).
    static std::string NormalizeHeader(std::string_view v)
    {
        std::string out;
        bool prev_space = false;
        for (char c : Trim(v))
        {
            if (std::isspace(static_cast<unsigned char>(c)))
            {
                if (!prev_space)
                    out += ' ';
                prev_space = true;
                continue;
            }
            prev_space = false;
            out += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        return out;
    }

    static std::vector<std::string_view> Split(std::string_view line, char sep)
    {
        std::vector<std::string_view> cols;
        size_t start = 0;
        while (true)
        {
            size_t pos = line.find(sep, start);
            if (pos == std::string_view::npos)
            {
                cols.push_back(line.substr(start));
                break;
            }
            cols.push_back(line.substr(start, pos - start));
            start = pos + 1;
        }
        return cols;
    }

    // Locale'den bağımsız ("." ondalık ayırıcı); boş/hatalı alan 0 döner.
    static double ParseDouble(std::string_view v)
    {
        std::string s = Trim(v);
        double value = 0.0;
        std::from_chars(s.data(), s.data() + s.size(), value);
        return value;
    }

    static bool EndsWith(const std::string &s, const char *suffix)
    {
        size_t n = std::strlen(suffix);
        return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
    }
};
