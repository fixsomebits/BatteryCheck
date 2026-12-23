// SPDX-License-Identifier: GPL-3.0-or-later
// BatteryCheck - verdict, formatted values, text / JSON / HTML report
// Copyright (c) 2026 Markus Debus
#include <windows.h>
#include <algorithm>
#include <cmath>
#include "lang.h"
#include "report.h"
#include "resource.h"
#include "util.h"

std::wstring Num(double v, int decimals)
{
    static const std::wstring sep = [] {
        wchar_t b[8] = L".";
        GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SDECIMAL, b, ARRAYSIZE(b));
        return std::wstring(b);
    }();
    std::wstring s = Fmt(L"%.*f", decimals, v);
    size_t p = s.find_first_of(L".,");
    if (p != std::wstring::npos) s.replace(p, 1, sep);
    return s;
}

std::wstring CapacityText(int v, bool relative)
{
    if (v < 0) return T(S_NA);
    return relative ? std::to_wstring(v) : Num(v / 1000.0, 1) + L" Wh";
}

std::wstring DurationText(int minutes) { return Fmt(T(S_HM), minutes / 60, minutes % 60); }

// "80%" or "80 %", depending on the language (taken from the translated texts)
std::wstring PercentText(double p, int decimals)
{
    bool space = wcsstr(T(S_VT_GOOD), L"\x00A0%%") != nullptr;
    return Num(p, decimals) + (space ? L"\x00A0%" : L"%");
}

std::vector<Fact> Facts(const Battery& b)
{
    std::vector<Fact> r;
    auto add = [&](StrId label, const std::wstring& v, bool known) {
        r.push_back({ T(label), known ? v : std::wstring(T(S_NA)), known });
    };
    add(S_R_FULL, CapacityText(b.full, b.relative), b.full > 0);
    add(S_R_DESIGN, CapacityText(b.design, b.relative), b.design > 0);
    add(S_R_CYCLES, std::to_wstring(b.cycles), b.cycles > 0);

    double p = b.Percent();
    add(S_R_LEVEL, PercentText(p < 0 ? 0 : std::floor(p + 0.5)), p >= 0);
    add(S_R_STATE, T(b.charging ? S_ST_CHARGING : b.discharging ? S_ST_DISCHARGING : S_ST_IDLE), true);
    bool rate = b.hasRate && !b.relative;
    int left = rate && b.rate < 0 && b.remaining >= 0 ? (int)(60.0 * b.remaining / -b.rate) : -1;
    if (left > 99 * 60) left = -1;
    if (left >= 0) add(S_R_REMAIN, DurationText(left), true);
    else r.push_back({ T(S_R_REMAIN), b.discharging ? T(S_NA) : L"\x2013", !b.discharging });

    add(S_R_POWER, Num(std::fabs(b.rate / 1000.0), 1) + L" W", rate);
    add(S_R_VOLTAGE, Num(b.voltage / 1000.0, 2) + L" V", b.voltage > 0);
    add(S_R_TEMP, Num(b.tempDeciC / 10.0, 1) + L" \x00B0" L"C", b.HasTemp());

    add(S_R_MANUF, b.manufacturer, !b.manufacturer.empty());
    add(S_R_MODEL, b.name, !b.name.empty());
    add(S_R_SERIAL, b.serial, !b.serial.empty());
    add(S_R_CHEM, b.chemistry, !b.chemistry.empty());
    add(S_R_DATE, DateText(b.madeOn), !b.madeOn.empty());
    return r;
}

// ---------------------------------------------------------------- verdict

std::wstring TestTitle(const TestResult& t)
{
    switch (t.level) {
    case Level::Good: return T(S_T_OK);
    case Level::Worn: return T(S_T_WARN);
    case Level::Bad:  return T(S_T_BAD);
    default: break;
    }
    if (t.end == TestEnd::AcConnected) return T(S_T_AC);
    if (t.end == TestEnd::User) return T(S_T_USER);
    return T(S_T_NODATA);
}

std::wstring TestText(const TestResult& t)
{
    if (t.level == Level::Good) return T(S_T_X_OK);
    std::wstring s;
    if (t.level == Level::Unknown) return s;
    if (t.sagBad()) s = T(S_T_X_SAG);
    if (t.excessBad()) s += (s.empty() ? L"" : L" ") + std::wstring(T(S_T_X_EXCESS));
    return s;
}

