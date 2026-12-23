// SPDX-License-Identifier: GPL-3.0-or-later
// BatteryCheck - main window
// Copyright (c) 2026 Markus Debus
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include "gui.h"
#include "lang.h"
#include "loadtest.h"
#include "report.h"
#include "resource.h"
#include "theme.h"
#include "util.h"

using Gdiplus::Graphics;
using Gdiplus::REAL;

namespace {

const wchar_t* kClass = L"BatteryCheck.Main";
const wchar_t* kProjectUrl = L"https://github.com/fixsomebits/BatteryCheck";
const wchar_t* kWebsiteUrl = L"https://www.fixsomebits.net";
const wchar_t* kMailAddr   = L"info@fixsomebits.net";
const UINT WM_APP_SNAPSHOT = WM_APP + 1;    // lParam: Snapshot*
const UINT WM_APP_HISTORY  = WM_APP + 2;    // lParam: std::vector<HistoryPoint>*
const int kMinutes[] = { 3, 5, 10, 20 };

struct Rects { RECT head, left, right, bottom, body; };

struct State {
    HINSTANCE inst = nullptr;
    HWND wnd = nullptr;
    HWND bMenu = nullptr, bReport = nullptr, bBattery = nullptr, bHist = nullptr, bTest = nullptr, bMinutes = nullptr, bStart = nullptr;
    HWND hot = nullptr;
    UINT dpi = 96;
    HFONT fText = nullptr, fSmall = nullptr, fBold = nullptr, fTitle = nullptr, fVerdict = nullptr, fHuge = nullptr;
    HBRUSH cardBrush = nullptr, editBrush = nullptr;
    HICON iconBig = nullptr, iconSmall = nullptr;
    ThemeMode mode = ThemeMode::Auto;
    Palette pal;

    DeviceInfo device;
    bool loaded = false, historyLoaded = false;
    Snapshot snap;
    std::vector<HistoryPoint> history;
    size_t battery = 0;                 // selected battery
    bool pageTest = false;
    int hoverX = -1;                    // mouse position in the history chart

    LoadTest test;
    CpuLoad load;
    int minutes = 5;
    bool hasResult = false;
    TestResult result;
    int crash = -1;                     // charge level at which the last load test broke off
    double markerTime = 0;

