#pragma once
#include <ctime>
#include <iomanip>
#include <sstream>
#include <string>
#include <algorithm>
#include <cctype>

#ifndef UTILS_HPP
#define UTILS_HPP


// Yardımcı fonksiyon
inline std::string getCurrentDate_yyMMdd() {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_r(&t, &tm);
    std::ostringstream oss;
    oss << std::put_time(&tm, "%y%m%d");
    return oss.str();
}

inline std::string getCurrentDate_yyyyMMdd() {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_r(&t, &tm);
    std::ostringstream oss;
    oss << std::put_time(&tm, "%Y%m%d");
    return oss.str();
}

inline std::string trim(const std::string& s) {
    auto start = std::find_if_not(s.begin(), s.end(), ::isspace);
    auto end   = std::find_if_not(s.rbegin(), s.rend(), ::isspace).base();

    if (start >= end) return ""; // Tümü boşluksa
    return std::string(start, end);
}


#endif // UTILS_HPP