std::vector<Fact> TestFacts(const TestResult& t)
{
    std::vector<Fact> r;
    auto add = [&](StrId label, const std::wstring& v, bool known) {
        r.push_back({ T(label), known ? v : std::wstring(T(S_NA)), known });
    };
    add(S_T_AVG, Num(t.avgWatts, 1) + L" W", t.avgWatts > 0);
    // the limit depends on the load, so it is shown together with the value
    add(S_T_SAG, PercentText(t.sagPercent, 1) + (t.sagBad() ? L" (\x2265 " : L" (< ") + PercentText(t.sagWarn, 1) + L")", t.sagPercent >= 0);
    add(S_T_RUNTIME, DurationText(std::max(0, t.runtimeMin)), t.runtimeMin >= 0);
    add(S_T_EXCESS, PercentText(t.excess, 1), t.excess >= 0);
    add(S_R_LEVEL, PercentText(t.startPercent) + L" \x2192 " + PercentText(t.endPercent), t.startPercent >= 0);
    return r;
}

Verdict MakeVerdict(const Snapshot& s, size_t i, const TestResult* test, int crash)
{
    Verdict v;
    if (i >= s.batteries.size()) {
        v.title = T(S_V_NOBAT);
        v.text = T(S_VT_NOBAT);
        return v;
    }
    const Battery& b = s.batteries[i];
    double h = b.Health();
    v.level = RateHealth(h);
    if (v.level == Level::Unknown) v.text = T(S_VT_UNKNOWN);
    else if (HealthImplausible(b)) v.text = Fmt(T(S_VT_IMPLAUSIBLE), b.cycles);
    else v.text = Fmt(T(v.level == Level::Good ? S_VT_GOOD : v.level == Level::Worn ? S_VT_WORN : S_VT_BAD), ShownHealth(h));

    // the load test can only make the rating worse
    if (crash >= 0 && s.batteries.size() == 1) {
        v.level = Level::Bad;
        v.text = Fmt(T(S_T_CRASH), crash);
    } else if (test && test->level > v.level && test->level != Level::Good &&
               (test->battery == (int)i || s.batteries.size() == 1)) {
        v.level = test->level;
        v.text = TestText(*test);
    }
    v.title = T(v.level == Level::Good ? S_V_GOOD : v.level == Level::Worn ? S_V_WORN :
                v.level == Level::Bad ? S_V_BAD : S_V_UNKNOWN);
    return v;
}

Level WorstLevel(const Snapshot& s)
{
    Level w = Level::Unknown;
    bool unknown = s.batteries.empty();
    for (const Battery& b : s.batteries) {
        Level l = RateHealth(b.Health());
        if (l == Level::Unknown) unknown = true;
        w = std::max(w, l);
    }
    return unknown && w <= Level::Good ? Level::Unknown : w;
}

// ---------------------------------------------------------------- text

static std::wstring AppName() { return std::wstring(L"FixSomeBits BatteryCheck ") + FSBB_VERSION_W; }

static std::wstring Today()
{
    SYSTEMTIME st;
    GetLocalTime(&st);
    return DateText(DayFromDate(st.wYear, st.wMonth, st.wDay));
}

static std::wstring NowText()
{
    wchar_t t[32] = L"";
    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, nullptr, nullptr, t, ARRAYSIZE(t));
    return Today() + L" " + t;
}

std::wstring TextReport(const ReportData& d)
{
    std::vector<Fact> rows;
    std::wstring out = std::wstring(T(S_P_TITLE)) + L" \x2013 " + NowText() + L"\n";
    if (GetDemo() != Demo::Off) out += std::wstring(T(S_DEMO)) + L"\n";
    size_t w = 0;
    auto flush = [&] {
        w = 0;
        for (const Fact& f : rows) w = std::max(w, f.label.size());
        for (const Fact& f : rows) out += L"  " + f.label + L":" + std::wstring(w - f.label.size() + 2, L' ') + f.value + L"\n";
        rows.clear();
    };
    out += L"\n";
    rows.push_back({ T(S_P_DEVICE), d.device.Title(), true });
    if (!d.device.serial.empty()) rows.push_back({ T(S_R_SERIAL), d.device.serial, true });
    rows.push_back({ T(S_P_COMPUTER), d.device.computer, true });
    rows.push_back({ T(S_P_OS), d.device.os, true });
    flush();
    if (d.snap.batteries.empty()) return out + L"\n" + T(S_V_NOBAT) + L"\n" + T(S_VT_NOBAT) + L"\n";
    for (size_t i = 0; i < d.snap.batteries.size(); ++i) {
        const Battery& b = d.snap.batteries[i];
        Verdict v = MakeVerdict(d.snap, i, d.hasTest ? &d.test : nullptr, d.crashPercent);
        out += L"\n" + (d.snap.batteries.size() > 1 ? Fmt(T(S_BATTERY_N), (int)i + 1) : std::wstring(T(S_P_BATTERY))) + L": " + v.title;
        if (b.Health() >= 0) out += L" (" + PercentText(ShownHealth(b.Health())) + L")";
        out += L"\n" + v.text + L"\n";
        for (const Fact& f : Facts(b)) rows.push_back(f);
        flush();
    }
    if (d.hasTest) {
        out += L"\n" + TestTitle(d.test) + L"\n";
        for (const Fact& f : TestFacts(d.test)) rows.push_back(f);
        flush();
    }
    return out;
}