    HANDLE stop = nullptr, poll = nullptr, hist = nullptr;
    volatile LONG interval = 2000;
} g;

int S(int v) { return MulDiv(v, (int)g.dpi, 96); }

// ---------------------------------------------------------------- fonts, theme

UINT DpiOf(HWND h)
{
    typedef UINT(WINAPI * Fn)(HWND);
    static Fn fn = reinterpret_cast<Fn>(reinterpret_cast<void*>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow")));
    if (fn && h) return fn(h);
    HDC dc = GetDC(nullptr);
    UINT d = (UINT)GetDeviceCaps(dc, LOGPIXELSX);
    ReleaseDC(nullptr, dc);
    return d ? d : 96;
}

HFONT MakeFont(int tenthPt, int weight)
{
    return CreateFontW(-MulDiv(tenthPt, (int)g.dpi, 720), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

void CreateFonts()
{
    for (HFONT* f : { &g.fText, &g.fSmall, &g.fBold, &g.fTitle, &g.fVerdict, &g.fHuge })
        if (*f) DeleteObject(*f);
    g.fText = MakeFont(95, FW_NORMAL);
    g.fSmall = MakeFont(90, FW_NORMAL);
    g.fBold = MakeFont(105, FW_SEMIBOLD);
    g.fTitle = MakeFont(150, FW_SEMIBOLD);
    g.fVerdict = MakeFont(135, FW_SEMIBOLD);
    g.fHuge = MakeFont(280, FW_SEMIBOLD);
}

void ApplyTheme()
{
    g.pal = LoadPalette(g.mode);
    if (g.cardBrush) DeleteObject(g.cardBrush);
    if (g.editBrush) DeleteObject(g.editBrush);
    g.cardBrush = CreateSolidBrush(g.pal.card);
    g.editBrush = CreateSolidBrush(g.pal.back);
    ApplyMenuTheme(g.mode, g.pal.dark);
    if (g.wnd) {
        ApplyTitleBar(g.wnd, g.pal.dark);
        RedrawWindow(g.wnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }
}

std::wstring WndText(HWND h)
{
    int n = GetWindowTextLengthW(h);
    std::wstring s((size_t)n + 1, L'\0');
    GetWindowTextW(h, &s[0], n + 1);
    s.resize((size_t)n);
    return s;
}

// ---------------------------------------------------------------- buttons

bool IsTab(HWND b) { return b == g.bHist || b == g.bTest; }
bool IsDrop(HWND b) { return b == g.bMenu || b == g.bBattery || b == g.bMinutes; }

LRESULT CALLBACK ButtonProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR)
{
    switch (m) {
    case WM_MOUSEMOVE:
        if (g.hot != h) {
            g.hot = h;
            TRACKMOUSEEVENT t{ sizeof(t), TME_LEAVE, h, 0 };
            TrackMouseEvent(&t);
            InvalidateRect(h, nullptr, FALSE);
        }
        break;
    case WM_MOUSELEAVE:
        if (g.hot == h) g.hot = nullptr;
        InvalidateRect(h, nullptr, FALSE);
        break;
    case WM_ERASEBKGND: return 1;
    case WM_NCDESTROY:
        if (g.hot == h) g.hot = nullptr;
        RemoveWindowSubclass(h, ButtonProc, id);
        break;
    }
    return DefSubclassProc(h, m, w, l);
}

HWND MakeButton(HWND parent, const std::wstring& text, int id)
{
    HWND h = CreateWindowExW(0, L"BUTTON", text.c_str(), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                             0, 0, 10, 10, parent, (HMENU)(INT_PTR)id, g.inst, nullptr);
    SetWindowSubclass(h, ButtonProc, 1, 0);
    return h;
}

void DrawButton(const DRAWITEMSTRUCT* d)
{
    HWND b = d->hwndItem;
    int w = d->rcItem.right, h = d->rcItem.bottom;
    HDC dc = CreateCompatibleDC(d->hDC);
    HBITMAP bmp = CreateCompatibleBitmap(d->hDC, w, h);
    HGDIOBJ old = SelectObject(dc, bmp);
    const Palette& p = g.pal;
    bool header = b == g.bMenu || b == g.bReport || b == g.bBattery;
    HBRUSH bg = CreateSolidBrush(header ? p.back : p.card);
    FillRect(dc, &d->rcItem, bg);
    DeleteObject(bg);

    bool off = (d->itemState & ODS_DISABLED) != 0;
    bool hot = !off && (g.hot == b || (d->itemState & ODS_SELECTED));
    bool primary = (b == g.bStart && !g.test.Running()) || GetDlgCtrlID(b) == IDOK;
    bool active = (b == g.bHist && !g.pageTest) || (b == g.bTest && g.pageTest);
    COLORREF text = off ? p.dim : p.text;
    RECT r = d->rcItem;
    {
        Graphics gr(dc);
        gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        if (IsTab(b)) {
            text = active ? p.text : p.dim;
            if (hot && !active) FillRound(gr, r, S(6), p.buttonHot, p.buttonHot);
            if (active) {
                Gdiplus::SolidBrush u(GC(p.accent));
                gr.FillRectangle(&u, (REAL)S(8), (REAL)(h - S(3)), (REAL)(w - S(16)), (REAL)S(3));
            }
            if (hot && !active && p.accentText != p.text && p.dim == p.text) text = p.accentText;   // high contrast
        } else if (primary && !off) {
            FillRound(gr, r, S(6), p.accent, hot ? p.text : p.accent);
            text = p.accentText;
        } else {
            FillRound(gr, r, S(6), hot ? p.buttonHot : off ? p.card : p.button, p.border);
            if (hot && p.dim == p.text) text = p.accentText;
        }
        if ((d->itemState & ODS_FOCUS) && !(d->itemState & ODS_NOFOCUSRECT)) {
            Gdiplus::Pen pen(GC(primary ? p.accentText : p.accent), (REAL)S(2));
            gr.DrawRectangle(&pen, (REAL)S(3), (REAL)S(3), (REAL)(w - 2 * S(3) - 1), (REAL)(h - 2 * S(3) - 1));
        }
        if (IsDrop(b)) {    // small arrow
            Gdiplus::Pen pen(GC(text), (REAL)S(15) / 10);
            REAL ax = (REAL)(w - S(17)), ay = (REAL)h / 2 - (REAL)S(1), s = (REAL)S(4);
            Gdiplus::PointF pt[3] = { { ax - s, ay - s / 2 }, { ax, ay + s / 2 }, { ax + s, ay - s / 2 } };
            gr.DrawLines(&pen, pt, 3);
            r.right -= S(18);
        }
    }
    DrawStr(dc, g.fText, text, r, WndText(b), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    BitBlt(d->hDC, 0, 0, w, h, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old);
    DeleteObject(bmp);
    DeleteDC(dc);
}

// ---------------------------------------------------------------- layout

Rects Layout()
{
    RECT c;
    GetClientRect(g.wnd, &c);
    int m = S(20), y1 = S(72), lw = S(312), gap = S(14);
    int h1 = c.bottom < S(675) ? S(288) : S(306);       // more room for the lower part on small screens
    Rects r;
    r.head = { m, S(14), c.right - m, y1 - S(8) };
    r.left = { m, y1, m + lw, y1 + h1 };
    r.right = { m + lw + gap, y1, c.right - m, y1 + h1 };
    r.bottom = { m, y1 + h1 + gap, c.right - m, c.bottom - m };
    r.body = { r.bottom.left + S(18), r.bottom.top + S(52), r.bottom.right - S(18), r.bottom.bottom - S(14) };
    return r;
}

int ButtonWidth(HWND b)
{
    HDC dc = GetDC(g.wnd);
    int w = StrWidth(dc, g.fText, WndText(b)) + S(IsDrop(b) ? 42 : 26);
    ReleaseDC(g.wnd, dc);
    return w;
}

bool CanTest() { return g.loaded && !g.snap.batteries.empty() && !g.snap.onAc &&
                        (g.snap.Percent() < 0 || g.snap.Percent() >= LoadTest::kMinCharge); }

void SetTextIf(HWND h, const std::wstring& s)
{
    if (WndText(h) != s) { SetWindowTextW(h, s.c_str()); InvalidateRect(h, nullptr, FALSE); }
}

void PlaceButtons()
{
    Rects r = Layout();
    int bh = S(32), gap = S(8);
    bool many = g.snap.batteries.size() > 1;
    bool running = g.test.Running();
    SetTextIf(g.bStart, T(running ? S_B_STOP : S_B_START));
    SetTextIf(g.bMinutes, Fmt(T(S_MINUTES), g.minutes));
    if (many) SetTextIf(g.bBattery, Fmt(T(S_BATTERY_N), (int)g.battery + 1));

    int x = r.head.right, y = r.head.top + S(6);
    auto right = [&](HWND b, bool show, int top, int& pos) {
        ShowWindow(b, show ? SW_SHOWNA : SW_HIDE);
        if (!show) return;
        int w = ButtonWidth(b);
        MoveWindow(b, pos - w, top, w, bh, TRUE);
        pos -= w + gap;
    };
    right(g.bMenu, true, y, x);
    right(g.bReport, true, y, x);
    right(g.bBattery, many, y, x);

    int tx = r.bottom.left + S(10), ty = r.bottom.top + S(8);
    for (HWND b : { g.bHist, g.bTest }) {
        int w = ButtonWidth(b);
        MoveWindow(b, tx, ty, w, bh, TRUE);
        tx += w + S(4);
    }
    x = r.bottom.right - S(14);
    bool hasBat = !g.snap.batteries.empty();
    right(g.bStart, g.pageTest && hasBat, ty, x);
    right(g.bMinutes, g.pageTest && hasBat && !running, ty, x);
    EnableWindow(g.bReport, g.loaded && !running);
    EnableWindow(g.bStart, running || CanTest());
}

// ---------------------------------------------------------------- painting

void PaintHeader(HDC dc, const Rects& r)
{
    RECT lim;
    HWND first = IsWindowVisible(g.bBattery) ? g.bBattery : g.bReport;
    GetWindowRect(first, &lim);
    MapWindowPoints(nullptr, g.wnd, reinterpret_cast<POINT*>(&lim), 2);
    RECT t = r.head;
    t.right = lim.left - S(16);
    std::wstring title = g.device.Title();
    if (title.empty()) title = g.device.computer;
    DrawStr(dc, g.fTitle, g.pal.text, t, title, DT_SINGLELINE | DT_END_ELLIPSIS);
    t.top += S(27);
    std::wstring sub;
    if (GetDemo() != Demo::Off) sub = std::wstring(T(S_DEMO)) + L"  \x00B7  ";
    if (!g.device.serial.empty()) sub += std::wstring(T(S_R_SERIAL)) + L" " + g.device.serial + L"  \x00B7  ";
    sub += g.device.os;
    DrawStr(dc, g.fSmall, g.pal.dim, t, sub, DT_SINGLELINE | DT_END_ELLIPSIS);
}

void PaintVerdict(HDC dc, Graphics& gr, const Rects& r)
{
    const Palette& p = g.pal;
    const Battery* b = g.battery < g.snap.batteries.size() ? &g.snap.batteries[g.battery] : nullptr;
    double health = b ? b->Health() : -1;
    Verdict v;
    if (!g.loaded) v.title = T(S_LOADING);
    else v = MakeVerdict(g.snap, g.battery, g.hasResult ? &g.result : nullptr, g.crash);

    int d = S(146), th = S(14);
    int cx = (r.left.left + r.left.right) / 2, top = r.left.top + S(18);
    REAL x = (REAL)(cx - d / 2) + (REAL)th / 2, y = (REAL)top + (REAL)th / 2, w = (REAL)(d - th);
    Gdiplus::Pen track(GC(p.track), (REAL)th);
    gr.DrawEllipse(&track, x, y, w, w);
    if (health >= 0) {
        Gdiplus::Pen arc(GC(p.Of(v.level)), (REAL)th);
        arc.SetStartCap(Gdiplus::LineCapRound);
        arc.SetEndCap(Gdiplus::LineCapRound);
        REAL cap = (REAL)(th * 57.2958 / w);      // angle of one round end, must not hide the gap
        if (health >= 100) gr.DrawEllipse(&arc, x, y, w, w);
        else gr.DrawArc(&arc, x, y, w, w, -90 + cap, std::max((REAL)(3.6 * health) - 2 * cap, 0.1f));
    }
    gr.Flush(Gdiplus::FlushIntentionSync);
    RECT t{ cx - d / 2, top, cx + d / 2, top + d };
    std::wstring num = health >= 0 ? PercentText(ShownHealth(health)) : g.loaded ? L"?" : L"";
    RECT n = t;
    n.top += S(32);
    DrawStr(dc, g.fHuge, p.text, n, num, DT_CENTER | DT_SINGLELINE);
    // label inside the ring, wrapped if it is long
    RECT l{ t.left + S(28), t.top + S(82), t.right - S(28), t.bottom - S(16) };
    DrawStr(dc, g.fSmall, p.dim, l, T(S_HEALTH), DT_CENTER | DT_WORDBREAK);

    RECT q{ r.left.left + S(16), top + d + S(10), r.left.right - S(16), r.left.bottom - S(8) };
    q.top += DrawStr(dc, g.fVerdict, g.loaded ? p.Of(v.level) : p.dim, q, v.title, DT_CENTER | DT_WORDBREAK) + S(4);
    HFONT f = StrHeight(dc, g.fText, v.text, q.right - q.left) > q.bottom - q.top ? g.fSmall : g.fText;
    DrawStr(dc, f, p.text, q, v.text, DT_CENTER | DT_WORDBREAK);
}

void PaintFacts(HDC dc, const Rects& r)
{
    if (g.battery >= g.snap.batteries.size()) return;
    std::vector<Fact> f = Facts(g.snap.batteries[g.battery]);
    int x0 = r.right.left + S(20), y0 = r.right.top + S(16);
    int cw = (r.right.right - r.right.left - S(32)) / 3, ch = (r.right.bottom - y0 - S(6)) / 5;
    for (size_t i = 0; i < f.size(); ++i) {
        int x = x0 + (int)(i % 3) * cw, y = y0 + (int)(i / 3) * ch;
        RECT t{ x, y, x + cw - S(12), y + ch };
        t.top += DrawStr(dc, g.fSmall, g.pal.dim, t, f[i].label, DT_SINGLELINE | DT_END_ELLIPSIS) + S(1);
        DrawStr(dc, f[i].known ? g.fBold : g.fText, f[i].known ? g.pal.text : g.pal.dim, t, f[i].value, DT_SINGLELINE | DT_END_ELLIPSIS);
    }
}

RECT HistoryPlot(const RECT& body) { return { body.left + S(48), body.top + S(26), body.right - S(6), body.bottom - S(20) }; }

void PaintHistory(HDC dc, Graphics& gr, const RECT& body)
{
    const Palette& p = g.pal;
    const auto& h = g.history;
    if (!g.historyLoaded || h.size() < 2) {
        DrawStr(dc, g.fText, p.dim, body, T(g.historyLoaded ? S_H_NONE : S_H_LOADING), DT_WORDBREAK);
        return;
    }
    RECT c = HistoryPlot(body);
    int d0 = h.front().day, d1 = std::max(h.back().day, d0 + 1);
    int top = 0;
    for (const HistoryPoint& x : h) top = std::max({ top, x.full, x.design });
    double step = 5000;
    while (top / step > 4) step *= 2;
    double maxV = std::ceil(top / step) * step;
    auto X = [&](int day) { return (REAL)(c.left + (double)(c.right - c.left) * (day - d0) / (d1 - d0)); };
    auto Y = [&](double v) { return (REAL)(c.bottom - (c.bottom - c.top) * v / maxV); };

    Gdiplus::Pen grid(GC(p.track), 1);
    for (double v = 0; v <= maxV + 1; v += step) {
        int y = (int)Y(v);
        gr.DrawLine(&grid, (REAL)c.left, (REAL)y, (REAL)c.right, (REAL)y);
        RECT t{ body.left, y - S(9), c.left - S(8), y + S(9) };
        DrawStr(dc, g.fSmall, p.dim, t, Num(v / 1000, 0) + L" Wh", DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }
    std::vector<Gdiplus::PointF> line, design;
    for (const HistoryPoint& x : h) {
        line.push_back({ X(x.day), Y(x.full) });
        if (x.design > 0) design.push_back({ X(x.day), Y(x.design) });
    }
    std::vector<Gdiplus::PointF> area = line;
    area.push_back({ line.back().X, (REAL)c.bottom });
    area.push_back({ line.front().X, (REAL)c.bottom });
    Gdiplus::SolidBrush fill(GC(p.accent, 36));
    gr.FillPolygon(&fill, area.data(), (INT)area.size());
    Gdiplus::Pen dash(GC(p.dim), (REAL)S(15) / 10);
    REAL pattern[2] = { 4, 3 };
    dash.SetDashPattern(pattern, 2);
    if (design.size() > 1) gr.DrawLines(&dash, design.data(), (INT)design.size());
    Gdiplus::Pen pen(GC(p.accent), (REAL)S(25) / 10);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    gr.DrawLines(&pen, line.data(), (INT)line.size());

    // legend with the values at the mouse position, otherwise the latest ones
    const HistoryPoint* sel = &h.back();
    bool hover = g.hoverX >= c.left && g.hoverX <= c.right;
    if (hover)
        for (const HistoryPoint& x : h)
            if (std::fabs(X(x.day) - (REAL)g.hoverX) < std::fabs(X(sel->day) - (REAL)g.hoverX)) sel = &x;
    if (hover) {
        Gdiplus::Pen cur(GC(p.dim), 1);
        gr.DrawLine(&cur, X(sel->day), (REAL)c.top, X(sel->day), (REAL)c.bottom);
        Gdiplus::SolidBrush dot(GC(p.accent));
        REAL q = (REAL)S(4);
        gr.FillEllipse(&dot, X(sel->day) - q, Y(sel->full) - q, 2 * q, 2 * q);
    }
    int y = body.top + S(9), x = body.left;
    gr.DrawLine(&pen, (REAL)x, (REAL)y, (REAL)(x + S(18)), (REAL)y);
    std::wstring s = std::wstring(T(S_R_FULL)) + L" " + CapacityText(sel->full, false);
    RECT t{ x + S(24), body.top, body.right, body.top + S(18) };
    DrawStr(dc, g.fSmall, p.text, t, s, DT_SINGLELINE | DT_VCENTER);
    x = t.left + StrWidth(dc, g.fSmall, s) + S(20);
    if (sel->design > 0) {
        gr.DrawLine(&dash, (REAL)x, (REAL)y, (REAL)(x + S(18)), (REAL)y);
        s = std::wstring(T(S_R_DESIGN)) + L" " + CapacityText(sel->design, false);
        t.left = x + S(24);
        DrawStr(dc, g.fSmall, p.text, t, s, DT_SINGLELINE | DT_VCENTER);
        x = t.left + StrWidth(dc, g.fSmall, s) + S(20);
    }
    t.left = x;
    s = hover ? DateText(sel->day) : Fmt(T(S_H_SINCE), DateText(d0).c_str());
    if (!hover && g.snap.batteries.size() > 1) s += std::wstring(L" (") + T(S_H_ALL) + L")";
    DrawStr(dc, g.fSmall, p.dim, t, s, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_END_ELLIPSIS);

    RECT ax{ c.left, c.bottom + S(3), c.right, body.bottom + S(4) };
    DrawStr(dc, g.fSmall, p.dim, ax, DateText(d0), DT_SINGLELINE);
    DrawStr(dc, g.fSmall, p.dim, ax, DateText((d0 + d1) / 2), DT_SINGLELINE | DT_CENTER);
    DrawStr(dc, g.fSmall, p.dim, ax, DateText(h.back().day), DT_SINGLELINE | DT_RIGHT);
}

// one small chart of the load test; get returns < 0 for "no value"
void PaintSeries(HDC dc, Graphics& gr, RECT r, StrId title, const wchar_t* unit, int decimals,
                 double (*get)(const TestSample&), double minRange)
{
    const Palette& p = g.pal;
    const auto& s = g.test.Samples();
    double lo = 1e9, hi = -1e9, last = -1;
    for (const TestSample& x : s) {
        double v = get(x);
        if (v < 0) continue;
        lo = std::min(lo, v);
        hi = std::max(hi, v);
        last = v;
    }
    RECT t = r;
    t.top += DrawStr(dc, g.fSmall, p.dim, t, T(title), DT_SINGLELINE | DT_END_ELLIPSIS);
    bool pct = !unit;       // charge level
    auto text = [&](double v) { return pct ? PercentText(v, decimals) : Num(v, decimals) + unit; };
    std::wstring now = last >= 0 ? text(last) : std::wstring(T(S_NA));
    t.top += DrawStr(dc, last >= 0 ? g.fBold : g.fText, last >= 0 ? p.text : p.dim, t, now, DT_SINGLELINE | DT_END_ELLIPSIS) + S(4);
    if (last < 0) return;
    if (hi - lo < minRange) { double m = (hi + lo) / 2; lo = std::max(0.0, m - minRange / 2); hi = lo + minRange; }
    if (pct && hi > 100) { lo -= hi - 100; hi = 100; }
    RECT c{ r.left, t.top, r.right, r.bottom - S(18) };
    if (c.bottom - c.top < S(16)) return;
    double total = g.test.TotalSeconds();
    auto X = [&](double v) { return (REAL)(c.left + (c.right - c.left) * std::min(1.0, v / total)); };
    auto Y = [&](double v) { return (REAL)(c.bottom - S(3) - (c.bottom - c.top - S(6)) * (v - lo) / (hi - lo)); };

    // the time under load is shaded
    Gdiplus::SolidBrush zone(GC(p.track, p.dark ? 110 : 130));
    gr.FillRectangle(&zone, X(LoadTest::kIdleSeconds), (REAL)c.top, (REAL)c.right - X(LoadTest::kIdleSeconds), (REAL)(c.bottom - c.top));
    Gdiplus::Pen axis(GC(p.track), 1);
    gr.DrawLine(&axis, (REAL)c.left, (REAL)c.bottom, (REAL)c.right, (REAL)c.bottom);
    std::vector<Gdiplus::PointF> pt;
    for (const TestSample& x : s)
        if (get(x) >= 0) pt.push_back({ X(x.t), Y(get(x)) });
    Gdiplus::Pen pen(GC(p.accent), (REAL)S(2));
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    if (pt.size() > 1) gr.DrawLines(&pen, pt.data(), (INT)pt.size());
    RECT b{ r.left, c.bottom + S(1), r.right, r.bottom + S(2) };
    DrawStr(dc, g.fSmall, p.dim, b, Num(lo, decimals) + L" \x2013 " + text(hi), DT_SINGLELINE | DT_END_ELLIPSIS);
}

void PaintTest(HDC dc, Graphics& gr, const RECT& body)
{
    const Palette& p = g.pal;
    if (g.loaded && g.snap.batteries.empty()) {
        DrawStr(dc, g.fText, p.dim, body, T(S_V_NOBAT), DT_WORDBREAK);
        return;
    }
    if (!g.test.Running() && !g.hasResult) {
        RECT t = body;
        t.right = std::min<LONG>(t.right, t.left + S(760));
        if (g.crash >= 0) t.top += DrawStr(dc, g.fText, p.bad, t, Fmt(T(S_T_CRASH), g.crash), DT_WORDBREAK) + S(8);
        t.top += DrawStr(dc, g.fText, p.text, t, T(S_T_INTRO), DT_WORDBREAK) + S(8);
        t.top += DrawStr(dc, g.fText, p.text, t, T(S_T_SAVEWORK), DT_WORDBREAK) + S(12);
        std::wstring why;
        double pc = g.snap.Percent();
        if (pc >= 0 && pc < LoadTest::kMinCharge) why = Fmt(T(S_T_LOWCHARGE), LoadTest::kMinCharge);
        else if (g.snap.onAc) why = T(S_T_UNPLUG);
        if (!why.empty()) DrawStr(dc, g.fBold, p.accent, t, why, DT_WORDBREAK);
        return;
    }

    RECT l = body;
    l.right = body.left + (body.right - body.left) * 44 / 100;
    if (g.test.Running()) {
        l.top += DrawStr(dc, g.fVerdict, p.text, l, T(g.test.WantLoad() ? S_T_LOAD : S_T_IDLE), DT_WORDBREAK) + S(2);
        int left = g.test.SecondsLeft();
        l.top += DrawStr(dc, g.fText, p.dim, l, Fmt(T(S_T_LEFT), left / 60, left % 60), DT_SINGLELINE) + S(12);
        RECT bar{ l.left, l.top, l.right - S(24), l.top + S(8) };
        FillRound(gr, bar, S(4), p.track, p.track);
        int w = (int)((bar.right - bar.left) * std::min(1.0, g.test.Elapsed() / g.test.TotalSeconds()));
        if (w >= S(8)) { bar.right = bar.left + w; FillRound(gr, bar, S(4), p.accent, p.accent); }
        l.top += S(22);
        l.right -= S(24);
        DrawStr(dc, g.fSmall, p.dim, l, T(S_T_SAVEWORK), DT_WORDBREAK);
    } else {
        l.right -= S(24);
        l.top += DrawStr(dc, g.fVerdict, p.Of(g.result.level), l, TestTitle(g.result), DT_WORDBREAK) + S(2);
        std::wstring x = TestText(g.result);
        if (!x.empty()) l.top += DrawStr(dc, g.fSmall, p.text, l, x, DT_WORDBREAK) + S(4);
        l.top += S(2);
        int lh = StrHeight(dc, g.fSmall, L"X", 1000) + S(2);
        for (const Fact& f : TestFacts(g.result)) {
            if (l.top + lh > body.bottom + S(4)) break;
            RECT v = l;
            int vw = StrWidth(dc, g.fSmall, f.value);
            DrawStr(dc, g.fSmall, p.text, v, f.value, DT_SINGLELINE | DT_RIGHT);
            v.right -= vw + S(8);
            DrawStr(dc, g.fSmall, p.dim, v, f.label, DT_SINGLELINE | DT_END_ELLIPSIS);
            l.top += lh;
        }
    }
    int x0 = body.left + (body.right - body.left) * 44 / 100, gap = S(18);
    int w = (body.right - x0 - 2 * gap) / 3;
    RECT c{ x0, body.top, x0 + w, body.bottom };
    PaintSeries(dc, gr, c, S_R_VOLTAGE, L" V", 2, [](const TestSample& s) { return s.volts; }, 0.4);
    OffsetRect(&c, w + gap, 0);
    PaintSeries(dc, gr, c, S_R_POWER, L" W", 1, [](const TestSample& s) { return s.watts; }, 5);
    OffsetRect(&c, w + gap, 0);
    PaintSeries(dc, gr, c, S_R_LEVEL, nullptr, 0, [](const TestSample& s) { return s.percent; }, 4);
}

void OnPaint()
{
    PAINTSTRUCT ps;
    HDC wdc = BeginPaint(g.wnd, &ps);
    RECT c;
    GetClientRect(g.wnd, &c);
    HDC dc = CreateCompatibleDC(wdc);
    HBITMAP bmp = CreateCompatibleBitmap(wdc, std::max<LONG>(1, c.right), std::max<LONG>(1, c.bottom));
    HGDIOBJ old = SelectObject(dc, bmp);
    HBRUSH bg = CreateSolidBrush(g.pal.back);
    FillRect(dc, &c, bg);
    DeleteObject(bg);
    {
        Rects r = Layout();
        Graphics gr(dc);
        gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        for (const RECT& k : { r.left, r.right, r.bottom }) FillRound(gr, k, S(10), g.pal.card, g.pal.border);
        gr.Flush(Gdiplus::FlushIntentionSync);
        PaintHeader(dc, r);
        PaintVerdict(dc, gr, r);
        PaintFacts(dc, r);
        if (g.pageTest) PaintTest(dc, gr, r.body);
        else if (g.loaded && !g.snap.batteries.empty()) PaintHistory(dc, gr, r.body);
    }
    BitBlt(wdc, 0, 0, c.right, c.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old);
    DeleteObject(bmp);
    DeleteDC(dc);
    EndPaint(g.wnd, &ps);
}

void Refresh() { PlaceButtons(); InvalidateRect(g.wnd, nullptr, FALSE); }

// ---------------------------------------------------------------- background threads

DWORD WINAPI PollThread(void*)
{
    for (;;) {
        Snapshot* s = new Snapshot(ReadSnapshot());
        if (!PostMessageW(g.wnd, WM_APP_SNAPSHOT, 0, (LPARAM)s)) delete s;
        if (WaitForSingleObject(g.stop, (DWORD)InterlockedCompareExchange(&g.interval, 0, 0)) != WAIT_TIMEOUT) return 0;
    }
}

DWORD WINAPI HistoryThread(void*)
{
    auto* h = new std::vector<HistoryPoint>(ReadHistory());
    if (!PostMessageW(g.wnd, WM_APP_HISTORY, 0, (LPARAM)h)) delete h;
    return 0;
}

// ---------------------------------------------------------------- load test

// The marker stays in the settings file if the notebook switches off during the test.
void SetMarker(double percent)
{
    if (GetDemo() != Demo::Off) return;
    IniSet(L"LoadTestRunning", percent < 0 ? std::wstring() : ComputerName() + Fmt(L"|%d", (int)percent));
    IniFlush();
}

void CheckMarker()
{
    if (GetDemo() != Demo::Off) return;
    std::wstring m = IniGet(L"LoadTestRunning", L"");
    size_t p = m.rfind(L'|');
    if (p == std::wstring::npos || !EqualsNoCase(m.substr(0, p), ComputerName())) return;   // from another notebook (USB stick)
    g.crash = std::max(0, std::min(100, _wtoi(m.c_str() + p + 1)));
    g.pageTest = true;
    SetMarker(-1);
}

void EndTest(TestEnd why)
{
    g.test.Stop(why);       // no effect if the test ended by itself
    g.load.Set(false);
    SetDemoLoad(false);
    SetThreadExecutionState(ES_CONTINUOUS);
    InterlockedExchange(&g.interval, 2000);
    SetMarker(-1);
    g.result = g.test.Evaluate();
    g.hasResult = true;
}

void StartTest()
{
    if (!CanTest() || g.test.Running()) return;
    g.hasResult = false;
    g.crash = -1;
    InterlockedExchange(&g.interval, 1000);
    SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED);
    g.test.Start(g.snap, g.minutes);
    SetMarker(std::max(0.0, g.snap.Percent()));
    g.markerTime = g.snap.t;
}

void OnSnapshot(Snapshot* p)
{
    std::unique_ptr<Snapshot> s(p);
    g.snap = std::move(*s);
    g.loaded = true;
    if (g.battery >= g.snap.batteries.size()) g.battery = 0;
    if (g.test.Running()) {
        if (g.test.OnSnapshot(g.snap)) {
            g.load.Set(g.test.WantLoad());
            SetDemoLoad(g.test.WantLoad());
            if (g.snap.t - g.markerTime >= 10) {
                g.markerTime = g.snap.t;
                SetMarker(std::max(0.0, g.snap.Percent()));
            }
        } else {
            EndTest(g.test.End());
            MessageBeep(MB_ICONINFORMATION);
            FLASHWINFO f{ sizeof(f), g.wnd, FLASHW_TRAY | FLASHW_TIMERNOFG, 3, 0 };
            FlashWindowEx(&f);
        }
    }
    Refresh();
}

// ---------------------------------------------------------------- dialogs

HWND DlgChild(HWND d, const wchar_t* cls, const std::wstring& text, DWORD style, int id, int x, int y, int w, int h, HFONT font)
{
    HWND c = CreateWindowExW(0, cls, text.c_str(), WS_CHILD | WS_VISIBLE | style, x, y, w, h, d, (HMENU)(INT_PTR)id, g.inst, nullptr);
    SendMessageW(c, WM_SETFONT, (WPARAM)(font ? font : g.fText), FALSE);
    if (lstrcmpiW(cls, L"SysLink") == 0) SetWindowTextW(c, text.c_str());   // lay the text out again with the new font
    return c;
}

void FitDialog(HWND d, int cw, int ch)
{
    RECT r{ 0, 0, cw, ch }, pr;
    AdjustWindowRectEx(&r, (DWORD)GetWindowLongW(d, GWL_STYLE), FALSE, (DWORD)GetWindowLongW(d, GWL_EXSTYLE));
    int w = r.right - r.left, h = r.bottom - r.top;
    GetWindowRect(g.wnd, &pr);
    SetWindowPos(d, nullptr, pr.left + (pr.right - pr.left - w) / 2, pr.top + (pr.bottom - pr.top - h) / 3, w, h, SWP_NOZORDER);
    ApplyTitleBar(d, g.pal.dark);
}

// colours and buttons in the style of the main window
bool DialogTheme(UINT m, WPARAM w, LPARAM l, INT_PTR& result)
{
    switch (m) {
    case WM_CTLCOLORDLG:
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
        SetTextColor((HDC)w, g.pal.text);
        SetBkColor((HDC)w, g.pal.card);
        result = (INT_PTR)g.cardBrush;
        return true;
    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)w, g.pal.text);
        SetBkColor((HDC)w, g.pal.back);
        result = (INT_PTR)g.editBrush;
        return true;
    case WM_DRAWITEM:
        DrawButton(reinterpret_cast<const DRAWITEMSTRUCT*>(l));
        result = TRUE;
        return true;
    }
    return false;
}

INT_PTR RunDialog(DLGPROC proc, LPARAM param)
{
    // empty in-memory template; the controls are created and sized in WM_INITDIALOG
    struct alignas(4) { DLGTEMPLATE t; WORD menu, cls, title; } tpl{};
    tpl.t.style = DS_MODALFRAME | WS_POPUP | WS_CAPTION | WS_SYSMENU;
    tpl.t.cx = 200;
    tpl.t.cy = 100;
    return DialogBoxIndirectParamW(g.inst, &tpl.t, g.wnd, proc, param);
}

INT_PTR CALLBACK AboutProc(HWND d, UINT m, WPARAM w, LPARAM l)
{
    INT_PTR res = 0;
    if (DialogTheme(m, w, l, res)) return res;
    switch (m) {
    case WM_INITDIALOG: {
        SetWindowTextW(d, T(S_A_TITLE));
        HDC dc = GetDC(d);
        const std::wstring title = std::wstring(L"FixSomeBits BatteryCheck ") + FSBB_VERSION_W;
        struct Row { const wchar_t* label; std::wstring url, text; } rows[3] = {
            { T(S_A_PROJECT), kProjectUrl, kProjectUrl },
            { T(S_A_WEBSITE), kWebsiteUrl, L"www.fixsomebits.net" },
            { T(S_A_CONTACT), std::wstring(L"mailto:") + kMailAddr, kMailAddr },
        };
        int mg = S(18), icon = GetSystemMetrics(SM_CXICON), x0 = mg + icon + S(16);
        int lh = StrHeight(dc, g.fText, L"X", 1000), labelW = 0, linkW = 0;
        for (const Row& r : rows) {
            labelW = std::max(labelW, StrWidth(dc, g.fText, r.label));
            linkW = std::max(linkW, StrWidth(dc, g.fText, r.text));
        }
        int colW = std::max({ S(410), StrWidth(dc, g.fVerdict, title), labelW + S(14) + linkW + S(4) });
        DlgChild(d, L"STATIC", L"", SS_ICON, IDC_AB_ICON, mg, mg, icon, icon, nullptr);
        SendDlgItemMessageW(d, IDC_AB_ICON, STM_SETICON, (WPARAM)g.iconBig, 0);
        int y = mg;
        auto line = [&](const std::wstring& s, HFONT f, int after) {
            int h = StrHeight(dc, f, s, colW);
            DlgChild(d, L"STATIC", s, SS_NOPREFIX, -1, x0, y, colW, h, f);
            y += h + S(after);
        };
        line(title, g.fVerdict, 2);
        line(T(S_A_DESC), g.fText, 12);
        line(L"Copyright (c) 2026 Markus Debus", g.fText, 12);
        for (int i = 0; i < 3; ++i) {
            DlgChild(d, L"STATIC", rows[i].label, SS_NOPREFIX, -1, x0, y, labelW + S(4), lh + S(2), nullptr);
            HWND k = DlgChild(d, L"SysLink", L"<a href=\"" + rows[i].url + L"\">" + rows[i].text + L"</a>", WS_TABSTOP,
                              IDC_AB_LINK1 + i, x0 + labelW + S(14), y, colW - labelW - S(14), lh + S(2), nullptr);
            LITEM it{};     // readable link colour on the dark background
            it.mask = LIF_ITEMINDEX | LIF_STATE;
            it.state = it.stateMask = LIS_DEFAULTCOLORS;
            if (g.pal.dark) SendMessageW(k, LM_SETITEM, 0, (LPARAM)&it);
            y += lh + S(6);
        }
        y += S(8);
        line(T(S_A_LICENSE), g.fText, 18);
        ReleaseDC(d, dc);
        int bw = S(96), bh = S(32), cw = x0 + colW + mg;
        HWND ok = MakeButton(d, L"OK", IDOK);
        MoveWindow(ok, cw - mg - bw, y, bw, bh, FALSE);
        FitDialog(d, cw, y + bh + mg);
        SetFocus(ok);
        return FALSE;
    }
    case WM_NOTIFY: {
        const NMHDR* n = reinterpret_cast<const NMHDR*>(l);
        if ((n->code == NM_CLICK || n->code == NM_RETURN) && n->idFrom >= IDC_AB_LINK1 && n->idFrom <= IDC_AB_LINK3) {
            ShellExecuteW(d, L"open", reinterpret_cast<const NMLINK*>(l)->item.szUrl, nullptr, nullptr, SW_SHOWNORMAL);
            return TRUE;
        }
        break;
    }
    case WM_COMMAND:
        if (LOWORD(w) == IDOK || LOWORD(w) == IDCANCEL) { EndDialog(d, LOWORD(w)); return TRUE; }
        break;
    }
    return FALSE;
}

INT_PTR CALLBACK ReportProc(HWND d, UINT m, WPARAM w, LPARAM l)
{
    INT_PTR res = 0;
    if (DialogTheme(m, w, l, res)) return res;
    switch (m) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(d, DWLP_USER, l);
        const ReportData* r = reinterpret_cast<const ReportData*>(l);
        SetWindowTextW(d, T(S_D_TITLE));
        HDC dc = GetDC(d);
        int mg = S(18), labelW = 0, editW = S(330), eh = StrHeight(dc, g.fText, L"X", 1000) + S(8);
        for (StrId s : { S_D_CUSTOMER, S_D_CHECKEDBY, S_D_NOTE }) labelW = std::max(labelW, StrWidth(dc, g.fText, T(s)));
        ReleaseDC(d, dc);
        int x1 = mg + labelW + S(14), y = mg;
        struct { StrId label; int id; const std::wstring* text; int h; DWORD style; } f[3] = {
            { S_D_CUSTOMER, IDC_D_CUSTOMER, &r->customer, eh, ES_AUTOHSCROLL },
            { S_D_CHECKEDBY, IDC_D_CHECKED, &r->checkedBy, eh, ES_AUTOHSCROLL },
            { S_D_NOTE, IDC_D_NOTE, &r->note, eh * 3, ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN },
        };
        for (auto& e : f) {
            DlgChild(d, L"STATIC", T(e.label), SS_NOPREFIX, -1, mg, y + S(4), labelW + S(4), eh, nullptr);
            HWND c = DlgChild(d, L"EDIT", *e.text, WS_TABSTOP | WS_BORDER | e.style, e.id, x1, y, editW, e.h, nullptr);
            SendMessageW(c, EM_LIMITTEXT, 1000, 0);
            y += e.h + S(10);
        }
        y += S(8);
        int cw = x1 + editW + mg, bh = S(32);
        HWND ok = MakeButton(d, T(S_B_REPORT), IDOK), cancel = MakeButton(d, T(S_B_CANCEL), IDCANCEL);
        int wo = ButtonWidth(ok), wc = ButtonWidth(cancel);
        MoveWindow(cancel, cw - mg - wc, y, wc, bh, FALSE);
        MoveWindow(ok, cw - mg - wc - S(8) - wo, y, wo, bh, FALSE);
        FitDialog(d, cw, y + bh + mg);
        SetFocus(GetDlgItem(d, IDC_D_CUSTOMER));
        return FALSE;
    }
    case WM_COMMAND:
        if (LOWORD(w) == IDOK) {
            ReportData* r = reinterpret_cast<ReportData*>(GetWindowLongPtrW(d, DWLP_USER));
            r->customer = Trim(WndText(GetDlgItem(d, IDC_D_CUSTOMER)));
            r->checkedBy = Trim(WndText(GetDlgItem(d, IDC_D_CHECKED)));
            r->note = Trim(WndText(GetDlgItem(d, IDC_D_NOTE)));
        }
        if (LOWORD(w) == IDOK || LOWORD(w) == IDCANCEL) { EndDialog(d, LOWORD(w)); return TRUE; }
        break;
    }
    return FALSE;
}

ReportData MakeReportData()
{
    ReportData d;
    d.device = g.device;
    d.snap = g.snap;
    d.history = g.history;
    d.hasTest = g.hasResult;
    d.test = g.result;
    d.crashPercent = g.crash;
    return d;
}

void OnReport()
{
    if (!g.loaded || g.test.Running()) return;
    ReportData d = MakeReportData();
    d.checkedBy = IniGet(L"CheckedBy", L"");
    if (RunDialog(ReportProc, (LPARAM)&d) != IDOK) return;
    IniSet(L"CheckedBy", d.checkedBy);

    std::wstring name = std::wstring(T(S_P_TITLE)) + L"_" + (d.customer.empty() ? d.device.computer : d.customer) + L"_" + TimeStampForFile();
    for (wchar_t& c : name) if (c == L' ') c = L'-';
    wchar_t path[MAX_PATH * 2];
    lstrcpynW(path, (SanitizeFileName(name).substr(0, 120) + L".html").c_str(), ARRAYSIZE(path));
    std::wstring filter = std::wstring(T(S_D_FILTER)) + L" (*.html)" + L'\0' + L"*.html" + L'\0';
    OPENFILENAMEW of{};
    of.lStructSize = sizeof(of);
    of.hwndOwner = g.wnd;
    of.lpstrFilter = filter.c_str();
    of.lpstrFile = path;
    of.nMaxFile = ARRAYSIZE(path);
    of.lpstrDefExt = L"html";
    of.lpstrTitle = T(S_D_TITLE);
    of.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&of)) return;
    DWORD err = 0;
    if (!WriteFileBytes(path, ToUtf8(ToCrLf(HtmlReport(d))), &err)) {
        MessageBoxW(g.wnd, Fmt(T(S_E_SAVE), Win32ErrorText(err).c_str()).c_str(), L"BatteryCheck", MB_OK | MB_ICONERROR);
        return;
    }
    ShellExecuteW(g.wnd, L"open", path, nullptr, nullptr, SW_SHOWNORMAL);
}

