#pragma once

#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <memory>
#include <mutex>
#include <string>
#include <algorithm>
#include "OrderBook.hpp"
#include <BinaryUtil.hpp>
#include <itch_messages.hpp>
#include "postgredb.hpp"

class OrderBookStore
{
private:
    // OrderBookID ile NQSymbol mapping
    std::unordered_map<uint32_t, std::shared_ptr<OrderBook>> orderbooks_by_id;

    // Symbol string ile NQSymbol mapping (hızlı arama için)
    std::unordered_map<std::string, std::shared_ptr<OrderBook>> orderbooks_by_symbol;

    // Tüm semboller listesi
    std::vector<std::shared_ptr<OrderBook>> all_books;

    // Defteri henüz oluşmamış (glimpse yüklenmeden gelen) ladder abonelikleri: defter eklenince uygulanır
    std::unordered_set<uint32_t> deferred_ladder_subs_;

    // Thread safety için
    mutable std::mutex symbols_mutex;

    // Private constructor - singleton pattern
    OrderBookStore() = default;

public:
    ~OrderBookStore() = default;

    // Copy constructor ve assignment operator'ı delete ediyoruz
    OrderBookStore(const OrderBookStore &) = delete;
    OrderBookStore &operator=(const OrderBookStore &) = delete;
    OrderBookStore(OrderBookStore &&) = delete;
    OrderBookStore &operator=(OrderBookStore &&) = delete;

    // Singleton instance getter - thread-safe
    static OrderBookStore &GetInstance()
    {
        static OrderBookStore instance;
        return instance;
    }

    // IMOrderBookDir'den NQSymbol oluştur ve ekle
    bool AddBook(const IMOrderBookDir &orderBookDir);

    std::shared_ptr<OrderBook> GetBookByID(uint32_t orderBookID) const;
    std::shared_ptr<OrderBook> GetBookBySymbol(const std::string &symbol) const;
    std::vector<std::shared_ptr<OrderBook>> GetAllBooks() const;

    // Defter yoksa aboneliği bekletir ve true döner; defter varsa false (çağıran hemen uygulamalı)
    bool DeferLadderSubscribe(uint32_t orderBookID);
    // Bekleyen aboneliği siler (0: hepsini)
    void CancelDeferredLadderSubscribe(uint32_t orderBookID);

    bool HasSymbol(uint32_t orderBookID) const;
    bool HasSymbol(const std::string &symbol) const;
    size_t GetSymbolCount() const;
    void Clear();

    std::vector<std::shared_ptr<OrderBook>> GetBooksByProduct(uint8_t product) const;
    std::vector<std::shared_ptr<OrderBook>> GetBooksByPartitionName(std::string &partition) const;

    // Debug için - tüm sembolleri yazdır
    void PrintAllSymbols() const;
    void InitPrevCloses();

private:
    std::shared_ptr<OrderBook> CreateOrderBook(const IMOrderBookDir &orderBookDir) const;

    // Internal helper - lock olmadan arama
    std::shared_ptr<OrderBook> FindSymbolByID_Unsafe(uint32_t orderBookID) const;
    std::shared_ptr<OrderBook> FindSymbolByName_Unsafe(const std::string &symbol) const;
};

inline bool OrderBookStore::AddBook(const IMOrderBookDir &orderBookDir)
{
    std::lock_guard<std::mutex> lock(symbols_mutex);

    // Zaten var mı kontrol et
    if (FindSymbolByID_Unsafe(orderBookDir.OrderBookID))
    {
        return false; // Zaten mevcut
    }

    auto obook = CreateOrderBook(orderBookDir);
    if (!obook)
    {
        return false;
    }

    std::string symbolName = orderBookDir.getSymbol();

    // Mapping'lere ekle
    orderbooks_by_id[orderBookDir.OrderBookID] = obook;
    orderbooks_by_symbol[symbolName] = obook;
    all_books.push_back(obook);
    g_trackingOrderBooks.add(orderBookDir.OrderBookID);
    // Defter oluşmadan gelmiş abonelik: ladder kurulunca (OrderBook::InitializeLadder) uygulanır
    if (deferred_ladder_subs_.erase(orderBookDir.OrderBookID))
        obook->SetLadderSubscribePending(true);
    // std::cout << "Added OrderBook: " << symbolName << " with ID: " << orderBookDir.OrderBookID << std::endl;
    return true;
}

