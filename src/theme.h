// SPDX-License-Identifier: GPL-3.0-or-later
// BatteryCheck - colours (light, dark, high contrast) and drawing helpers
// Copyright (c) 2026 Markus Debus
#pragma once
#include <windows.h>
#include <objidl.h>
#include <algorithm>
namespace Gdiplus { using std::min; using std::max; }   // the GDI+ headers need them (NOMINMAX)
#include <gdiplus.h>
#include <string>
#include "battery.h"

enum class ThemeMode { Auto, Light, Dark };

struct Palette {
    bool dark = false;
    COLORREF back, card, border, text, dim, track, accent, accentText, button, buttonHot;
    COLORREF good, worn, bad;
    COLORREF Of(Level l) const { return l == Level::Good ? good : l == Level::Worn ? worn : l == Level::Bad ? bad : dim; }
};

Palette LoadPalette(ThemeMode mode);
void ApplyMenuTheme(ThemeMode mode, bool dark);     // dark popup menus (Windows 10 1903 and later)
void ApplyTitleBar(HWND wnd, bool dark);

inline Gdiplus::Color GC(COLORREF c, BYTE a = 255) { return Gdiplus::Color(a, GetRValue(c), GetGValue(c), GetBValue(c)); }
void FillRound(Gdiplus::Graphics& g, const RECT& r, int radius, COLORREF fill, COLORREF border);
int  DrawStr(HDC dc, HFONT f, COLORREF c, RECT r, const std::wstring& s, UINT flags);   // returns the height
int  StrWidth(HDC dc, HFONT f, const std::wstring& s);
int  StrHeight(HDC dc, HFONT f, const std::wstring& s, int width);