// ---------------------------------------------------------------- menus

void Popup(HMENU m, HWND button)
{
    RECT r;
    GetWindowRect(button, &r);
    TPMPARAMS tp{ sizeof(tp), r };
    TrackPopupMenuEx(m, TPM_RIGHTALIGN | TPM_TOPALIGN | TPM_VERTICAL | TPM_RIGHTBUTTON, r.right, r.bottom + S(2), g.wnd, &tp);
    DestroyMenu(m);
}

void Check(HMENU m, UINT id) { CheckMenuRadioItem(m, id, id, id, MF_BYCOMMAND); }

void ShowMainMenu()
{
    HMENU m = CreatePopupMenu(), lang = CreatePopupMenu(), theme = CreatePopupMenu();
    // a language is only marked if it was chosen by hand
    std::wstring setting = IniGet(L"Language", L"auto");
    int n = 0;
    const LangInfo* langs = LangList(&n);
    AppendMenuW(lang, MF_STRING, IDM_LANG_AUTO, T(S_M_LANG_AUTO));
    AppendMenuW(lang, MF_SEPARATOR, 0, nullptr);
    bool manual = false;
    for (int i = 0; i < n; ++i) {
        AppendMenuW(lang, MF_STRING, IDM_LANG_FIRST + i, langs[i].name);
        if (setting == langs[i].code) { Check(lang, IDM_LANG_FIRST + i); manual = true; }
    }
    if (!manual) Check(lang, IDM_LANG_AUTO);
    AppendMenuW(theme, MF_STRING, IDM_THEME_AUTO, T(S_M_THEME_AUTO));
    AppendMenuW(theme, MF_STRING, IDM_THEME_LIGHT, T(S_M_LIGHT));
    AppendMenuW(theme, MF_STRING, IDM_THEME_DARK, T(S_M_DARK));
    Check(theme, IDM_THEME_AUTO + (UINT)g.mode);

    UINT ready = g.loaded && !g.test.Running() ? MF_ENABLED : MF_GRAYED;
    AppendMenuW(m, MF_STRING | ready, IDM_REPORT, (std::wstring(T(S_M_REPORT)) + L"\tCtrl+S").c_str());
    AppendMenuW(m, MF_STRING | (g.loaded ? MF_ENABLED : MF_GRAYED), IDM_COPY, (std::wstring(T(S_M_COPY)) + L"\tCtrl+C").c_str());
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_POPUP, (UINT_PTR)lang, T(S_M_LANG));
    AppendMenuW(m, MF_POPUP, (UINT_PTR)theme, T(S_M_THEME));
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, IDM_CMDLINE, T(S_M_CMDLINE));
    AppendMenuW(m, MF_STRING, IDM_PROJECT, T(S_M_PROJECT));
    AppendMenuW(m, MF_STRING, IDM_ABOUT, (std::wstring(T(S_M_ABOUT)) + L"\tF1").c_str());
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, IDM_EXIT, T(S_M_EXIT));
    Popup(m, g.bMenu);
}