inline bool OrderBookStore::DeferLadderSubscribe(uint32_t orderBookID)
{
    std::lock_guard<std::mutex> lock(symbols_mutex);
    if (FindSymbolByID_Unsafe(orderBookID))
        return false;
    deferred_ladder_subs_.insert(orderBookID);
    return true;
}

inline void OrderBookStore::CancelDeferredLadderSubscribe(uint32_t orderBookID)
{
    std::lock_guard<std::mutex> lock(symbols_mutex);
    if (orderBookID == 0)
        deferred_ladder_subs_.clear();
    else
        deferred_ladder_subs_.erase(orderBookID);
}

inline std::shared_ptr<OrderBook> OrderBookStore::GetBookByID(uint32_t orderBookID) const
{
    std::lock_guard<std::mutex> lock(symbols_mutex);
    return FindSymbolByID_Unsafe(orderBookID);
}

inline std::shared_ptr<OrderBook> OrderBookStore::GetBookBySymbol(const std::string &symbol) const
{
    std::lock_guard<std::mutex> lock(symbols_mutex);
    return FindSymbolByName_Unsafe(symbol);
}

inline std::vector<std::shared_ptr<OrderBook>> OrderBookStore::GetAllBooks() const
{
    std::lock_guard<std::mutex> lock(symbols_mutex);
    return all_books;
}

inline bool OrderBookStore::HasSymbol(uint32_t orderBookID) const
{
    std::lock_guard<std::mutex> lock(symbols_mutex);
    return orderbooks_by_id.find(orderBookID) != orderbooks_by_id.end();
}

inline bool OrderBookStore::HasSymbol(const std::string &symbol) const
{
    std::lock_guard<std::mutex> lock(symbols_mutex);
    return orderbooks_by_symbol.find(symbol) != orderbooks_by_symbol.end();
}

inline size_t OrderBookStore::GetSymbolCount() const
{
    std::lock_guard<std::mutex> lock(symbols_mutex);
    return all_books.size();
}

inline void OrderBookStore::Clear()
{
    std::lock_guard<std::mutex> lock(symbols_mutex);
    orderbooks_by_id.clear();
    orderbooks_by_symbol.clear();
    all_books.clear();
}

inline std::vector<std::shared_ptr<OrderBook>> OrderBookStore::GetBooksByProduct(uint8_t product) const
{
    std::lock_guard<std::mutex> lock(symbols_mutex);
    std::vector<std::shared_ptr<OrderBook>> result;

    for (const auto &obook : all_books)
    {
        if (obook->Product == product)
        {
            result.push_back(obook);
        }
    }

    return result;
}

inline std::vector<std::shared_ptr<OrderBook>> OrderBookStore::GetBooksByPartitionName(std::string &partition) const
{
    std::lock_guard<std::mutex> lock(symbols_mutex);
    std::vector<std::shared_ptr<OrderBook>> result;

    for (const auto &obook : all_books)
    {
        if (obook->PartitionName == partition)
        {
            result.push_back(obook);
        }
    }

    return result;
}

inline std::shared_ptr<OrderBook> OrderBookStore::CreateOrderBook(const IMOrderBookDir &orderBookDir) const
{
    return std::make_shared<OrderBook>(orderBookDir);
}

inline std::shared_ptr<OrderBook> OrderBookStore::FindSymbolByID_Unsafe(uint32_t orderBookID) const
{
    auto it = orderbooks_by_id.find(orderBookID);
    return (it != orderbooks_by_id.end()) ? it->second : nullptr;
}

inline std::shared_ptr<OrderBook> OrderBookStore::FindSymbolByName_Unsafe(const std::string &symbol) const
{
    auto it = orderbooks_by_symbol.find(symbol);
    return (it != orderbooks_by_symbol.end()) ? it->second : nullptr;
}

inline void OrderBookStore::InitPrevCloses()
{
    auto &db = PostgreDB::getInstance();

    // En güncel bulten kayıtlarını getir
    auto bulletins = db.getLatestBulletins();

    for (const auto &bulletin : bulletins)
    {
        std::string symbol = bulletin.symbol;

        if (bulletin.market == "PAY")
            symbol = bulletin.symbol + ".E";

        // Limit dosyasından gelen referans fiyat önceliklidir; bülten yalnızca yedek.
        auto book = GetBookBySymbol(symbol);
        if (book && book->GetPrevClose() <= 0)
            book->SetPrevClose(bulletin.closing_price);
    }
}