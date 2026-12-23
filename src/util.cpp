// SPDX-License-Identifier: GPL-3.0-or-later
// BatteryCheck - helper functions
// Copyright (c) 2026 Markus Debus
#include "util.h"
#include <shellapi.h>
#include <shlobj.h>
#include <cstdarg>
#include <cwctype>
#include <algorithm>

std::wstring Fmt(const wchar_t* fmt, ...)
{
    std::vector<wchar_t> buf(1024);
    for (;;) {
        va_list ap;
        va_start(ap, fmt);
        int n = vswprintf(buf.data(), buf.size(), fmt, ap);
        va_end(ap);
        if (n >= 0 && (size_t)n < buf.size())
            return std::wstring(buf.data(), (size_t)n);
        if (buf.size() > (1u << 22))
            return std::wstring(fmt);
        buf.resize(buf.size() * 4);
    }
}

std::wstring ToCrLf(const std::wstring& s)
{
    std::wstring r;
    for (wchar_t c : s) {
        if (c == L'\n' && (r.empty() || r.back() != L'\r')) r += L'\r';
        r += c;
    }
    return r;
}

std::string ToUtf8(const std::wstring& s)
{
    if (s.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    std::string out((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), &out[0], n, nullptr, nullptr);
    return out;
}

static std::wstring MbToWide(UINT cp, DWORD flags, const char* p, int len, bool* ok)
{
    if (len <= 0) { if (ok) *ok = true; return std::wstring(); }
    int n = MultiByteToWideChar(cp, flags, p, len, nullptr, 0);
    if (n <= 0) { if (ok) *ok = false; return std::wstring(); }
    std::wstring out((size_t)n, L'\0');
    MultiByteToWideChar(cp, flags, p, len, &out[0], n);
    if (ok) *ok = true;
    return out;
}

std::wstring FromUtf8(const std::string& s)
{
    return MbToWide(CP_UTF8, 0, s.data(), (int)s.size(), nullptr);
}

std::wstring ToLower(const std::wstring& s)
{
    std::wstring r(s);
    if (!r.empty())
        CharLowerBuffW(&r[0], (DWORD)r.size());
    return r;
}

std::wstring Trim(const std::wstring& s)
{
    size_t a = 0, b = s.size();
    while (a < b && iswspace(s[a])) ++a;
    while (b > a && iswspace(s[b - 1])) --b;
    return s.substr(a, b - a);
}

bool EqualsNoCase(const std::wstring& a, const std::wstring& b)
{
    return CompareStringOrdinal(a.c_str(), (int)a.size(), b.c_str(), (int)b.size(), TRUE) == CSTR_EQUAL;
}

// ---------------------------------------------------------------- files

bool ReadFileBytes(const std::wstring& path, std::string& out)
{
    out.clear();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(h, &size) && size.QuadPart < 16 * 1024 * 1024;
    if (ok && size.QuadPart > 0) {
        out.resize((size_t)size.QuadPart);
        DWORD read = 0;
        ok = ReadFile(h, &out[0], (DWORD)out.size(), &read, nullptr) && read == out.size();
    }
    CloseHandle(h);
    return ok;
}

bool WriteFileBytes(const std::wstring& path, const std::string& data, DWORD* err)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) { if (err) *err = GetLastError(); return false; }
    DWORD written = 0;
    bool ok = data.empty() || (WriteFile(h, data.data(), (DWORD)data.size(), &written, nullptr) && written == data.size());
    if (!ok && err) *err = GetLastError();
    CloseHandle(h);
    return ok;
}

std::wstring DecodeText(const std::string& b)
{
    const unsigned char* p = (const unsigned char*)b.data();
    size_t n = b.size();
    if (n >= 2 && p[0] == 0xFF && p[1] == 0xFE)
        return std::wstring((const wchar_t*)(p + 2), (n - 2) / 2);
    if (n >= 2 && p[0] == 0xFE && p[1] == 0xFF) {
        std::wstring r;
        for (size_t i = 2; i + 1 < n; i += 2) r += (wchar_t)((p[i] << 8) | p[i + 1]);
        return r;
    }
    if (n >= 3 && p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF)
        return MbToWide(CP_UTF8, 0, b.data() + 3, (int)(n - 3), nullptr);
    if (n >= 4 && p[0] != 0 && p[1] == 0 && p[2] != 0 && p[3] == 0)   // UTF-16LE without BOM
        return std::wstring((const wchar_t*)p, n / 2);
    bool ok = false;
    std::wstring r = MbToWide(CP_UTF8, MB_ERR_INVALID_CHARS, b.data(), (int)n, &ok);
    if (ok) return r;
    return MbToWide(CP_ACP, 0, b.data(), (int)n, nullptr);
}

std::wstring SanitizeFileName(const std::wstring& name)
{
    std::wstring r;
    for (wchar_t c : name) {
        if (c < 32 || wcschr(L"\\/:*?\"<>|", c)) r += L'_';
        else r += c;
    }
    while (!r.empty() && (r.back() == L'.' || r.back() == L' ')) r.pop_back();
    if (r.empty()) r = L"_";
    // reserved device names
    static const wchar_t* reserved[] = { L"CON", L"PRN", L"AUX", L"NUL", L"COM1", L"COM2", L"COM3", L"COM4",
        L"COM5", L"COM6", L"COM7", L"COM8", L"COM9", L"LPT1", L"LPT2", L"LPT3", L"LPT4", L"LPT5", L"LPT6",
        L"LPT7", L"LPT8", L"LPT9" };
    for (const wchar_t* rn : reserved)
        if (EqualsNoCase(r, rn)) { r += L'_'; break; }
    return r;
}

