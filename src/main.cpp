// SPDX-License-Identifier: GPL-3.0-or-later
// BatteryCheck - check the condition of a notebook battery
// Copyright (c) 2026 Markus Debus
// https://github.com/fixsomebits/BatteryCheck
#include <windows.h>
#include <shellapi.h>
#include <objbase.h>
#include <string>
#include <vector>
#include "battery.h"
#include "cli.h"
#include "gui.h"
#include "lang.h"
#include "util.h"

static Demo DemoFromName(const std::wstring& name)
{
    std::wstring n = ToLower(name);
    if (n == L"worn") return Demo::Worn;
    if (n == L"bad") return Demo::Bad;
    if (n == L"dual") return Demo::Dual;
    if (n == L"none") return Demo::None;
    if (n == L"unknown") return Demo::Unknown;
    return Demo::Good;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int nShow)
{
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    std::vector<std::wstring> args;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; argv && i < argc; ++i) args.push_back(argv[i]);
    if (argv) LocalFree(argv);

    std::wstring lang = IniGet(L"Language", L"auto");
    for (const auto& a : args) {
        std::wstring n = SwitchName(a);
        if (n == L"lang") lang = SwitchValue(a);
        if (n == L"demo") SetDemo(DemoFromName(SwitchValue(a)));
    }
    LangInit(lang);

    int rc = IsCliCommandLine(args) ? RunCli(args) : RunGui(inst, nShow);
    CoUninitialize();
    return rc;
}
