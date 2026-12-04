#pragma once

#include <vector>
#include <cstdint>
#include <algorithm>

struct Level
{
    uint32_t price = 0;
    int64_t qty = 0;
    int32_t count = 0;

    inline bool empty() const
    {
        return qty <= 0 || count <= 0;
    }

    inline void clear()
    {
        qty = 0;
        count = 0;
    }
};

struct TickEntry
{
    int64_t from; // inclusive
    int64_t to;   // inclusive
    int64_t tick;
};

/*
    Single-array ladder with max 1 split
*/
class Ladder
{
public:
    // -------- public API --------

    void init(int64_t floorPrice,
              int64_t ceilingPrice,
              const std::vector<TickEntry> &table)
    {
        buildLayout(floorPrice, ceilingPrice, table);

        bids.assign(totalSize, {});
        asks.assign(totalSize, {});

        bestBid = -1;
        bestAsk = totalSize;
        initialized = true;
    }

    // dq, dc = delta
    // Güncellenen index'i döner (-1 = range dışı/skip)
    inline int updateBid(int64_t price,
                         int64_t dq,
                         int32_t dc)
    {
        int i = priceToIndex(price);

        if (i < 0 || i >= totalSize)
            return -1;

        Level &L = bids[i];
        L.price = price;
        L.qty += dq;
        L.count += dc;

        if (L.empty())
        {
            L.clear();

            if (i == bestBid)
                rebuildBestBid();
        }
        else
        {
            if (i > bestBid)
                bestBid = i;
        }

        return i;
    }

    // Güncellenen index'i döner (-1 = range dışı/skip)
    inline int updateAsk(int64_t price,
                         int64_t dq,
                         int32_t dc)
    {
        int i = priceToIndex(price);

        if (i < 0 || i >= totalSize)
            return -1;

        Level &L = asks[i];

        L.price = price;
        L.qty += dq;
        L.count += dc;

        if (L.empty())
        {
            L.clear();

            if (i == bestAsk)
                rebuildBestAsk();
        }
        else
        {
            if (i < bestAsk)
                bestAsk = i;
        }

        return i;
    }

    // ---------- queries ----------

    inline bool hasBid() const
    {
        return bestBid >= 0;
    }

    inline bool hasAsk() const
    {
        return bestAsk < totalSize;
    }

    inline int64_t bestBidPrice() const
    {
        if (bestBid < 0)
            return 0;

        return indexToPrice(bestBid);
    }

    inline int64_t bestAskPrice() const
    {
        if (bestAsk >= totalSize)
            return 0;

        return indexToPrice(bestAsk);
    }

    inline const Level *bestBidLevel() const
    {
        if (bestBid < 0)
            return nullptr;
        return &bids[bestBid];
    }

    inline const Level *bestAskLevel() const
    {
        if (bestAsk >= totalSize)
            return nullptr;
        return &asks[bestAsk];
    }

    inline int size() const
    {
        return totalSize;
    }

    inline bool isInitialized() const
    {
        return initialized;
    }

    const Level *bidAt(int n) const
    {
        if (bestBid < 0)
            return nullptr;

        return findNth(bids, bestBid, -1, n);
    }

    const Level *askAt(int n) const
    {
        if (bestAsk < 0)
            return nullptr;

        return findNth(asks, bestAsk, +1, n);
    }

    const Level *getPriceLevel(uint32_t price, char side)
    {
        int i = priceToIndex(price);

        if (i < 0 || i >= totalSize)
            return nullptr;

        if (side == 'B')
            return &bids[i];
        else
            return &asks[i];
    }

    // Dirty index ile direkt seviye okuma (LadderDeltaBatch için)
    inline const Level &bidLevelAt(int idx) const { return bids[idx]; }
    inline const Level &askLevelAt(int idx) const { return asks[idx]; }
    inline int64_t priceAtIndex(int idx) const    { return indexToPrice(idx); }