void SetButtonTexts()
{
    SetWindowTextW(g.bMenu, T(S_MENU));
    SetWindowTextW(g.bReport, T(S_B_REPORT));
    SetWindowTextW(g.bHist, T(S_TAB_HISTORY));
    SetWindowTextW(g.bTest, T(S_TAB_TEST));
}

void SetLanguage(const std::wstring& code)
{
    IniSet(L"Language", code);
    LangInit(code);
    SetButtonTexts();
    Refresh();
}

void SetPage(bool test)
{
    g.pageTest = test;
    InvalidateRect(g.bHist, nullptr, FALSE);
    InvalidateRect(g.bTest, nullptr, FALSE);
    Refresh();
}

void OnCommand(int id)
{
    if (id >= IDM_LANG_FIRST && id <= IDM_LANG_LAST) {
        int n = 0;
        const LangInfo* langs = LangList(&n);
        if (id - IDM_LANG_FIRST < n) SetLanguage(langs[id - IDM_LANG_FIRST].code);
        return;
    }
    if (id >= IDM_BAT_FIRST && id <= IDM_BAT_LAST) { g.battery = (size_t)(id - IDM_BAT_FIRST); Refresh(); return; }
    if (id >= IDM_MIN_FIRST && id < IDM_MIN_FIRST + (int)ARRAYSIZE(kMinutes)) {
        g.minutes = kMinutes[id - IDM_MIN_FIRST];
        IniSetInt(L"TestMinutes", g.minutes);
        Refresh();
        return;
    }
    switch (id) {
    case IDOK:      // Enter key on a button
        if (GetParent(GetFocus()) == g.wnd) SendMessageW(GetFocus(), BM_CLICK, 0, 0);
        break;
    case IDC_MENU: ShowMainMenu(); break;
    case IDC_REPORT:
    case IDM_REPORT: OnReport(); break;
    case IDC_BATTERY: {
        HMENU m = CreatePopupMenu();
        for (size_t i = 0; i < g.snap.batteries.size() && i <= IDM_BAT_LAST - IDM_BAT_FIRST; ++i) {
            std::wstring s = Fmt(T(S_BATTERY_N), (int)i + 1);
            if (!g.snap.batteries[i].name.empty()) s += L"  \x2013  " + g.snap.batteries[i].name;
            AppendMenuW(m, MF_STRING, IDM_BAT_FIRST + i, s.c_str());
        }
        Check(m, IDM_BAT_FIRST + (UINT)g.battery);
        Popup(m, g.bBattery);
        break;
    }
    case IDC_MINUTES: {
        HMENU m = CreatePopupMenu();
        for (int i = 0; i < (int)ARRAYSIZE(kMinutes); ++i) {
            AppendMenuW(m, MF_STRING, IDM_MIN_FIRST + i, Fmt(T(S_MINUTES), kMinutes[i]).c_str());
            if (kMinutes[i] == g.minutes) Check(m, IDM_MIN_FIRST + i);
        }
        Popup(m, g.bMinutes);
        break;
    }
    case IDC_TAB_HIST: SetPage(false); break;
    case IDC_TAB_TEST: SetPage(true); break;
    case IDC_TEST:
        if (g.test.Running()) EndTest(TestEnd::User);
        else StartTest();
        Refresh();
        break;
    case IDM_COPY: if (g.loaded) CopyToClipboard(g.wnd, ToCrLf(TextReport(MakeReportData()))); break;
    case IDM_THEME_AUTO:
    case IDM_THEME_LIGHT:
    case IDM_THEME_DARK:
        g.mode = (ThemeMode)(id - IDM_THEME_AUTO);
        IniSet(L"Theme", g.mode == ThemeMode::Auto ? L"auto" : g.mode == ThemeMode::Light ? L"light" : L"dark");
        ApplyTheme();
        break;
    case IDM_LANG_AUTO: SetLanguage(L"auto"); break;
    case IDM_CMDLINE: MessageBoxW(g.wnd, T(S_C_TEXT), T(S_C_TITLE), MB_OK | MB_ICONINFORMATION); break;
    case IDM_PROJECT: ShellExecuteW(g.wnd, L"open", kProjectUrl, nullptr, nullptr, SW_SHOWNORMAL); break;
    case IDM_ABOUT: RunDialog(AboutProc, 0); break;
    case IDM_EXIT: PostMessageW(g.wnd, WM_CLOSE, 0, 0); break;
    }
}

