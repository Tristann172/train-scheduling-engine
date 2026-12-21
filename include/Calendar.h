#pragma once
#include <cstdio>
#include <ctime>
#include <string>

// Work in UTC to keep every simulated day exactly 1440 minutes.
namespace Calendar {
constexpr int daysBeforeYear(int year) {
    const int y = year - 1;
    return y * 365 + y / 4 - y / 100 + y / 400;
}

constexpr int defaultEpoch = daysBeforeYear(2026) - daysBeforeYear(1970) + 313; // 10/11/2026
inline int epochDay = defaultEpoch;

inline std::string date(int day) {
    const std::time_t seconds = static_cast<std::time_t>(day) * 86400;
    const auto* value = std::gmtime(&seconds);
    char buffer[16] = {};
    if (value) std::strftime(buffer, sizeof buffer, "%d/%m/%Y", value);
    return buffer;
}

inline bool parseDate(const std::string& value, int& result) {
    int day, month, year;
    if (value.size() != 10 || std::sscanf(value.c_str(), "%2d/%2d/%4d", &day, &month, &year) != 3 ||
        year < 1970 || year > 2999 || month < 1 || month > 12) return false;
    constexpr int offsets[] = {0,31,59,90,120,151,181,212,243,273,304,334};
    const bool leap = daysBeforeYear(year + 1) - daysBeforeYear(year) == 366;
    const int candidate = daysBeforeYear(year) - daysBeforeYear(1970) +
                          offsets[month - 1] + (leap && month > 2) + day - 1;
    if (day < 1 || date(candidate) != value) return false;
    result = candidate;
    return true;
}

inline bool parseTime(const std::string& value, int& minute) {
    int day;
    if (value.size() != 16 || value[10] != ' ' || value[13] != ':' ||
        !parseDate(value.substr(0, 10), day) || day < epochDay) return false;
    for (int i : {11, 12, 14, 15}) {
        if (value[i] < '0' || value[i] > '9') return false;
    }
    const int h = std::stoi(value.substr(11, 2));
    const int m = std::stoi(value.substr(14, 2));
    if (h > 23 || m > 59) return false;
    minute = (day - epochDay) * 1440 + h * 60 + m;
    return true;
}
}
