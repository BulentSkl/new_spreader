#pragma once

#include <unordered_map>
#include <vector>
#include <memory>
#include <mutex>
#include <string>
#include <algorithm>
#include <postgredb.hpp>
#include "PairDef.hpp"

class PairStore
{
private:
    std::unordered_map<uint32_t, std::shared_ptr<PairDef>> pairs_by_id;

    std::vector<std::shared_ptr<PairDef>> all_pairs;

     std::unordered_map<uint64_t, std::vector<PairDef *>> orderbook_to_pairs;
   //  std::unordered_map<int64_t, std::vector<SpreadCalculator *>> pairid_to_calculators;

    mutable std::mutex pairs_mutex;

    // Private constructor - singleton pattern
    PairStore() = default;

public:
    ~PairStore() = default;

    // Copy constructor ve assignment operator'ı delete ediyoruz
    PairStore(const PairStore &) = delete;
    PairStore &operator=(const PairStore &) = delete;
    PairStore(PairStore &&) = delete;
    PairStore &operator=(PairStore &&) = delete;

    // Singleton instance getter - thread-safe
    static PairStore &GetInstance()
    {
        static PairStore instance;
        return instance;
    }

    bool AddPair(const std::shared_ptr<PairDef> pairdef);

    std::shared_ptr<PairDef> GetPairByID(uint32_t pair_id) const;
    std::vector<std::shared_ptr<PairDef>> GetAllPairs() const;

    void Init();
    void Clear();

private:
    inline std::shared_ptr<PairDef> FindPairByID_Unsafe(uint32_t pair_id) const
    {
        auto it = pairs_by_id.find(pair_id);
        return (it != pairs_by_id.end()) ? it->second : nullptr;
    }
};

inline bool PairStore::AddPair(const std::shared_ptr<PairDef> pairdef)
{
    std::lock_guard<std::mutex> lock(pairs_mutex);
    // Mapping'lere ekle
    pairs_by_id[pairdef->PairID] = pairdef;
    all_pairs.push_back(pairdef);
    return true;
}

inline std::shared_ptr<PairDef> PairStore::GetPairByID(uint32_t pair_id) const
{
    std::lock_guard<std::mutex> lock(pairs_mutex);
    return FindPairByID_Unsafe(pair_id);
}

inline std::vector<std::shared_ptr<PairDef>> PairStore::GetAllPairs() const
{
    std::lock_guard<std::mutex> lock(pairs_mutex);
    return all_pairs;
}

inline void PairStore::Clear()
{
    std::lock_guard<std::mutex> lock(pairs_mutex);
    pairs_by_id.clear();
    all_pairs.clear();
}

inline void PairStore::Init()
{
    // Var olan pair'lere dokunmadan sadece DB'de olup henüz store'da olmayanları ekler
    auto pairs = PostgreDB::getInstance().getPairList();
    for (auto &p : pairs)
    {
        std::lock_guard<std::mutex> lock(pairs_mutex);
        if (pairs_by_id.find(p->PairID) == pairs_by_id.end())
        {
            pairs_by_id[p->PairID] = p;
            all_pairs.push_back(p);
        }
    }
}