    // Geçerli bir fiyatı n kademe kaydırır (n < 0: aşağı); sonuç taban–tavan aralığına
    // sıkıştırılır. Fiyat merdivende değilse veya ladder kurulmadıysa -1.
    // Yalnızca layout'u (init sonrası değişmez) okur: başka thread'den çağrılabilir.
    inline int64_t shiftPrice(int64_t price, int n) const
    {
        if (!initialized || totalSize <= 0)
            return -1;
        int i = priceToIndex(price);
        if (i < 0 || i >= totalSize || indexToPrice(i) != price)
            return -1;
        i = std::clamp(i + n, 0, totalSize - 1);
        return indexToPrice(i);
    }

    inline void clear()
    {
        for (auto &l : bids)
            l.clear();

        for (auto &l : asks)
            l.clear();

        // initialized = false;
        bestBid = -1;
        bestAsk = totalSize;
    }

    inline void PrintLayout() const
    {
        std::cout << "Ladder Layout: " << std::endl;
        std::cout << " Base Price: " << base << std::endl;
        std::cout << " Tick1:      " << tick1 << std::endl;
        std::cout << " Tick2:      " << tick2 << std::endl;
        std::cout << " SplitPrice: " << splitPrice << std::endl;
        std::cout << " SplitIdx:   " << splitIdx << std::endl;
        std::cout << " TotalSize:  " << totalSize << std::endl;
    }

private:
    // ---------- layout ----------
    bool initialized = false;
    int64_t base = 0;

    int64_t tick1 = 0;
    int64_t tick2 = 0;

    int64_t splitPrice = 0;
    int splitIdx = 0;

    int totalSize = 0;

    std::vector<Level> bids;
    std::vector<Level> asks;

    int bestBid = -1;
    int bestAsk = 0;

    // ---------- layout builder ----------

    void buildLayout(int64_t floor,
                     int64_t ceil,
                     const std::vector<TickEntry> &table)
    {
        base = floor;

        // active segments
        std::vector<TickEntry> segs;

        for (auto &t : table)
        {
            int64_t lo = std::max(t.from, floor);
            int64_t hi = std::min(t.to, ceil);

            if (lo <= hi)
            {
                segs.push_back({lo, hi, t.tick});
            }
        }

        if (segs.empty())
        {
            // fallback
            tick1 = 1;
            splitPrice = ceil;
            splitIdx = (ceil - base) / tick1 + 1;
            totalSize = splitIdx;
            return;
        }

        // sort by price
        std::sort(segs.begin(), segs.end(),
                  [](auto &a, auto &b)
                  {
                      return a.from < b.from;
                  });

        tick1 = segs[0].tick;

        // single tick
        if (segs.size() == 1)
        {
            splitPrice = ceil + tick1;
            splitIdx =
                (ceil - base) / tick1 + 1;

            tick2 = 0;

            totalSize = splitIdx;

            return;
        }

        // two ticks
        tick2 = segs[1].tick;

        splitPrice = segs[1].from;

        splitIdx =
            (splitPrice - base) / tick1;

        int part2 =
            (ceil - splitPrice) / tick2 + 1;

        totalSize = splitIdx + part2;
    }

    template <typename Vec>
    const Level *findNth(const Vec &v,
                         int start,
                         int step,
                         int n) const
    {
        int found = 0;

        for (int i = start;
             i >= 0 && i < (int)v.size();
             i += step)
        {
            if (!v[i].empty())
            {
                if (found == n)
                    return &v[i];

                ++found;
            }
        }

        return nullptr;
    }

    // ---------- mapping ----------

    inline int priceToIndex(int64_t p) const
    {
        if (p < splitPrice)
        {
            return (p - base) / tick1;
        }

        if (tick2 == 0) [[unlikely]]
            return -1;

        return splitIdx +
               (p - splitPrice) / tick2;
    }

    inline int64_t indexToPrice(int i) const
    {
        if (i < splitIdx)
        {
            return base + i * tick1;
        }

        return splitPrice +
               (i - splitIdx) * tick2;
    }

    // ---------- best rebuild ----------

    void rebuildBestBid()
    {
        for (int i = bestBid - 1; i >= 0; --i)
        {
            if (!bids[i].empty())
            {
                bestBid = i;
                return;
            }
        }

        bestBid = -1;
    }

    void rebuildBestAsk()
    {
        for (int i = bestAsk + 1; i < totalSize; ++i)
        {
            if (!asks[i].empty())
            {
                bestAsk = i;
                return;
            }
        }

        bestAsk = totalSize;
    }
};
