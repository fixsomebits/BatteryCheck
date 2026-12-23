// SPDX-License-Identifier: GPL-3.0-or-later
// BatteryCheck - capacity history recorded by Windows (powercfg /batteryreport)
// Copyright (c) 2026 Markus Debus
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cwchar>
#include "battery.h"
#include "history.h"
#include "util.h"

// civil calendar conversion (proleptic Gregorian calendar)
int DayFromDate(int y, int m, int d)
{
    y -= m <= 2;
    int era = (y >= 0 ? y : y - 399) / 400;
    int yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

void DateFromDay(int day, int& y, int& m, int& d)
{
    int z = day + 719468;
    int era = (z >= 0 ? z : z - 146096) / 146097;
    int doe = z - era * 146097;
    int yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    y = yoe + era * 400 + (m <= 2);
}

std::wstring DateText(int day)
{
    int y, m, d;
    DateFromDay(day, y, m, d);
    SYSTEMTIME st{};
    st.wYear = (WORD)y;
    st.wMonth = (WORD)m;
    st.wDay = (WORD)d;
    wchar_t buf[64];
    if (GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, &st, nullptr, buf, ARRAYSIZE(buf), nullptr)) return buf;
    return Fmt(L"%04d-%02d-%02d", y, m, d);
}

static bool ParseDate(const std::wstring& s, int& day)
{
    int y = 0, m = 0, d = 0;
    if (swscanf(s.c_str(), L"%4d-%2d-%2d", &y, &m, &d) != 3) return false;
    if (y < 2000 || y > 2100 || m < 1 || m > 12 || d < 1 || d > 31) return false;
    day = DayFromDate(y, m, d);
    return true;
}

std::wstring DateText(const std::wstring& iso)
{
    int day = 0;
    return ParseDate(iso, day) ? DateText(day) : iso;
}

// value of an attribute inside one tag, e.g. Attr(L"<X A=\"1\"/>", L"A")
static std::wstring Attr(const std::wstring& tag, const wchar_t* name)
{
    std::wstring key = std::wstring(name) + L"=";
    for (size_t p = tag.find(key); p != std::wstring::npos; p = tag.find(key, p + 1)) {
        if (p == 0 || !iswspace(tag[p - 1])) continue;   // "StartDate" must not match "LocalStartDate"
        size_t q = p + key.size();
        if (q >= tag.size() || (tag[q] != L'"' && tag[q] != L'\'')) continue;
        size_t e = tag.find(tag[q], q + 1);
        if (e == std::wstring::npos) break;
        return tag.substr(q + 1, e - q - 1);
    }
    return std::wstring();
}

std::vector<HistoryPoint> ParseHistoryXml(const std::wstring& xml)
{
    std::vector<HistoryPoint> r;
    for (size_t p = xml.find(L"<HistoryEntry"); p != std::wstring::npos; p = xml.find(L"<HistoryEntry", p + 1)) {
        size_t e = xml.find(L'>', p);
        if (e == std::wstring::npos) break;
        std::wstring tag = xml.substr(p, e - p);
        HistoryPoint h;
        std::wstring date = Attr(tag, L"LocalStartDate");
        if (date.empty()) date = Attr(tag, L"StartDate");
        if (!ParseDate(date, h.day)) continue;
        h.full = _wtoi(Attr(tag, L"FullChargeCapacity").c_str());
        h.design = _wtoi(Attr(tag, L"DesignCapacity").c_str());
        // the values before the battery was replaced belong to the old battery
        std::wstring changed = ToLower(Attr(tag, L"BatteryChanged"));
        if (changed == L"1" || changed == L"true") r.clear();
        if (h.full > 0) r.push_back(h);
    }
    std::stable_sort(r.begin(), r.end(), [](const HistoryPoint& a, const HistoryPoint& b) { return a.day < b.day; });
    return r;
}

static std::vector<HistoryPoint> DemoHistory()
{
    std::vector<HistoryPoint> r;
    int from = 57000, to = 53800, weeks = 92, design = 57000;
    switch (GetDemo()) {
    case Demo::Worn: to = 41600; weeks = 220; break;
    case Demo::Bad:  to = 27400; weeks = 330; break;
    case Demo::Dual: from = design = 81000; to = 73700; weeks = 180; break;
    case Demo::None: case Demo::Unknown: return r;
    default: break;
    }
    SYSTEMTIME st;
    GetLocalTime(&st);
    int end = DayFromDate(st.wYear, st.wMonth, st.wDay) - 2;
    for (int i = 0; i <= weeks; ++i) {
        double x = (double)i / weeks;
        double fall = 0.35 * x + 0.65 * x * x;
        double wave = std::sin(i * 0.37) * 0.35 + std::sin(i * 0.11 + 1) * 0.65;
        double v = from - (from - to) * fall + (x > 0 && x < 1 ? wave * from * 0.006 : 0);
        r.push_back({ end - (weeks - i) * 7, (int)(std::min(v, (double)from) / 10) * 10, design });
    }
    return r;
}

std::vector<HistoryPoint> ReadHistory()
{
    if (GetDemo() != Demo::Off) return DemoHistory();
    std::vector<HistoryPoint> r;

    wchar_t dir[MAX_PATH + 1], sys[MAX_PATH + 1];
    DWORD n = GetTempPathW(ARRAYSIZE(dir), dir);
    if (!n || n > ARRAYSIZE(dir) || !GetSystemDirectoryW(sys, ARRAYSIZE(sys))) return r;
    std::wstring file = JoinPath(dir, Fmt(L"BatteryCheck-%u-%u.xml", (unsigned)GetCurrentProcessId(), (unsigned)GetTickCount()));
    std::wstring exe = JoinPath(sys, L"powercfg.exe");
    std::wstring cmd = L"\"" + exe + L"\" /batteryreport /xml /output \"" + file + L"\"";

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, dir, &si, &pi)) return r;
    if (WaitForSingleObject(pi.hProcess, 60000) == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 2000);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    std::string bytes;
    if (ReadFileBytes(file, bytes)) r = ParseHistoryXml(DecodeText(bytes));
    DeleteFileW(file.c_str());
    return r;
}
