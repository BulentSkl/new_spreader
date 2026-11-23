#pragma once

#include <string>
#include <vector>
#include <cstdint>
 

class PairDef  {
public:
    PairDef() = default;

    PairDef(int64_t pairID,
            int64_t spotOBookID,
            std::string spotSymbol,
            int64_t futureOBookID,
            std::string futureSymbol,
            std::string futureExpireDate,
            int64_t pairType,
            int64_t deleted)
        : PairID(pairID),
          SpotOBookID(spotOBookID),
          SpotSymbol(std::move(spotSymbol)),
          FutureOBookID(futureOBookID),
          FutureSymbol(std::move(futureSymbol)),
          FutureExpireDate(std::move(futureExpireDate)),
          PairType(pairType),
          Deleted(deleted)
    {
    }

    
    // Veri alanları
    int64_t PairID = 0;
    int64_t SpotOBookID = 0;
    std::string SpotSymbol;
    int64_t FutureOBookID = 0;
    std::string FutureSymbol;
    std::string FutureExpireDate; // ISO format: YYYY-MM-DD
    int64_t PairType = 0;
    int64_t Deleted = 0;
};