// ---------------------------------------------------------------- window

SIZE MinSize(HWND h)
{
    RECT r{ 0, 0, S(900), S(635) };
    AdjustWindowRectEx(&r, (DWORD)GetWindowLongW(h, GWL_STYLE), FALSE, 0);
    return { r.right - r.left, r.bottom - r.top };
}

void OnHover(int x, int y)
{
    int hx = -1;
    if (!g.pageTest && g.history.size() >= 2 && !g.snap.batteries.empty()) {
        RECT c = HistoryPlot(Layout().body);
        POINT p{ x, y };
        InflateRect(&c, 1, S(6));
        if (PtInRect(&c, p)) hx = x;
    }
    if (hx == g.hoverX) return;
    g.hoverX = hx;
    RECT b = Layout().bottom;
    InvalidateRect(g.wnd, &b, FALSE);
    if (hx >= 0) {
        TRACKMOUSEEVENT t{ sizeof(t), TME_LEAVE, g.wnd, 0 };
        TrackMouseEvent(&t);
    }
}

LRESULT CALLBACK MainProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_CREATE:
        g.wnd = h;
        g.dpi = DpiOf(h);
        CreateFonts();
        g.bBattery = MakeButton(h, L"", IDC_BATTERY);
        g.bReport = MakeButton(h, L"", IDC_REPORT);
        g.bMenu = MakeButton(h, L"", IDC_MENU);
        g.bHist = MakeButton(h, L"", IDC_TAB_HIST);
        g.bTest = MakeButton(h, L"", IDC_TAB_TEST);
        g.bMinutes = MakeButton(h, L"", IDC_MINUTES);
        g.bStart = MakeButton(h, L"", IDC_TEST);
        SetButtonTexts();
        SendMessageW(h, WM_CHANGEUISTATE, MAKEWPARAM(UIS_INITIALIZE, 0), 0);   // focus frame only for the keyboard
        ApplyTheme();
        PlaceButtons();
        return 0;
    case WM_SIZE:
        if (w != SIZE_MINIMIZED) Refresh();
        return 0;
    case WM_GETMINMAXINFO:
        if (g.wnd) {
            SIZE z = MinSize(h);
            RECT wa{};
            SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
            MINMAXINFO* mm = reinterpret_cast<MINMAXINFO*>(l);
            mm->ptMinTrackSize.x = std::min<LONG>(z.cx, wa.right - wa.left);
            mm->ptMinTrackSize.y = std::min<LONG>(z.cy, wa.bottom - wa.top);
        }
        return 0;
    case WM_DPICHANGED: {
        g.dpi = HIWORD(w);
        CreateFonts();
        const RECT* r = reinterpret_cast<const RECT*>(l);
        SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        Refresh();
        return 0;
    }
    case WM_SETTINGCHANGE:
    case WM_THEMECHANGED:
    case WM_SYSCOLORCHANGE:
        if (g.wnd) ApplyTheme();
        break;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: OnPaint(); return 0;
    case WM_DRAWITEM: DrawButton(reinterpret_cast<const DRAWITEMSTRUCT*>(l)); return TRUE;
    case WM_COMMAND: OnCommand(LOWORD(w)); return 0;
    case WM_MOUSEMOVE: OnHover(GET_X_LPARAM(l), GET_Y_LPARAM(l)); return 0;
    case WM_MOUSELEAVE: OnHover(-1, -1); return 0;
    case WM_APP_SNAPSHOT: OnSnapshot(reinterpret_cast<Snapshot*>(l)); return 0;
    case WM_APP_HISTORY: {
        std::unique_ptr<std::vector<HistoryPoint>> p(reinterpret_cast<std::vector<HistoryPoint>*>(l));
        g.history = std::move(*p);
        g.historyLoaded = true;
        Refresh();
        return 0;
    }
    case WM_POWERBROADCAST:
        if (w == PBT_APMSUSPEND && g.test.Running()) { EndTest(TestEnd::User); Refresh(); }
        return TRUE;
    case WM_ENDSESSION:
        if (w && g.test.Running()) EndTest(TestEnd::User);
        return 0;
    case WM_DESTROY:
        if (g.test.Running()) EndTest(TestEnd::User);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

} // namespace