std::wstring JoinPath(const std::wstring& dir, const std::wstring& name)
{
    if (dir.empty()) return name;
    if (dir.back() == L'\\' || dir.back() == L'/') return dir + name;
    return dir + L"\\" + name;
}

std::wstring FileNameOf(const std::wstring& path)
{
    size_t p = path.find_last_of(L"\\/");
    return p == std::wstring::npos ? path : path.substr(p + 1);
}

std::wstring FullPath(const std::wstring& path)
{
    wchar_t buf[MAX_PATH * 4];
    DWORD n = GetFullPathNameW(path.c_str(), ARRAYSIZE(buf), buf, nullptr);
    if (n == 0 || n >= ARRAYSIZE(buf)) return path;
    return buf;
}

bool DirExists(const std::wstring& path)
{
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

bool FileExists(const std::wstring& path)
{
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

DWORD CreateDirTree(const std::wstring& path)
{
    if (DirExists(path)) return ERROR_SUCCESS;
    int r = SHCreateDirectoryExW(nullptr, FullPath(path).c_str(), nullptr);
    if (r == ERROR_SUCCESS || r == ERROR_ALREADY_EXISTS || r == ERROR_FILE_EXISTS)
        return DirExists(path) ? ERROR_SUCCESS : (DWORD)ERROR_PATH_NOT_FOUND;
    return (DWORD)r;
}

// ---------------------------------------------------------------- system

std::wstring Win32ErrorText(DWORD err)
{
    wchar_t* buf = nullptr;
    DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                             nullptr, err, 0, (LPWSTR)&buf, 0, nullptr);
    std::wstring s;
    if (n && buf) s.assign(buf, n);
    if (buf) LocalFree(buf);
    s = Trim(s);
    if (!s.empty() && s.back() == L'.') s.pop_back();
    if (s.empty()) return Fmt(L"Error %u", (unsigned)err);
    return Fmt(L"%ls (%u)", s.c_str(), (unsigned)err);
}

std::wstring ComputerName()
{
    wchar_t buf[MAX_COMPUTERNAME_LENGTH + 64];
    DWORD n = ARRAYSIZE(buf);
    if (GetComputerNameW(buf, &n)) return std::wstring(buf, n);
    return L"PC";
}

std::wstring TimeStampForFile()
{
    SYSTEMTIME st;
    GetLocalTime(&st);
    return Fmt(L"%04d-%02d-%02d", st.wYear, st.wMonth, st.wDay);
}

std::wstring ExePath()
{
    std::vector<wchar_t> buf(MAX_PATH);
    for (;;) {
        DWORD n = GetModuleFileNameW(nullptr, buf.data(), (DWORD)buf.size());
        if (n < buf.size()) return std::wstring(buf.data(), n);
        buf.resize(buf.size() * 2);
    }
}

bool CopyToClipboard(HWND owner, const std::wstring& text)
{
    if (!OpenClipboard(owner)) return false;
    EmptyClipboard();
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
    bool ok = false;
    if (h) {
        void* p = GlobalLock(h);
        memcpy(p, text.c_str(), bytes);
        GlobalUnlock(h);
        ok = SetClipboardData(CF_UNICODETEXT, h) != nullptr;
        if (!ok) GlobalFree(h);
    }
    CloseClipboard();
    return ok;
}

// ---------------------------------------------------------------- settings

static const wchar_t* kSection = L"Settings";

static bool CreateUnicodeIni(const std::wstring& path)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_EXISTS;
    static const unsigned char bom[] = { 0xFF, 0xFE };
    DWORD w = 0;
    WriteFile(h, bom, 2, &w, nullptr);
    CloseHandle(h);
    return true;
}

static std::wstring IniPath(bool forWrite)
{
    static std::wstring cached;
    if (!cached.empty()) return cached;

    std::wstring exe = ExePath();
    std::wstring exeIni = exe.substr(0, exe.find_last_of(L'\\') + 1) + L"BatteryCheck.ini";
    std::wstring appIni;
    wchar_t* local = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local)) && local)
        appIni = JoinPath(JoinPath(local, L"BatteryCheck"), L"BatteryCheck.ini");
    if (local) CoTaskMemFree(local);

    if (FileExists(exeIni)) return cached = exeIni;
    if (!appIni.empty() && FileExists(appIni)) return cached = appIni;
    if (!forWrite) return exeIni;   // not cached: nothing written yet

    if (CreateUnicodeIni(exeIni)) return cached = exeIni;
    if (!appIni.empty()) {
        CreateDirTree(appIni.substr(0, appIni.find_last_of(L'\\')));
        if (CreateUnicodeIni(appIni)) return cached = appIni;
    }
    return cached = exeIni;
}

std::wstring IniGet(const wchar_t* key, const wchar_t* def)
{
    wchar_t buf[4096];
    GetPrivateProfileStringW(kSection, key, def, buf, ARRAYSIZE(buf), IniPath(false).c_str());
    return buf;
}

int IniGetInt(const wchar_t* key, int def)
{
    return (int)GetPrivateProfileIntW(kSection, key, def, IniPath(false).c_str());
}

void IniSet(const wchar_t* key, const std::wstring& value)
{
    WritePrivateProfileStringW(kSection, key, value.empty() ? nullptr : value.c_str(), IniPath(true).c_str());
}

void IniFlush()
{
    std::wstring path = IniPath(true);
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, path.c_str());
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    FlushFileBuffers(h);
    CloseHandle(h);
}

void IniSetInt(const wchar_t* key, int value)
{
    IniSet(key, std::to_wstring(value));
}
