#pragma once
#include <pqxx/pqxx>
#include <string>
#include <mutex>
#include <memory>
#include <iostream>
#include <tuple>
#include <queue>
#include <functional>
#include <thread>
#include <condition_variable>
#include <unordered_map>
#include <vector>
#include "PairDef.hpp"
#include "sp_common.hpp"

struct stop_order_record
{
    int64_t stop_order_id;
    int64_t orderbook_id;
    std::string side;
    int qty;
    int rule_type;
    double rule_value;
    int status;
    int64_t account_id;
};
 
struct bulletin_record
{
    int64_t rec_id;
    std::string bulletin_date;  // PostgreSQL date -> string olarak alınabilir
    std::string market;
    std::string symbol;
    double closing_price;
};

// ---------------------------------------------------------------------------
// Restart sonrasi mutabakat (reconcile) icin okunan kayitlar.
// Bu tablolari gateway dolduruyor; motor yalnizca acilista geri okuyor.
// ---------------------------------------------------------------------------
struct ticket_record
{
    int64_t ticketid;
    int64_t accountid;
    int64_t pairid;
    std::string ticker;
    std::string side;
    int64_t quantity;
    int64_t cumqty;
    int64_t leavesqty;
    double spread;
    double avgspread;
    int64_t exectype;
    int64_t mmtype;
    std::string owner;
    std::string status;
    std::string reason;
};

struct order_record
{
    int64_t ticketid;
    int64_t orderbookid;
    std::string symbol;
    std::string ordertoken;
    std::string origordertoken;
    std::string algoref;
    std::string side;
    int64_t orderid;
    std::string clientaccount;
    int64_t quantity;
    int64_t leavesqty;
    double price;
    int64_t timeinforce;
    int64_t orderstate;
    std::string orderstatus;
    int64_t cancelreason;
    std::string description;
    int64_t accountid;
    std::string channel;
};

struct execution_record
{
    std::string ordertoken;
    int64_t orderbookid;
    int64_t accountid;
    int64_t ticketid;
    int64_t pairid;
    std::string symbol;
    std::string side;
    std::string market;
    int64_t qty;
    double price;
    uint64_t matchid;
};

// Endeks tanımı (indices + indice_stocks). Divisor'ı tanımsız endeksler gelmez.
struct bot_record
{
    int64_t id;
    int64_t account_id;
    std::string name, owner, status, parameters, report;
};

struct bot_execution_record
{
    std::string token;
    int64_t orderbookid;
    std::string symbol, side;
    int64_t qty;
    double price;
    std::string matchid;
};

struct index_record
{
    std::string name;
    double divisor = 0;
    std::vector<std::pair<std::string, int64_t>> stocks; // hisse kodu (".E"siz) -> pay adedi
};

class PostgreDB
{
public:
    static PostgreDB &getInstance(const std::string &connectionString = "host=localhost port=5432 dbname=spreadeng user=postgres password=Aa741852")
    {
        static PostgreDB instance(connectionString);
        return instance;
    }

    pqxx::connection &conn() { return *conn_; }

    bool execute(const std::string &sql)
    {
        try
        {
            std::lock_guard<std::mutex> lock(mutex_);
            pqxx::work txn(*conn_);
            txn.exec(sql);
            txn.commit();
            return true;
        }
        catch (const std::exception &e)
        {
            std::cerr << "SQL error: " << e.what() << "\n";
            return false;
        }
    }
 

     std::vector<stop_order_record> getStopOrders()
    {
        std::vector<stop_order_record> results;

        try
        {
            std::lock_guard<std::mutex> lock(mutex_);
            pqxx::work txn(*conn_);

            pqxx::result result = txn.exec("SELECT * FROM stop_orders WHERE status = 1 ORDER BY stop_order_id;");

            for (const auto &row : result)
            {
                stop_order_record record;
                record.stop_order_id = row["stop_order_id"].as<int64_t>();
                record.orderbook_id = row["orderbook_id"].as<int64_t>();
                record.side = row["side"].as<std::string>();
                record.qty = row["qty"].as<int>();
                record.rule_type = row["rule_type"].as<int>();
                record.rule_value = row["rule_value"].as<double>();
                record.status = row["status"].as<int>();
                record.account_id = row["account_id"].as<int64_t>();

                results.push_back(record);
            }

            txn.commit();
        }
        catch (const std::exception &e)
        {
            app_logger->error("Failed to execute query: {}", e.what());
        }

        return results;
    }