int RunGui(HINSTANCE inst, int nShow)
{
    g.inst = inst;
    INITCOMMONCONTROLSEX ic{ sizeof(ic), ICC_STANDARD_CLASSES | ICC_LINK_CLASS };
    InitCommonControlsEx(&ic);
    Gdiplus::GdiplusStartupInput gi;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &gi, nullptr) != Gdiplus::Ok) return 4;

    g.iconBig = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0);
    g.iconSmall = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    std::wstring theme = ToLower(IniGet(L"Theme", L"auto"));
    g.mode = theme == L"dark" ? ThemeMode::Dark : theme == L"light" ? ThemeMode::Light : ThemeMode::Auto;
    int min = IniGetInt(L"TestMinutes", 5);
    for (int v : kMinutes) if (v == min) g.minutes = v;
    g.device = ReadDeviceInfo();
    CheckMarker();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = MainProc;
    wc.hInstance = inst;
    wc.hIcon = g.iconBig;
    wc.hIconSm = g.iconSmall;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);
    HWND w = CreateWindowExW(0, kClass, L"FixSomeBits BatteryCheck", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                             CW_USEDEFAULT, CW_USEDEFAULT, 400, 300, nullptr, nullptr, inst, nullptr);
    if (!w) return 4;

    // size for the DPI of the monitor, centred in its work area
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &mi);
    RECT r{ 0, 0, S(980), S(690) };
    AdjustWindowRectEx(&r, WS_OVERLAPPEDWINDOW, FALSE, 0);
    int ww = std::min<int>(r.right - r.left, mi.rcWork.right - mi.rcWork.left);
    int wh = std::min<int>(r.bottom - r.top, mi.rcWork.bottom - mi.rcWork.top);
    SetWindowPos(w, nullptr, mi.rcWork.left + (mi.rcWork.right - mi.rcWork.left - ww) / 2,
                 mi.rcWork.top + (mi.rcWork.bottom - mi.rcWork.top - wh) / 2, ww, wh, SWP_NOZORDER);
    ShowWindow(w, nShow);
    UpdateWindow(w);

    g.stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g.poll = CreateThread(nullptr, 0, PollThread, nullptr, 0, nullptr);
    g.hist = CreateThread(nullptr, 0, HistoryThread, nullptr, 0, nullptr);

    ACCEL keys[] = { { FCONTROL | FVIRTKEY, 'S', IDM_REPORT }, { FCONTROL | FVIRTKEY, 'C', IDM_COPY }, { FVIRTKEY, VK_F1, IDM_ABOUT },
                     { FVIRTKEY, VK_F10, IDC_MENU } };
    HACCEL acc = CreateAcceleratorTableW(keys, ARRAYSIZE(keys));
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (TranslateAcceleratorW(w, acc, &msg) || IsDialogMessageW(w, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    SetEvent(g.stop);
    if (g.poll && WaitForSingleObject(g.poll, 5000) == WAIT_OBJECT_0) CloseHandle(g.poll);
    DestroyAcceleratorTable(acc);
    Gdiplus::GdiplusShutdown(token);
    return (int)msg.wParam;
}
