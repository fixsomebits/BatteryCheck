// SPDX-License-Identifier: GPL-3.0-or-later
// BatteryCheck - command line mode
// Copyright (c) 2026 Markus Debus
#include <windows.h>
#include "cli.h"
#include "lang.h"
#include "report.h"
#include "resource.h"
#include "util.h"

namespace {

class Console {
public:
    Console()
    {
        attached_ = AttachConsole(ATTACH_PARENT_PROCESS) != FALSE;
        out_ = GetStdHandle(STD_OUTPUT_HANDLE);
        DWORD mode = 0;
        isConsole_ = out_ && out_ != INVALID_HANDLE_VALUE && GetConsoleMode(out_, &mode);
        if (attached_ && isConsole_) Print(L"");   // the prompt was already printed by cmd.exe
    }
    bool HasOutput() const { return out_ && out_ != INVALID_HANDLE_VALUE; }
    void Print(const std::wstring& s)
    {
        if (!HasOutput()) return;
        std::wstring line = ToCrLf(s);
        if (line.empty() || line.back() != L'\n') line += L"\r\n";
        DWORD w = 0;
        if (isConsole_)
            WriteConsoleW(out_, line.c_str(), (DWORD)line.size(), &w, nullptr);
        else {
            std::string u = ToUtf8(line);
            WriteFile(out_, u.data(), (DWORD)u.size(), &w, nullptr);
        }
    }
private:
    bool attached_ = false;
    bool isConsole_ = false;
    HANDLE out_ = nullptr;
};

} // namespace

std::wstring SwitchName(const std::wstring& a)
{
    if (a.size() < 2 || (a[0] != L'/' && a[0] != L'-')) return std::wstring();
    std::wstring s = ToLower(a.substr(a[1] == L'-' ? 2 : 1));
    return s.substr(0, s.find(L':'));
}

std::wstring SwitchValue(const std::wstring& a)
{
    size_t c = a.find(L':');
    return c == std::wstring::npos ? std::wstring() : a.substr(c + 1);
}

static bool IsCommand(const std::wstring& n)
{
    return n == L"text" || n == L"json" || n == L"report" || n == L"?" || n == L"h" || n == L"help";
}

bool IsCliCommandLine(const std::vector<std::wstring>& args)
{
    for (const auto& a : args)
        if (IsCommand(SwitchName(a))) return true;
    return false;
}

int RunCli(const std::vector<std::wstring>& args)
{
    const int kError = 4;
    Console con;
    std::wstring command, file;
    for (const auto& a : args) {
        std::wstring n = SwitchName(a);
        if (IsCommand(n)) command = n;
        else if (n == L"lang" || n == L"demo") continue;   // handled in main.cpp
        else if (n.empty() && file.empty()) file = a;
        else { con.Print(Fmt(T(S_E_ARG), a.c_str())); return kError; }
    }
    if (command != L"text" && command != L"json" && command != L"report") {
        std::wstring text = std::wstring(L"FixSomeBits BatteryCheck ") + FSBB_VERSION_W + L"\n\n" + T(S_C_TEXT);
        if (con.HasOutput()) con.Print(text);
        else MessageBoxW(nullptr, text.c_str(), T(S_C_TITLE), MB_OK | MB_ICONINFORMATION);
        return 0;
    }
    if (command == L"report" && file.empty()) { con.Print(T(S_E_FILE)); return kError; }

    ReportData d;
    d.device = ReadDeviceInfo();
    d.snap = ReadSnapshot();
    if (command == L"report") {
        d.history = ReadHistory();
        d.checkedBy = IniGet(L"CheckedBy", L"");
    }
    std::wstring out = command == L"report" ? HtmlReport(d) : command == L"json" ? JsonReport(d) : TextReport(d);
    if (file.empty()) {
        con.Print(out);
    } else {
        DWORD err = 0;
        std::string bytes = ToUtf8(ToCrLf(out));
        if (command == L"text") bytes = "\xEF\xBB\xBF" + bytes;   // so that old editors detect UTF-8
        if (!WriteFileBytes(FullPath(file), bytes, &err)) {
            con.Print(Fmt(T(S_E_SAVE), Win32ErrorText(err).c_str()));
            return kError;
        }
    }
    switch (WorstLevel(d.snap)) {
    case Level::Good: return 0;
    case Level::Worn: return 1;
    case Level::Bad:  return 2;
    default:          return 3;
    }
}