  std::vector<bulletin_record> getLatestBulletins()
    {
        std::vector<bulletin_record> results;

        try
        {
            std::lock_guard<std::mutex> lock(mutex_);
            pqxx::work txn(*conn_);

            std::string query = R"(
                SELECT 
                    rec_id,
                    bulletin_date,
                    market,
                    symbol,
                    closing_price
                FROM public.bulletins
                WHERE bulletin_date = (
                    SELECT MAX(bulletin_date) 
                    FROM public.bulletins
                )
                ORDER BY symbol;
            )";

            pqxx::result result = txn.exec(query);

            for (const auto &row : result)
            {
                bulletin_record record;
                record.rec_id = row["rec_id"].as<int64_t>();
                record.bulletin_date = row["bulletin_date"].as<std::string>();
                record.market = row["market"].is_null() ? "" : row["market"].as<std::string>();
                record.symbol = row["symbol"].as<std::string>();
                record.closing_price = row["closing_price"].as<double>();

                results.push_back(record);
            }

            txn.commit();
        }
        catch (const std::exception &e)
        {
            app_logger->error("Failed to execute getLatestBulletins query: {}", e.what());
        }

        return results;
    }

    std::vector<std::shared_ptr<PairDef>> getPairList()
    {
        std::vector<std::shared_ptr<PairDef>> results;
        
        try
        {
            std::lock_guard<std::mutex> lock(mutex_);
            pqxx::work txn(*conn_);
            
            // PostgreSQL'de tablo isimleri genellikle küçük harf olur
            pqxx::result result = txn.exec("SELECT * FROM pairs ORDER BY pairid;");
            
            for (const auto &row : result)
            {
                auto pair = std::make_shared<PairDef>();
                
                // PostgreSQL'de sütun isimleri genellikle küçük harf olur
                pair->PairID = row["pairid"].as<int64_t>();
                pair->SpotOBookID = row["spotobookid"].as<int64_t>();
                pair->SpotSymbol = row["spotsymbol"].as<std::string>();
                pair->FutureOBookID = row["futureobookid"].as<int64_t>();
                pair->FutureSymbol = row["futuresymbol"].as<std::string>();
                pair->FutureExpireDate = row["futureexpiredate"].as<std::string>();
                pair->PairType = row["pairtype"].as<int64_t>();
                pair->Deleted = row["deleted"].as<int64_t>();

                results.push_back(pair);
            }
            
            txn.commit();
        }
        catch (const std::exception &e)
        {
            app_logger->error("Failed to execute query: {}", e.what());
        }

        return results;
    }

    // Divisor'ı tanımlı endeksler ve bileşenleri. ok=false: sorgu başarısız (ör. indices tablosu yok).
    std::vector<index_record> getIndexDefinitions(bool &ok)
    {
        std::vector<index_record> results;
        ok = false;
        try
        {
            std::lock_guard<std::mutex> lock(mutex_);
            pqxx::work txn(*conn_);
            pqxx::result result = txn.exec(
                "SELECT i.indice_name, i.divisor::float8, s.stock_code, coalesce(s.shares, 0) "
                "FROM indices i LEFT JOIN indice_stocks s ON s.indice_name = i.indice_name "
                "WHERE i.divisor IS NOT NULL AND i.divisor > 0 "
                "ORDER BY i.indice_name, s.stock_code");
            for (const auto &row : result)
            {
                auto name = row[0].as<std::string>();
                if (results.empty() || results.back().name != name)
                    results.push_back(index_record{name, row[1].as<double>(), {}});
                if (!row[2].is_null())
                    results.back().stocks.emplace_back(row[2].as<std::string>(), row[3].as<int64_t>());
            }
            txn.commit();
            ok = true;
        }
        catch (const std::exception &e)
        {
            app_logger->error("getIndexDefinitions: {}", e.what());
        }
        return results;
    }

    // Verilen tipteki, iptal/bitmiş olmayan botlar (engine restart'ında geri kurulur)
    std::vector<bot_record> getActiveBots(const std::string &bot_type, bool &ok)
    {
        std::vector<bot_record> results;
        ok = false;
        try
        {
            std::lock_guard<std::mutex> lock(mutex_);
            pqxx::work txn(*conn_);
            pqxx::result result = txn.exec_params(
                "SELECT bot_id, coalesce(account_id, 0), coalesce(bot_name, ''), coalesce(owner, ''), "
                "       coalesce(status, ''), coalesce(parameters::text, '{}'), coalesce(report::text, '{}') "
                "FROM bots WHERE bot_type = $1 AND coalesce(status, '') NOT IN ('canceled', 'done') "
                "ORDER BY bot_id",
                bot_type);
            for (const auto &row : result)
                results.push_back(bot_record{row[0].as<int64_t>(), row[1].as<int64_t>(), row[2].as<std::string>(),
                                             row[3].as<std::string>(), row[4].as<std::string>(),
                                             row[5].as<std::string>(), row[6].as<std::string>()});
            txn.commit();
            ok = true;
        }
        catch (const std::exception &e)
        {
            app_logger->error("getActiveBots: {}", e.what());
        }
        return results;
    }

    // Bir botun bütün gerçekleşmeleri (token öneki ile: ticketid ticket'larla aynı sayaçtan geliyor)
    std::vector<bot_execution_record> getBotExecutions(int64_t bot_id, const std::string &token_prefix, bool &ok)
    {
        std::vector<bot_execution_record> results;
        ok = false;
        try
        {
            std::lock_guard<std::mutex> lock(mutex_);
            pqxx::work txn(*conn_);
            pqxx::result result = txn.exec_params(
                "SELECT coalesce(ordertoken, ''), coalesce(orderbookid, 0), coalesce(symbol, ''), coalesce(side, ''), "
                "       coalesce(qty, 0), coalesce(price, 0)::float8, coalesce(matchid, '') "
                "FROM bist_executions WHERE ticketid = $1 AND ordertoken LIKE $2 ORDER BY id",
                bot_id, token_prefix + "%");
            for (const auto &row : result)
                results.push_back(bot_execution_record{row[0].as<std::string>(), row[1].as<int64_t>(),
                                                       row[2].as<std::string>(), row[3].as<std::string>(),
                                                       row[4].as<int64_t>(), row[5].as<double>(),
                                                       row[6].as<std::string>()});
            txn.commit();
            ok = true;
        }
        catch (const std::exception &e)
        {
            app_logger->error("getBotExecutions: {}", e.what());
        }
        return results;
    }

    // Botun bugün gönderdiği emir token'ları (restart'ta token sayacı bunların üstünden devam eder)
    std::vector<std::string> getBotOrderTokensToday(int64_t bot_id, const std::string &token_prefix)
    {
        std::vector<std::string> results;
        try
        {
            std::lock_guard<std::mutex> lock(mutex_);
            pqxx::work txn(*conn_);
            pqxx::result result = txn.exec_params(
                "SELECT ordertoken FROM bist_orders WHERE ticketid = $1 AND ordertoken LIKE $2 "
                "AND timestamp >= CURRENT_DATE",
                bot_id, token_prefix + "%");
            for (const auto &row : result)
                if (!row[0].is_null())
                    results.push_back(row[0].as<std::string>());
            txn.commit();
        }
        catch (const std::exception &e)
        {
            app_logger->error("getBotOrderTokensToday: {}", e.what());
        }
        return results;
    }

    // symbol -> upper_limit map'i çeker. date boşsa CURRENT_DATE kullanır (YYYY-MM-DD)
    std::unordered_map<std::string, double> getDailyPriceLimits(const std::string &date = "")
    {
        std::unordered_map<std::string, double> limits;
        try
        {
            std::lock_guard<std::mutex> lock(mutex_);
            pqxx::work txn(*conn_);
            pqxx::result result;
            if (date.empty())
            {
                result = txn.exec(
                    "SELECT symbol, upper_limit FROM public.symbol_daily_price_limits "
                    "WHERE price_date = CURRENT_DATE;");
            }
            else
            {
                result = txn.exec_params(
                    "SELECT symbol, upper_limit FROM public.symbol_daily_price_limits "
                    "WHERE price_date = $1::date;",
                    date);
            }
            for (const auto &row : result)
            {
                std::string sym = row["symbol"].as<std::string>();
                double upper = row["upper_limit"].as<double>();
                limits[sym] = upper;
            }
            txn.commit();
        }
        catch (const std::exception &e)
        {
            app_logger->error("Failed to load daily price limits: {}", e.what());
        }
        return limits;
    }

    // entries: (price_from, price_to, tick_size) — async, worker thread'de çalışır
    void upsertTickSizes(int book_id, std::vector<std::tuple<int32_t, int32_t, int64_t>> entries)
    {
        enqueueWrite([this, book_id, entries = std::move(entries)]() {
            if (entries.empty()) return;
            try
            {
                std::lock_guard<std::mutex> lock(mutex_);
                pqxx::work txn(*conn_);
                for (const auto& [price_from, price_to, tick_size] : entries)
                {
                    txn.exec_params(
                        "INSERT INTO public.orderbook_tick_sizes (book_id, price_from, price_to, tick_size) "
                        "VALUES ($1, $2, $3, $4) "
                        "ON CONFLICT (book_id, price_from, price_to) DO UPDATE SET tick_size = EXCLUDED.tick_size",
                        book_id, price_from, price_to, tick_size);
                }                
                txn.commit();
            }
            catch (const std::exception& e)
            {
                app_logger->error("upsertTickSizes failed for book_id={}: {}", book_id, e.what());
            }
        });
    }

    // -----------------------------------------------------------------------
    // Restart mutabakati icin okuma fonksiyonlari.
    // date bos ise CURRENT_DATE kullanilir (YYYY-MM-DD).
    // -----------------------------------------------------------------------

    // Terminal olmayan (hala acik sayilan) ticket'lar.
    std::vector<ticket_record> getOpenTickets(const std::string &date = "")
    {
        std::vector<ticket_record> results;
        try
        {
            std::lock_guard<std::mutex> lock(mutex_);
            pqxx::work txn(*conn_);

            const char *sql =
                "SELECT ticketid, accountid, pairid, ticker, side, quantity, cumqty, leavesqty, "
                "       spread, avgspread, exectype, owner, status, reason, mmtype "
                "FROM public.tickets "
                "WHERE status NOT IN ('Filled', 'Canceled', 'Rejected') "
                "  AND \"timestamp\"::date = $1::date "
                "ORDER BY ticketid;";

            pqxx::result result = date.empty()
                                      ? txn.exec_params(sql, "now")
                                      : txn.exec_params(sql, date);

            for (const auto &row : result)
                results.push_back(readTicket(row));

            txn.commit();
        }
        catch (const std::exception &e)
        {
            app_logger->error("getOpenTickets failed: {}", e.what());
        }
        return results;
    }

    // Verilen ticket'lara ait butun emirler (canli + terminal).
    // Terminal olanlar da lazim: ticket'in gerceklesmis toplamlari onlardan cikiyor.
    std::vector<order_record> getOrdersByTickets(const std::vector<int64_t> &ticket_ids)
    {
        std::vector<order_record> results;
        if (ticket_ids.empty())
            return results;

        try
        {
            std::lock_guard<std::mutex> lock(mutex_);
            pqxx::work txn(*conn_);

            const std::string sql =
                "SELECT ticketid, orderbookid, symbol, ordertoken, origordertoken, algoref, side, "
                "       orderid, clientaccount, quantity, leavesqty, price, timeinforce, orderstate, "
                "       orderstatus, cancelreason, description, accountid, channel "
                "FROM public.bist_orders WHERE ticketid IN (" +
                joinIds(ticket_ids) + ") ORDER BY id;";

            for (const auto &row : txn.exec(sql))
                results.push_back(readOrder(row));

            txn.commit();
        }
        catch (const std::exception &e)
        {
            app_logger->error("getOrdersByTickets failed: {}", e.what());
        }
        return results;
    }

    // Verilen ticket'lara ait gerceklesmeler. Hem toplamlari kurmak hem de
    // OUCH replay'inde ayni MatchID tekrar gelirse iki kez saymamak icin lazim.
    std::vector<execution_record> getExecutionsByTickets(const std::vector<int64_t> &ticket_ids)
    {
        std::vector<execution_record> results;
        if (ticket_ids.empty())
            return results;

        try
        {
            std::lock_guard<std::mutex> lock(mutex_);
            pqxx::work txn(*conn_);

            const std::string sql =
                "SELECT ordertoken, orderbookid, accountid, ticketid, pairid, symbol, side, market, "
                "       qty, price, matchid "
                "FROM public.bist_executions WHERE ticketid IN (" +
                joinIds(ticket_ids) + ") ORDER BY id;";

            for (const auto &row : txn.exec(sql))
                results.push_back(readExecution(row));

            txn.commit();
        }
        catch (const std::exception &e)
        {
            app_logger->error("getExecutionsByTickets failed: {}", e.what());
        }
        return results;
    }

    // Connection durumunu kontrol etmek için yardımcı fonksiyon
    bool isConnected() const
    {
        return conn_ && conn_->is_open();
    }

    // Bağlantıyı yeniden kurmak için
    bool reconnect()
    {
        try
        {
            std::lock_guard<std::mutex> lock(mutex_);
            conn_ = std::make_unique<pqxx::connection>(connectionString_);
            return conn_->is_open();
        }
        catch (const std::exception &e)
        {
            app_logger->error("SpreadDB Reconnection failed: {}", e.what());
            return false;
        }
    }

