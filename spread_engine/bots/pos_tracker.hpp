#pragma once

#include <string>
#include <vector>
#include <cstdint>
#include <numeric>
#include <stdexcept>

struct ClosedPosition
{
    double entry_price;
    double exit_price;
    int64_t quantity;
    std::string side; // "Buy" or "Sell"
    uint64_t entry_time;
    uint64_t exit_time;
    double pnl; // Kar/Zarar
};

class PositionTracker
{
public:
    PositionTracker() 
        : open_quantity_(0), open_avg_price_(0.0)
    {
    }
 
    void addExecution(int64_t quantity, double price, const std::string& side, uint64_t timestamp = 0)
    {
        if (quantity <= 0) {
            throw std::invalid_argument("Quantity must be positive");
        }

        if (side != "B" && side != "S") {
            throw std::invalid_argument("Side must be 'B' or 'S'");
        }

        int64_t signed_quantity = (side == "B") ? quantity : -quantity;

        // Pozisyon kapatma kontrolü
        if ((open_quantity_ > 0 && signed_quantity < 0) ||
            (open_quantity_ < 0 && signed_quantity > 0))
        {
            // Pozisyon kapatma veya kısmi kapatma
            int64_t close_quantity = std::min(std::abs(open_quantity_), quantity);
            
            ClosedPosition closed;
            closed.quantity = close_quantity;
            closed.exit_price = price;
            closed.exit_time = timestamp;
            
            if (open_quantity_ > 0) {
                // Long pozisyon kapanıyor
                closed.entry_price = open_avg_price_;
                closed.side = "B";
                closed.pnl = (price - open_avg_price_) * close_quantity;
            } else {
                // Short pozisyon kapanıyor
                closed.entry_price = open_avg_price_;
                closed.side = "S";
                closed.pnl = (open_avg_price_ - price) * close_quantity;
            }
            
            closed_positions_.push_back(closed);

            // Kalan açık pozisyon
            int64_t remaining = std::abs(open_quantity_) - close_quantity;
            if (remaining == 0) {
                open_quantity_ = 0;
                open_avg_price_ = 0.0;
            } else {
                open_quantity_ = (open_quantity_ > 0) ? remaining : -remaining;
                // Ortalama fiyat değişmez
            }

            // Eğer ekstra işlem varsa (pozisyon değişimi)
            int64_t extra = quantity - close_quantity;
            if (extra > 0) {
                // Yeni pozisyon açılıyor
                if (open_quantity_ == 0) {
                    open_quantity_ = signed_quantity > 0 ? extra : -extra;
                    open_avg_price_ = price;
                } else {
                    // Aynı yöne ekleme
                    updateOpenPosition(extra * (signed_quantity > 0 ? 1 : -1), price);
                }
            }
        }
        else if (open_quantity_ == 0)
        {
            // Yeni pozisyon açılıyor
            open_quantity_ = signed_quantity;
            open_avg_price_ = price;
        }
        else if ((open_quantity_ > 0 && signed_quantity > 0) ||
                 (open_quantity_ < 0 && signed_quantity < 0))
        {
            // Aynı yöne ekleme
            updateOpenPosition(signed_quantity, price);
        }
    }

    // Getter metodları
    int64_t getOpenQuantity() const { return open_quantity_; }
    double getOpenAvgPrice() const { return open_quantity_ != 0 ? open_avg_price_ : 0.0; }
    
    std::string getOpenSide() const
    {
        if (open_quantity_ > 0) return "B";
        if (open_quantity_ < 0) return "S";
        return "Neutral";
    }

    const std::vector<ClosedPosition>& getClosedPositions() const
    {
        return closed_positions_;
    }

    double getTotalClosedPnL() const
    {
        return std::accumulate(closed_positions_.begin(), closed_positions_.end(), 0.0,
                              [](double sum, const ClosedPosition& pos) { return sum + pos.pnl; });
    }

    int64_t getTotalClosedQuantity() const
    {
        return std::accumulate(closed_positions_.begin(), closed_positions_.end(), 0LL,
                              [](int64_t sum, const ClosedPosition& pos) { return sum + pos.quantity; });
    } 

    void clear()
    {
        open_quantity_ = 0;
        open_avg_price_ = 0.0;
        closed_positions_.clear();
    }

    // Restart / manuel duzeltme sonrasi acik pozisyonu disaridan yukler.
    // Kapanmis pozisyon gecmisine dokunmaz; sadece acik bacagi set eder.
    void seedOpenPosition(int64_t signed_quantity, double avg_price)
    {
        open_quantity_ = signed_quantity;
        open_avg_price_ = (signed_quantity != 0) ? avg_price : 0.0;
    }

private:
    int64_t open_quantity_;      // Pozitif: Long, Negatif: Short
    double open_avg_price_;
    std::vector<ClosedPosition> closed_positions_;

    void updateOpenPosition(int64_t quantity, double price)
    {
        // Ortalama fiyat hesaplama (aynı yöne ekleme)
        double total_cost = (std::abs(open_quantity_) * open_avg_price_) + (std::abs(quantity) * price);
        int64_t total_quantity = std::abs(open_quantity_) + std::abs(quantity);
        open_avg_price_ = total_cost / total_quantity;
        open_quantity_ += quantity;
    }
};