// ---------------------------------------------------------------- JSON

static std::wstring JsonStr(const std::wstring& s)
{
    std::wstring r = L"\"";
    for (wchar_t c : s) {
        if (c == L'"' || c == L'\\') { r += L'\\'; r += c; }
        else if (c < 32) r += Fmt(L"\\u%04x", (unsigned)c);
        else r += c;
    }
    return r + L"\"";
}

static std::wstring JsonNum(double v, bool known, int decimals = 0)
{
    if (!known) return L"null";
    std::wstring s = Fmt(L"%.*f", decimals, v);
    for (wchar_t& c : s) if (c == L',') c = L'.';
    return s;
}

static const wchar_t* LevelId(Level l)
{
    return l == Level::Good ? L"good" : l == Level::Worn ? L"worn" : l == Level::Bad ? L"bad" : L"unknown";
}

std::wstring JsonReport(const ReportData& d)
{
    SYSTEMTIME st;
    GetLocalTime(&st);
    std::wstring o = L"{\n";
    o += L"  \"program\": " + JsonStr(AppName()) + L",\n";
    o += Fmt(L"  \"date\": \"%04d-%02d-%02dT%02d:%02d:%02d\",\n", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    if (GetDemo() != Demo::Off) o += L"  \"demo\": true,\n";
    o += L"  \"computer\": " + JsonStr(d.device.computer) + L",\n";
    o += L"  \"manufacturer\": " + JsonStr(d.device.manufacturer) + L",\n";
    o += L"  \"model\": " + JsonStr(d.device.model) + L",\n";
    o += L"  \"serial\": " + JsonStr(d.device.serial) + L",\n";
    o += L"  \"os\": " + JsonStr(d.device.os) + L",\n";
    o += std::wstring(L"  \"powerSupplyConnected\": ") + (d.snap.onAc ? L"true" : L"false") + L",\n";
    o += std::wstring(L"  \"rating\": \"") + LevelId(WorstLevel(d.snap)) + L"\",\n";
    o += L"  \"batteries\": [";
    for (size_t i = 0; i < d.snap.batteries.size(); ++i) {
        const Battery& b = d.snap.batteries[i];
        o += i ? L",\n    {\n" : L"\n    {\n";
        o += std::wstring(L"      \"rating\": \"") + LevelId(RateHealth(b.Health())) + L"\",\n";
        o += L"      \"healthPercent\": " + JsonNum(b.Health(), b.Health() >= 0, 1) + L",\n";
        o += std::wstring(L"      \"capacityUnit\": \"") + (b.relative ? L"relative" : L"mWh") + L"\",\n";
        o += std::wstring(L"      \"designCapacity\": ") + JsonNum(b.design, b.design > 0) + L",\n";
        o += std::wstring(L"      \"fullChargeCapacity\": ") + JsonNum(b.full, b.full > 0) + L",\n";
        o += std::wstring(L"      \"remainingCapacity\": ") + JsonNum(b.remaining, b.remaining >= 0) + L",\n";
        o += L"      \"chargePercent\": " + JsonNum(b.Percent(), b.Percent() >= 0, 1) + L",\n";
        o += L"      \"cycleCount\": " + JsonNum(b.cycles, b.cycles > 0) + L",\n";
        o += std::wstring(L"      \"charging\": ") + (b.charging ? L"true" : L"false") + L",\n";
        o += std::wstring(L"      \"discharging\": ") + (b.discharging ? L"true" : L"false") + L",\n";
        o += L"      \"powerW\": " + JsonNum(b.rate / 1000.0, b.hasRate && !b.relative, 2) + L",\n";
        o += L"      \"voltageV\": " + JsonNum(b.voltage / 1000.0, b.voltage > 0, 3) + L",\n";
        o += L"      \"temperatureC\": " + JsonNum(b.tempDeciC / 10.0, b.HasTemp(), 1) + L",\n";
        o += L"      \"manufacturer\": " + JsonStr(b.manufacturer) + L",\n";
        o += L"      \"model\": " + JsonStr(b.name) + L",\n";
        o += L"      \"serial\": " + JsonStr(b.serial) + L",\n";
        o += L"      \"chemistry\": " + JsonStr(b.chemistry) + L",\n";
        o += L"      \"manufactureDate\": " + (b.madeOn.empty() ? std::wstring(L"null") : JsonStr(b.madeOn)) + L"\n    }";
    }
    o += d.snap.batteries.empty() ? L"]\n}\n" : L"\n  ]\n}\n";
    return o;
}

// ---------------------------------------------------------------- HTML

static std::wstring H(const std::wstring& s)
{
    std::wstring r;
    for (wchar_t c : s) {
        switch (c) {
        case L'&': r += L"&amp;"; break;
        case L'<': r += L"&lt;"; break;
        case L'>': r += L"&gt;"; break;
        case L'"': r += L"&quot;"; break;
        case L'\r': break;
        case L'\n': r += L"<br>"; break;
        default: r += c;
        }
    }
    return r;
}

static const wchar_t* HtmlColor(Level l)
{
    return l == Level::Good ? L"#177a45" : l == Level::Worn ? L"#a86500" : l == Level::Bad ? L"#c42b31" : L"#5c6670";
}

static std::wstring SvgNum(double v)
{
    std::wstring s = Fmt(L"%.1f", v);
    for (wchar_t& c : s) if (c == L',') c = L'.';
    return s;
}

static std::wstring Gauge(double health, Level l)
{
    const double circ = 2 * 3.14159265358979 * 52;
    bool whole = health >= 100;
    // the round ends must not hide the gap
    double part = whole ? circ + 10 : std::max(0.1, std::max(0.0, health) / 100 * circ - 13);
    std::wstring s = L"<svg class=\"gauge\" viewBox=\"0 0 130 130\" role=\"img\">"
        L"<circle cx=\"65\" cy=\"65\" r=\"52\" fill=\"none\" stroke=\"#e4e8ec\" stroke-width=\"13\"/>";
    if (health >= 0)
        s += std::wstring(L"<circle cx=\"65\" cy=\"65\" r=\"52\" fill=\"none\" stroke=\"") + HtmlColor(l) +
             L"\" stroke-width=\"13\" stroke-linecap=\"round\" transform=\"rotate(-82.8 65 65)\" stroke-dasharray=\"" +
             SvgNum(part) + L" " + SvgNum(circ + 10) + L"\"/>";
    s += L"<text x=\"65\" y=\"75\" text-anchor=\"middle\" font-size=\"29\" font-weight=\"600\" fill=\"#1b1f24\">" +
         (health >= 0 ? PercentText(ShownHealth(health)) : std::wstring(L"?")) + L"</text></svg>";
    return s;
}

static std::wstring HistorySvg(const std::vector<HistoryPoint>& h)
{
    const double W = 720, Ht = 210, L = 52, R = 10, Tp = 10, B = 26;
    int d0 = h.front().day, d1 = std::max(h.back().day, d0 + 1);
    int top = 0;
    for (const HistoryPoint& p : h) top = std::max({ top, p.full, p.design });
    double step = 5000;
    while (top / step > 5) step *= 2;
    double maxV = std::ceil(top / step) * step;
    auto X = [&](int day) { return L + (W - L - R) * (day - d0) / (d1 - d0); };
    auto Y = [&](double v) { return Tp + (Ht - Tp - B) * (1 - v / maxV); };
    std::wstring s = L"<svg class=\"chart\" viewBox=\"0 0 720 210\" role=\"img\">";
    for (double v = 0; v <= maxV + 1; v += step)
        s += L"<line x1=\"" + SvgNum(L) + L"\" x2=\"" + SvgNum(W - R) + L"\" y1=\"" + SvgNum(Y(v)) + L"\" y2=\"" + SvgNum(Y(v)) +
             L"\" stroke=\"#e4e8ec\"/><text x=\"" + SvgNum(L - 7) + L"\" y=\"" + SvgNum(Y(v) + 4) +
             L"\" text-anchor=\"end\" font-size=\"11\" fill=\"#5c6670\">" + Num(v / 1000, 0) + L" Wh</text>";
    std::wstring line, design;
    for (const HistoryPoint& p : h) {
        line += SvgNum(X(p.day)) + L"," + SvgNum(Y(p.full)) + L" ";
        if (p.design > 0) design += SvgNum(X(p.day)) + L"," + SvgNum(Y(p.design)) + L" ";
    }
    if (!design.empty())
        s += L"<polyline fill=\"none\" stroke=\"#5c6670\" stroke-width=\"1.5\" stroke-dasharray=\"5 4\" points=\"" + design + L"\"/>";
    s += L"<polyline fill=\"none\" stroke=\"#2563eb\" stroke-width=\"2.5\" stroke-linejoin=\"round\" points=\"" + line + L"\"/>";
    s += L"<text x=\"" + SvgNum(L) + L"\" y=\"205\" font-size=\"11\" fill=\"#5c6670\">" + H(DateText(d0)) + L"</text>";
    s += L"<text x=\"" + SvgNum(W - R) + L"\" y=\"205\" text-anchor=\"end\" font-size=\"11\" fill=\"#5c6670\">" + H(DateText(h.back().day)) + L"</text>";
    s += L"</svg><p class=\"key\"><i class=\"full\"></i>" + H(T(S_R_FULL)) + L"<i class=\"design\"></i>" + H(T(S_R_DESIGN)) + L"</p>";
    return s;
}

static std::wstring Table(const std::vector<Fact>& f)
{
    std::wstring s = L"<table>";
    for (const Fact& x : f)
        s += L"<tr><th>" + H(x.label) + L"</th><td" + (x.known ? L"" : L" class=\"na\"") + L">" + H(x.value) + L"</td></tr>";
    return s + L"</table>";
}

std::wstring HtmlReport(const ReportData& d)
{
    std::wstring o = std::wstring(L"<!DOCTYPE html>\n<html lang=\"") + LangCurrent() + L"\">\n<head>\n<meta charset=\"utf-8\">\n"
        L"<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n<title>" + H(T(S_P_TITLE)) + L" \x2013 " + H(d.device.Title()) + L"</title>\n<style>\n"
        L"*{box-sizing:border-box}body{margin:0;background:#f3f4f6;color:#1b1f24;font:15px/1.45 \"Segoe UI\",system-ui,sans-serif}\n"
        L"main{max-width:800px;margin:24px auto;background:#fff;padding:36px 40px;border-radius:12px}\n"
        L"h1{font-size:26px;margin:0}h2{font-size:17px;margin:28px 0 8px}p{margin:0 0 8px}.date{color:#5c6670;margin-bottom:18px}\n"
        L"table{width:100%;border-collapse:collapse}th{width:45%;text-align:left;font-weight:400;color:#5c6670}th,td{padding:4px 0;border-bottom:1px solid #e4e8ec;vertical-align:top}td{overflow-wrap:anywhere}\n"
        L".na{color:#5c6670}.verdict{display:flex;gap:24px;align-items:center;margin:10px 0 14px}.gauge{width:130px;flex:none}.verdict b{font-size:21px;display:block;margin-bottom:4px}\n"
        L".chart{width:100%;height:auto}.key{font-size:13px;color:#5c6670}.key i{display:inline-block;width:22px;margin:0 7px 4px 0}.full{border-top:3px solid #2563eb}.design{border-top:2px dashed #5c6670;margin-left:22px!important}\n"
        L".demo{border:2px solid #c42b31;color:#c42b31;font-weight:600;padding:6px 12px;margin-bottom:16px}footer{margin-top:28px;font-size:12.5px;color:#5c6670}a{color:inherit}section{break-inside:avoid}\n"
        L"@media print{body{background:#fff;font-size:10.5pt}main{margin:0;padding:0;max-width:none}.gauge,.chart{print-color-adjust:exact;-webkit-print-color-adjust:exact}h2{margin-top:16px}}\n"
        L"@media(max-width:560px){main{margin:0;padding:22px 18px;border-radius:0}.verdict{flex-direction:column;align-items:flex-start}}\n"
        L"</style>\n</head>\n<body>\n<main>\n";
    if (GetDemo() != Demo::Off) o += L"<p class=\"demo\">" + H(T(S_DEMO)) + L"</p>\n";
    o += L"<h1>" + H(T(S_P_TITLE)) + L"</h1>\n<p class=\"date\">" + H(NowText()) + L"</p>\n";

    std::vector<Fact> dev;
    auto label = [](StrId id) {   // "Customer:" is used without the colon in tables
        std::wstring s = Trim(T(id));
        while (!s.empty() && (s.back() == L':' || s.back() == L' ' || s.back() == L'\x00A0')) s.pop_back();
        return s;
    };
    if (!d.customer.empty()) dev.push_back({ label(S_D_CUSTOMER), d.customer, true });
    dev.push_back({ T(S_P_DEVICE), d.device.Title(), true });
    if (!d.device.serial.empty()) dev.push_back({ T(S_R_SERIAL), d.device.serial, true });
    dev.push_back({ T(S_P_COMPUTER), d.device.computer, true });
    dev.push_back({ T(S_P_OS), d.device.os, true });
    if (!d.checkedBy.empty()) dev.push_back({ label(S_D_CHECKEDBY), d.checkedBy, true });
    o += Table(dev) + L"\n";

    if (d.snap.batteries.empty())
        o += L"<h2>" + H(T(S_V_NOBAT)) + L"</h2>\n<p>" + H(T(S_VT_NOBAT)) + L"</p>\n";
    for (size_t i = 0; i < d.snap.batteries.size(); ++i) {
        const Battery& b = d.snap.batteries[i];
        Verdict v = MakeVerdict(d.snap, i, d.hasTest ? &d.test : nullptr, d.crashPercent);
        o += L"<section><h2>" + H(d.snap.batteries.size() > 1 ? Fmt(T(S_BATTERY_N), (int)i + 1) : std::wstring(T(S_P_BATTERY))) + L"</h2>\n";
        o += L"<div class=\"verdict\">" + Gauge(b.Health(), v.level) + L"<div><b style=\"color:" + HtmlColor(v.level) + L"\">" +
             H(v.title) + L"</b>" + H(v.text) + L"</div></div>\n" + Table(Facts(b)) + L"</section>\n";
    }
    if (!d.snap.batteries.empty()) {
        if (d.history.size() >= 2) {
            std::wstring note = Fmt(T(S_H_SINCE), DateText(d.history.front().day).c_str());
            if (d.snap.batteries.size() > 1) note += std::wstring(L" (") + T(S_H_ALL) + L")";
            o += L"<section><h2>" + H(T(S_TAB_HISTORY)) + L"</h2>\n<p class=\"na\">" + H(note) + L"</p>\n" + HistorySvg(d.history) + L"</section>\n";
        }
        o += L"<section><h2>" + H(T(S_TAB_TEST)) + L"</h2>\n";
        if (d.hasTest) {
            o += L"<p><b style=\"color:" + std::wstring(HtmlColor(d.test.level)) + L"\">" + H(TestTitle(d.test)) + L"</b></p>\n";
            std::wstring t = TestText(d.test);
            if (!t.empty()) o += L"<p>" + H(t) + L"</p>\n";
            o += Table(TestFacts(d.test)) + L"\n";
        } else if (d.crashPercent >= 0) {
            o += L"<p>" + H(Fmt(T(S_T_CRASH), d.crashPercent)) + L"</p>\n";
        } else {
            o += L"<p class=\"na\">" + H(T(S_P_NOTTESTED)) + L"</p>\n";
        }
        o += L"</section>\n";
    }
    if (!d.note.empty()) o += L"<section><h2>" + H(label(S_D_NOTE)) + L"</h2>\n<p>" + H(d.note) + L"</p></section>\n";
    o += L"<footer><p>" + H(Fmt(T(S_P_LEGEND), 0)) + L"</p>\n<p>" + H(T(S_P_SOURCE)) + L"</p>\n<p>" +
         H(Fmt(T(S_P_CREATED), AppName().c_str())) + L" \x00B7 <a href=\"https://github.com/fixsomebits/BatteryCheck\">github.com/fixsomebits/BatteryCheck</a></p></footer>\n"
         L"</main>\n</body>\n</html>\n";
    return o;
}
