// SPDX-License-Identifier: GPL-3.0-or-later
// BatteryCheck - command line mode
// Copyright (c) 2026 Markus Debus
#pragma once
#include <string>
#include <vector>

bool IsCliCommandLine(const std::vector<std::wstring>& args);
int  RunCli(const std::vector<std::wstring>& args);
std::wstring SwitchName(const std::wstring& arg);    // "/Lang:de" -> "lang", empty if it is no switch
std::wstring SwitchValue(const std::wstring& arg);   // "/Lang:de" -> "de"
