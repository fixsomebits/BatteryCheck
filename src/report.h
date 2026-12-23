// SPDX-License-Identifier: GPL-3.0-or-later
// BatteryCheck - verdict, formatted values, text / JSON / HTML report
// Copyright (c) 2026 Markus Debus
#pragma once
#include <string>
#include <vector>
#include "battery.h"
#include "history.h"
#include "loadtest.h"

struct Fact { std::wstring label, value; bool known; };

struct Verdict {
    Level level = Level::Unknown;
    std::wstring title, text;
};

struct ReportData {
    DeviceInfo device;
    Snapshot snap;
    std::vector<HistoryPoint> history;
    bool hasTest = false;
    TestResult test;
    int crashPercent = -1;                  // the last load test ended with a power-off at this level
    std::wstring customer, checkedBy, note;
};

std::wstring Num(double v, int decimals);           // with the decimal separator of Windows
std::wstring PercentText(double p, int decimals = 0);
std::wstring CapacityText(int mWh, bool relative);
std::wstring DurationText(int minutes);

// All values of one battery; the order fits a grid with three columns.
std::vector<Fact> Facts(const Battery& b);
std::vector<Fact> TestFacts(const TestResult& t);
std::wstring TestTitle(const TestResult& t);
std::wstring TestText(const TestResult& t);

// Rating of battery i including the load test, if there was one.
Verdict MakeVerdict(const Snapshot& s, size_t i, const TestResult* test, int crashPercent);
Level   WorstLevel(const Snapshot& s);              // Unknown if one battery is unknown and none is worse

std::wstring TextReport(const ReportData& d);
std::wstring JsonReport(const ReportData& d);
std::wstring HtmlReport(const ReportData& d);
