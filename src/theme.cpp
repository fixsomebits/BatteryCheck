// SPDX-License-Identifier: GPL-3.0-or-later
// BatteryCheck - colours (light, dark, high contrast) and drawing helpers
// Copyright (c) 2026 Markus Debus
#include "theme.h"
#include <dwmapi.h>

using namespace Gdiplus;

static DWORD WindowsBuild()
{
    typedef LONG(WINAPI * Fn)(OSVERSIONINFOW*);
    static DWORD build = [] {
        Fn fn = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion")));
        OSVERSIONINFOW v{};
        v.dwOSVersionInfoSize = sizeof(v);
        return fn && fn(&v) == 0 ? v.dwBuildNumber : 0;
    }();
    return build;
}

static bool HighContrast()
{
    HIGHCONTRASTW hc{};
    hc.cbSize = sizeof(hc);
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON);
}

static bool WindowsUsesDark()
{
    DWORD v = 1, n = sizeof(v);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &v, &n) != ERROR_SUCCESS)
        return false;
    return v == 0;
}

Palette LoadPalette(ThemeMode mode)
{
    Palette p;
    if (HighContrast()) {
        p.back = p.card = p.button = GetSysColor(COLOR_WINDOW);
        p.text = p.dim = p.border = GetSysColor(COLOR_WINDOWTEXT);
        p.track = GetSysColor(COLOR_GRAYTEXT);
        p.accent = p.buttonHot = GetSysColor(COLOR_HIGHLIGHT);
        p.accentText = GetSysColor(COLOR_HIGHLIGHTTEXT);
        p.good = p.worn = p.bad = p.text;
        p.dark = GetRValue(p.back) + GetGValue(p.back) + GetBValue(p.back) < 384;
        return p;
    }
    p.dark = mode == ThemeMode::Dark || (mode == ThemeMode::Auto && WindowsUsesDark());
    if (p.dark) {
        p.back = RGB(0x1c, 0x1d, 0x20);
        p.card = RGB(0x29, 0x2b, 0x2f);
        p.border = RGB(0x3b, 0x3e, 0x44);
        p.text = RGB(0xf1, 0xf2, 0xf4);
        p.dim = RGB(0xa9, 0xb0, 0xba);
        p.track = RGB(0x41, 0x44, 0x4b);
        p.accent = RGB(0x7a, 0xb0, 0xff);
        p.accentText = RGB(0x10, 0x18, 0x26);
        p.button = RGB(0x36, 0x39, 0x3f);
        p.buttonHot = RGB(0x44, 0x48, 0x50);
        p.good = RGB(0x4c, 0xc3, 0x86);
        p.worn = RGB(0xf2, 0xb3, 0x45);
        p.bad = RGB(0xff, 0x76, 0x7b);
    } else {
        p.back = RGB(0xf2, 0xf4, 0xf6);
        p.card = RGB(0xff, 0xff, 0xff);
        p.border = RGB(0xdf, 0xe3, 0xe8);
        p.text = RGB(0x1b, 0x1f, 0x24);
        p.dim = RGB(0x5c, 0x66, 0x70);
        p.track = RGB(0xe4, 0xe8, 0xec);
        p.accent = RGB(0x25, 0x63, 0xeb);
        p.accentText = RGB(0xff, 0xff, 0xff);
        p.button = RGB(0xff, 0xff, 0xff);
        p.buttonHot = RGB(0xe9, 0xed, 0xf2);
        p.good = RGB(0x17, 0x7a, 0x45);
        p.worn = RGB(0xa8, 0x65, 0x00);
        p.bad = RGB(0xc4, 0x2b, 0x31);
    }
    return p;
}

void ApplyMenuTheme(ThemeMode mode, bool dark)
{
    if (WindowsBuild() < 18362) return;     // the functions below exist since Windows 10 1903
    typedef int(WINAPI * SetModeFn)(int);
    typedef void(WINAPI * FlushFn)();
    HMODULE ux = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!ux) return;
    SetModeFn setMode = reinterpret_cast<SetModeFn>(reinterpret_cast<void*>(GetProcAddress(ux, MAKEINTRESOURCEA(135))));
    FlushFn flush = reinterpret_cast<FlushFn>(reinterpret_cast<void*>(GetProcAddress(ux, MAKEINTRESOURCEA(136))));
    if (setMode) setMode(mode == ThemeMode::Auto ? 1 : dark ? 2 : 3);   // allow dark, force dark, force light
    if (flush) flush();
}

void ApplyTitleBar(HWND wnd, bool dark)
{
    BOOL v = dark;
    if (FAILED(DwmSetWindowAttribute(wnd, 20, &v, sizeof(v))))   // DWMWA_USE_IMMERSIVE_DARK_MODE
        DwmSetWindowAttribute(wnd, 19, &v, sizeof(v));           // before Windows 10 2004
}

void FillRound(Graphics& g, const RECT& r, int radius, COLORREF fill, COLORREF border)
{
    REAL x = (REAL)r.left + 0.5f, y = (REAL)r.top + 0.5f;
    REAL w = (REAL)(r.right - r.left) - 1, h = (REAL)(r.bottom - r.top) - 1, d = (REAL)radius * 2;
    if (w <= 0 || h <= 0) return;
    if (d > h) d = h;
    if (d < 1) d = 1;
    GraphicsPath p;
    p.AddArc(x, y, d, d, 180, 90);
    p.AddArc(x + w - d, y, d, d, 270, 90);
    p.AddArc(x + w - d, y + h - d, d, d, 0, 90);
    p.AddArc(x, y + h - d, d, d, 90, 90);
    p.CloseFigure();
    SolidBrush b(GC(fill));
    Pen pen(GC(border), 1);
    g.FillPath(&b, &p);
    g.DrawPath(&pen, &p);
}

int DrawStr(HDC dc, HFONT f, COLORREF c, RECT r, const std::wstring& s, UINT flags)
{
    HGDIOBJ old = SelectObject(dc, f);
    SetTextColor(dc, c);
    SetBkMode(dc, TRANSPARENT);
    int h = DrawTextW(dc, s.c_str(), (int)s.size(), &r, flags | DT_NOPREFIX);
    SelectObject(dc, old);
    return h;
}

int StrWidth(HDC dc, HFONT f, const std::wstring& s)
{
    HGDIOBJ old = SelectObject(dc, f);
    SIZE z{};
    GetTextExtentPoint32W(dc, s.c_str(), (int)s.size(), &z);
    SelectObject(dc, old);
    return z.cx;
}

int StrHeight(HDC dc, HFONT f, const std::wstring& s, int width)
{
    HGDIOBJ old = SelectObject(dc, f);
    RECT r{ 0, 0, width, 0 };
    DrawTextW(dc, s.c_str(), (int)s.size(), &r, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, old);
    return r.bottom;
}