private:
    // ---- restore okuma yardimcilari -------------------------------------
    // Tum kolonlar NULL olabilecek sekilde tanimli, o yuzden her biri
    // varsayilanli okunuyor; tek bir NULL yuzunden acilis patlamasin.
    template <typename Row>
    static std::string str_or(const Row &row, const char *col, const char *def = "")
    {
        return row[col].is_null() ? std::string(def) : row[col].template as<std::string>();
    }

    template <typename Row>
    static int64_t int_or(const Row &row, const char *col, int64_t def = 0)
    {
        return row[col].is_null() ? def : row[col].template as<int64_t>();
    }

    template <typename Row>
    static double dbl_or(const Row &row, const char *col, double def = 0.0)
    {
        return row[col].is_null() ? def : row[col].template as<double>();
    }

    static std::string joinIds(const std::vector<int64_t> &ids)
    {
        // Degerler int64 oldugu icin dogrudan gomulmesi guvenli; pqxx'in
        // dizi parametresi bu tek kullanim icin gereksiz karmasik.
        std::string out;
        for (size_t i = 0; i < ids.size(); ++i)
        {
            if (i)
                out += ',';
            out += std::to_string(ids[i]);
        }
        return out;
    }

    template <typename Row>
    static ticket_record readTicket(const Row &row)
    {
        ticket_record r;
        r.ticketid = int_or(row, "ticketid");
        r.accountid = int_or(row, "accountid");
        r.pairid = int_or(row, "pairid");
        r.ticker = str_or(row, "ticker");
        r.side = str_or(row, "side");
        r.quantity = int_or(row, "quantity");
        r.cumqty = int_or(row, "cumqty");
        r.leavesqty = int_or(row, "leavesqty");
        r.spread = dbl_or(row, "spread");
        r.avgspread = dbl_or(row, "avgspread");
        r.exectype = int_or(row, "exectype");
        r.mmtype = int_or(row, "mmtype");
        r.owner = str_or(row, "owner");
        r.status = str_or(row, "status");
        r.reason = str_or(row, "reason");
        return r;
    }

    template <typename Row>
    static order_record readOrder(const Row &row)
    {
        order_record r;
        r.ticketid = int_or(row, "ticketid");
        r.orderbookid = int_or(row, "orderbookid");
        r.symbol = str_or(row, "symbol");
        r.ordertoken = str_or(row, "ordertoken");
        r.origordertoken = str_or(row, "origordertoken");
        r.algoref = str_or(row, "algoref");
        r.side = str_or(row, "side");
        r.orderid = int_or(row, "orderid");
        r.clientaccount = str_or(row, "clientaccount");
        r.quantity = int_or(row, "quantity");
        r.leavesqty = int_or(row, "leavesqty");
        r.price = dbl_or(row, "price");
        r.timeinforce = int_or(row, "timeinforce");
        r.orderstate = int_or(row, "orderstate");
        r.orderstatus = str_or(row, "orderstatus");
        r.cancelreason = int_or(row, "cancelreason");
        r.description = str_or(row, "description");
        r.accountid = int_or(row, "accountid");
        r.channel = str_or(row, "channel");
        return r;
    }

    template <typename Row>
    static execution_record readExecution(const Row &row)
    {
        execution_record r;
        r.ordertoken = str_or(row, "ordertoken");
        r.orderbookid = int_or(row, "orderbookid");
        r.accountid = int_or(row, "accountid");
        r.ticketid = int_or(row, "ticketid");
        r.pairid = int_or(row, "pairid");
        r.symbol = str_or(row, "symbol");
        r.side = str_or(row, "side");
        r.market = str_or(row, "market");
        r.qty = int_or(row, "qty");
        r.price = dbl_or(row, "price");

        // MatchID wire formati string (bkz. exch_execution::serialize),
        // tabloda da text olarak duruyor.
        r.matchid = 0;
        const std::string mid = str_or(row, "matchid");
        if (!mid.empty())
        {
            try
            {
                r.matchid = std::stoull(mid);
            }
            catch (const std::exception &)
            {
                r.matchid = 0;
            }
        }
        return r;
    }

    PostgreDB(const std::string &connectionString)
        : connectionString_(connectionString)
    {
        try
        {
            conn_ = std::make_unique<pqxx::connection>(connectionString);
            if (!conn_->is_open())
            {
                app_logger->error("Failed to open database connection");
            }
        }
        catch (const std::exception &e)
        {
            app_logger->error("Can't connect to database: {}", e.what());
        }
        worker_thread_ = std::thread(&PostgreDB::workerLoop, this);
    }

    ~PostgreDB()
    {
        {
            std::lock_guard<std::mutex> lock(queue_mutex_);
            stop_worker_ = true;
        }
        queue_cv_.notify_one();
        if (worker_thread_.joinable())
            worker_thread_.join();

        if (conn_ && conn_->is_open())
            conn_->close();
    }

    PostgreDB(const PostgreDB &) = delete;
    PostgreDB &operator=(const PostgreDB &) = delete;

    void enqueueWrite(std::function<void()> task)
    {
        {
            std::lock_guard<std::mutex> lock(queue_mutex_);
            write_queue_.push(std::move(task));
        }
        queue_cv_.notify_one();
    }

    void workerLoop()
    {
        while (true)
        {
            std::function<void()> task;
            {
                std::unique_lock<std::mutex> lock(queue_mutex_);
                queue_cv_.wait(lock, [this] { return stop_worker_ || !write_queue_.empty(); });
                if (stop_worker_ && write_queue_.empty()) return;
                task = std::move(write_queue_.front());
                write_queue_.pop();
            }
            task();
        }
    }

    std::unique_ptr<pqxx::connection> conn_;
    std::string connectionString_;
    mutable std::mutex mutex_;

    std::queue<std::function<void()>> write_queue_;
    std::mutex queue_mutex_;
    std::condition_variable queue_cv_;
    bool stop_worker_ = false;
    std::thread worker_thread_;
};

// Kullanım örneği:
/*
// Veritabanı bağlantısı
auto &dbManager = PostgreSQLManager::getInstance(
    "host=localhost port=5432 dbname=spreadgw user=myuser password=mypass"
);

// Tablo oluşturma örneği
std::string createTableSQL = R"(
    CREATE TABLE IF NOT EXISTS pairs (
        pairid BIGINT PRIMARY KEY,
        spotobookid BIGINT,
        spotsymbol VARCHAR(50),
        futureobookid BIGINT,
        futuresymbol VARCHAR(50),
        futureexpiredate VARCHAR(20),
        pairtype BIGINT,
        deleted BIGINT DEFAULT 0
    );
)";

dbManager.execute(createTableSQL);

// Veri okuma
auto pairs = dbManager.getPairList();
for (const auto &pair : pairs) {
    std::cout << "Pair ID: " << pair->PairID 
              << ", Spot Symbol: " << pair->SpotSymbol << std::endl;
}
*/