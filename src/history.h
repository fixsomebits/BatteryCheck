// SPDX-License-Identifier: GPL-3.0-or-later
// BatteryCheck - capacity history recorded by Windows (powercfg /batteryreport)
// Copyright (c) 2026 Markus Debus
#pragma once
#include <string>
#include <vector>

struct HistoryPoint {
    int day = 0;            // days since 1970-01-01
    int full = 0;           // mWh, all batteries together
    int design = 0;         // mWh, 0 = unknown
};

std::vector<HistoryPoint> ParseHistoryXml(const std::wstring& xml);   // sorted by date
std::vector<HistoryPoint> ReadHistory();                              // may take some seconds

int          DayFromDate(int y, int m, int d);
void         DateFromDay(int day, int& y, int& m, int& d);
std::wstring DateText(int day);                  // short date in the Windows format
std::wstring DateText(const std::wstring& iso);  // from YYYY-MM-DD
