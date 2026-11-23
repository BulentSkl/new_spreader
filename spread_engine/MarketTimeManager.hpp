#pragma once
#include <ctime>
#include <iostream>
#include <iomanip>

class MarketTimeManager
{
public:
    static MarketTimeManager &instance()
    {
        static MarketTimeManager instance_;
        return instance_;
    }

    MarketTimeManager() = default;
    ~MarketTimeManager() = default;

    bool UpdateTime(int32_t second)
    {
        if (market_second_ != second)
        {
            market_second_ = second;

            time_t epoch = static_cast<time_t>(market_second_);
            std::tm timeStruct{};
            localtime_r(&epoch, &timeStruct);

            hour_ = timeStruct.tm_hour;
            minute_ = timeStruct.tm_min;
            sec_ = timeStruct.tm_sec;

         
            return true;
        }
        return false;
    }

    int32_t GetHour() const { return hour_; }
    int32_t GetMinute() const { return minute_; }
    int32_t GetSecond() const { return sec_; }

private:
    int32_t market_second_ = 0;
    int32_t hour_ = 0;
    int32_t minute_ = 0;
    int32_t sec_ = 0;
};
