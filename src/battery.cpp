// SPDX-License-Identifier: GPL-3.0-or-later
// BatteryCheck - battery data from the Windows battery driver
// Copyright (c) 2026 Markus Debus
//
// The values come from the battery class driver (IOCTL_BATTERY_*). This works
// without administrator rights and without WMI.
#include <windows.h>
#include <initguid.h>
#include <setupapi.h>
#include <winioctl.h>
#include <poclass.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include "battery.h"
#include "util.h"

// ---------------------------------------------------------------- evaluation

double Battery::Health() const
{
    if (design <= 0 || full <= 0) return -1;
    return 100.0 * full / design;
}

double Battery::Percent() const
{
    if (full <= 0 || remaining < 0) return -1;
    return std::min(100.0, 100.0 * remaining / full);
}

double Snapshot::Percent() const
{
    double r = 0, f = 0;
    for (const Battery& b : batteries) {
        if (b.full <= 0 || b.remaining < 0) continue;
        r += b.remaining;
        f += b.full;
    }
    return f > 0 ? std::min(100.0, 100.0 * r / f) : -1;
}

int Snapshot::FullSum() const
{
    int s = 0;
    for (const Battery& b : batteries) {
        if (b.relative || b.full <= 0) return kNone;
        s += b.full;
    }
    return s > 0 ? s : kNone;
}

int Snapshot::RemainingSum() const
{
    int s = 0;
    for (const Battery& b : batteries) {
        if (b.relative || b.remaining < 0) return kNone;
        s += b.remaining;
    }
    return batteries.empty() ? kNone : s;
}

bool Snapshot::Power(double& watts) const
{
    bool any = false;
    double s = 0;
    for (const Battery& b : batteries) {
        if (!b.hasRate || b.relative) continue;
        s += -b.rate / 1000.0;
        any = true;
    }
    watts = s;
    return any;
}

int Snapshot::ActiveIndex() const
{
    int best = -1, rate = 0;
    for (size_t i = 0; i < batteries.size(); ++i) {
        const Battery& b = batteries[i];
        if (b.hasRate && b.rate < rate) { rate = b.rate; best = (int)i; }
    }
    if (best < 0)
        for (size_t i = 0; i < batteries.size(); ++i)
            if (batteries[i].discharging) return (int)i;
    return best;
}

Level RateHealth(double h)
{
    if (h < 0) return Level::Unknown;
    if (h >= kGoodFrom) return Level::Good;
    return h >= kWornFrom ? Level::Worn : Level::Bad;
}

int ShownHealth(double h) { return h < 0 ? 0 : (int)std::floor(h + 1e-9); }

bool HealthImplausible(const Battery& b)
{
    // A battery loses a noticeable part of its capacity within some hundred cycles.
    return b.cycles >= 300 && b.Health() >= 99.5;
}

std::wstring DeviceInfo::Title() const
{
    if (model.empty()) return manufacturer;
    if (manufacturer.empty()) return model;
    std::wstring first = ToLower(manufacturer.substr(0, manufacturer.find(L' ')));
    if (ToLower(model).compare(0, first.size(), first) == 0) return model;
    return manufacturer + L" " + model;
}

// ---------------------------------------------------------------- battery driver

namespace {

Demo g_demo = Demo::Off;

// The simulated battery can run faster than real time (only for tests of the load test).
#ifndef FSB_DEMO_SPEED
#define FSB_DEMO_SPEED 1
#endif
double Now() { return GetTickCount64() / 1000.0 * (g_demo == Demo::Off ? 1 : FSB_DEMO_SPEED); }

template <class T>
bool Query(HANDLE h, ULONG tag, BATTERY_QUERY_INFORMATION_LEVEL level, T& out, DWORD& got)
{
    BATTERY_QUERY_INFORMATION q{};
    q.BatteryTag = tag;
    q.InformationLevel = level;
    got = 0;
    return DeviceIoControl(h, IOCTL_BATTERY_QUERY_INFORMATION, &q, sizeof(q), &out, sizeof(out), &got, nullptr) != FALSE;
}

std::wstring QueryString(HANDLE h, ULONG tag, BATTERY_QUERY_INFORMATION_LEVEL level)
{
    wchar_t buf[512] = {};
    DWORD got = 0;
    if (!Query(h, tag, level, buf, got)) return std::wstring();
    size_t n = std::min<size_t>(got / sizeof(wchar_t), ARRAYSIZE(buf) - 1);
    std::wstring s(buf, wcsnlen(buf, n));
    for (wchar_t& c : s)
        if (c < 32) c = L' ';
    return Trim(s);
}

std::wstring ChemistryName(const UCHAR* c)
{
    std::string s;
    for (int i = 0; i < 4 && c[i]; ++i) s += (char)c[i];
    std::wstring w = Trim(FromUtf8(s));
    std::wstring l = ToLower(w);
    if (l == L"lion" || l == L"li-i") return L"Li-Ion";
    if (l == L"lip" || l == L"lipo" || l == L"li-p" || l == L"lpol") return L"Li-Polymer";
    if (l == L"nimh") return L"NiMH";
    if (l == L"nicd") return L"NiCd";
    if (l == L"pbac") return L"Pb";
    return w;
}

int Known(ULONG v) { return v == BATTERY_UNKNOWN_CAPACITY || v > 0x7FFFFFFF ? kNone : (int)v; }

// Returns false for devices without a battery (empty bay) and for external UPS units.
bool ReadBattery(HANDLE h, Battery& b)
{
    ULONG tag = 0, wait = 0;
    DWORD got = 0;
    if (!DeviceIoControl(h, IOCTL_BATTERY_QUERY_TAG, &wait, sizeof(wait), &tag, sizeof(tag), &got, nullptr) || !tag)
        return false;

    BATTERY_INFORMATION bi{};
    if (!Query(h, tag, BatteryInformation, bi, got)) return false;
    if (!(bi.Capabilities & BATTERY_SYSTEM_BATTERY) || (bi.Capabilities & BATTERY_IS_SHORT_TERM)) return false;

    b.relative = (bi.Capabilities & BATTERY_CAPACITY_RELATIVE) != 0;
    b.design = Known(bi.DesignedCapacity);
    b.full = Known(bi.FullChargedCapacity);
    if (b.design == 0) b.design = kNone;
    if (b.full == 0) b.full = kNone;
    b.cycles = bi.CycleCount > 0 && bi.CycleCount < 100000 ? (int)bi.CycleCount : kNone;
    b.chemistry = ChemistryName(bi.Chemistry);
    b.name = QueryString(h, tag, BatteryDeviceName);
    b.manufacturer = QueryString(h, tag, BatteryManufactureName);
    b.serial = QueryString(h, tag, BatterySerialNumber);

    BATTERY_MANUFACTURE_DATE md{};
    if (Query(h, tag, BatteryManufactureDate, md, got) && md.Year >= 1995 && md.Year < 2100 &&
        md.Month >= 1 && md.Month <= 12 && md.Day >= 1 && md.Day <= 31)
        b.madeOn = Fmt(L"%04d-%02d-%02d", (int)md.Year, (int)md.Month, (int)md.Day);

    ULONG temp = 0;   // 0.1 K
    if (Query(h, tag, BatteryTemperature, temp, got) && got == sizeof(temp) && temp > 2331 && temp < 3932)
        b.tempDeciC = (int)temp - 2732;

    BATTERY_WAIT_STATUS ws{};
    ws.BatteryTag = tag;
    BATTERY_STATUS st{};
    if (DeviceIoControl(h, IOCTL_BATTERY_QUERY_STATUS, &ws, sizeof(ws), &st, sizeof(st), &got, nullptr)) {
        b.onAc = (st.PowerState & BATTERY_POWER_ON_LINE) != 0;
        b.charging = (st.PowerState & BATTERY_CHARGING) != 0;
        b.discharging = (st.PowerState & BATTERY_DISCHARGING) != 0;
        b.critical = (st.PowerState & BATTERY_CRITICAL) != 0;
        b.remaining = Known(st.Capacity);
        b.voltage = Known(st.Voltage);
        if (b.voltage == 0) b.voltage = kNone;
        LONG rate = (LONG)st.Rate;
        if ((ULONG)rate != (ULONG)BATTERY_UNKNOWN_RATE && std::abs((double)rate) < 1000000) {
            b.hasRate = true;
            b.rate = (int)rate;
            // some firmware reports the discharge rate without a sign
            if (b.discharging && !b.charging && b.rate > 0) b.rate = -b.rate;
            // running on battery with 0 W is impossible: value not available
            if (b.discharging && b.rate == 0) b.hasRate = false;
        }
    }
    return true;
}

Snapshot ReadReal()
{
    Snapshot s;
    s.t = Now();
    SYSTEM_POWER_STATUS ps{};
    if (GetSystemPowerStatus(&ps)) s.onAc = ps.ACLineStatus == 1;

    HDEVINFO di = SetupDiGetClassDevsW(&GUID_DEVICE_BATTERY, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (di == INVALID_HANDLE_VALUE) return s;
    for (DWORD i = 0; i < 32; ++i) {
        SP_DEVICE_INTERFACE_DATA ifd{};
        ifd.cbSize = sizeof(ifd);
        if (!SetupDiEnumDeviceInterfaces(di, nullptr, &GUID_DEVICE_BATTERY, i, &ifd)) break;
        DWORD need = 0;
        SetupDiGetDeviceInterfaceDetailW(di, &ifd, nullptr, 0, &need, nullptr);
        if (need < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)) continue;
        std::vector<BYTE> buf(need);
        auto* det = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buf.data());
        det->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(di, &ifd, det, need, nullptr, nullptr)) continue;
        HANDLE h = CreateFileW(det->DevicePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE)   // reading is enough for all queries
            h = CreateFileW(det->DevicePath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;
        Battery b;
        if (ReadBattery(h, b)) s.batteries.push_back(b);
        CloseHandle(h);
    }
    SetupDiDestroyDeviceInfoList(di);
    return s;
}

// ---------------------------------------------------------------- demo data

struct DemoState {
    bool load = false;
    double t0 = 0, last = 0;
    double charge[2] = { 0.86, 0.86 };
    double volt = 0;
} g_ds;

Snapshot ReadDemo()
{
    Snapshot s;
    s.t = Now();
    if (g_demo == Demo::None) { s.onAc = true; return s; }

    struct Def { const wchar_t *name, *made; int design, full, cycles; double ohm; };
    static const Def good = { L"DEMO-57", L"2025-03-12", 57000, 53800, 118, 0.10 };
    static const Def worn = { L"DEMO-57", L"2022-09-05", 57000, 41600, 512, 0.17 };
    static const Def bad  = { L"DEMO-57", L"2020-01-20", 57000, 27400, 934, 0.42 };
    static const Def dual = { L"DEMO-24", L"2023-06-14", 24000, 19900, 341, 0.13 };
    std::vector<const Def*> defs;
    defs.reserve(2);
    switch (g_demo) {
    case Demo::Worn: defs.push_back(&worn); break;
    case Demo::Bad:  defs.push_back(&bad); break;
    case Demo::Dual: defs.push_back(&dual); defs.push_back(&good); break;
    default:         defs.push_back(&good); break;
    }
    if (g_ds.t0 == 0) g_ds.t0 = g_ds.last = s.t;
    double dt = s.t - g_ds.last;
    g_ds.last = s.t;
    double wobble = std::sin(s.t * 0.9) + 0.6 * std::sin(s.t * 2.3);
    double power = (g_ds.load ? 41.0 : 8.4) + wobble * (g_ds.load ? 1.1 : 0.4);   // W
    for (size_t i = 0; i < defs.size(); ++i) {
        const Def& d = *defs[i];
        Battery b;
        b.name = d.name;
        b.manufacturer = L"FixSomeBits";
        b.serial = i ? L"0002" : L"0001";
        b.chemistry = L"Li-Ion";
        b.madeOn = d.made;
        b.design = d.design;
        b.full = d.full;
        b.cycles = d.cycles;
        bool active = i == 0;
        double p = active ? power : 0;
        // the bad battery collapses under load
        double loss = g_demo == Demo::Bad && g_ds.load ? 5.0 : 1.0;
        g_ds.charge[i] = std::max(0.05, g_ds.charge[i] - loss * p * dt / 3.6 / d.full);
        double u0 = 10.7 + 1.7 * g_ds.charge[i];
        double u = u0 - p / u0 * d.ohm;
        b.voltage = (int)(u * 1000);
        b.remaining = (int)(g_ds.charge[i] * d.full);
        b.hasRate = true;
        b.rate = (int)(-p * 1000);
        b.discharging = active;
        b.tempDeciC = 291 + (g_ds.load ? 38 : 0);
        if (g_demo == Demo::Unknown) { b.design = kNone; b.cycles = kNone; b.madeOn.clear(); b.tempDeciC = -10000; }
        s.batteries.push_back(b);
    }
    return s;
}

// ---------------------------------------------------------------- device

std::wstring RegString(const wchar_t* key, const wchar_t* value)
{
    wchar_t buf[512];
    DWORD n = sizeof(buf);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, value, RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, buf, &n) != ERROR_SUCCESS)
        return std::wstring();
    return Trim(buf);
}

// placeholder texts that board manufacturers forget to replace
std::wstring CleanDmi(const std::wstring& s)
{
    std::wstring l = ToLower(Trim(s));
    static const wchar_t* junk[] = { L"to be filled by o.e.m.", L"default string", L"system manufacturer",
        L"system product name", L"system serial number", L"system version", L"none", L"not specified",
        L"not applicable", L"n/a", L"0", L"o.e.m.", L"oem", L"invalid", L"123456789", L"0123456789" };
    for (const wchar_t* j : junk)
        if (l == j) return std::wstring();
    return Trim(s);
}

constexpr DWORD kRsmb = 0x52534D42;   // 'RSMB'

struct Smbios { std::wstring manufacturer, product, version, serial, family; };

Smbios ReadSmbios()
{
    Smbios r;
    DWORD n = GetSystemFirmwareTable(kRsmb, 0, nullptr, 0);
    if (n < 8) return r;
    std::vector<BYTE> buf(n);
    n = GetSystemFirmwareTable(kRsmb, 0, buf.data(), n);
    if (n < 8 || n > buf.size()) return r;
    const BYTE* p = buf.data() + 8;         // RawSMBIOSData header
    const BYTE* end = buf.data() + n;
    while (p + 4 <= end) {
        BYTE type = p[0], len = p[1];
        if (len < 4 || p + len > end) break;
        const BYTE* str = p + len;
        const BYTE* q = str;
        while (q + 1 < end && (q[0] || q[1])) ++q;
        auto get = [&](size_t off) -> std::wstring {
            if (off >= len || !p[off]) return std::wstring();
            const BYTE* s = str;
            for (int i = 1; i < p[off]; ++i) {
                while (s < end && *s) ++s;
                if (++s >= end || !*s) return std::wstring();
            }
            const BYTE* e = s;
            while (e < end && *e) ++e;
            return CleanDmi(FromUtf8(std::string((const char*)s, (size_t)(e - s))));
        };
        if (type == 1) {
            r.manufacturer = get(4);
            r.product = get(5);
            r.version = get(6);
            r.serial = get(7);
            r.family = get(26);
            break;
        }
        if (type == 127) break;
        p = q + 2;
    }
    return r;
}

std::wstring OsName()
{
    const wchar_t* key = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    std::wstring name = RegString(key, L"ProductName");
    std::wstring build = RegString(key, L"CurrentBuildNumber");
    std::wstring ver = RegString(key, L"DisplayVersion");
    // the registry still says "Windows 10" on Windows 11
    if (_wtoi(build.c_str()) >= 22000 && name.compare(0, 10, L"Windows 10") == 0) name.replace(0, 10, L"Windows 11");
    if (!ver.empty()) name += L" " + ver;
    if (!build.empty()) name += L" (" + build + L")";
    return name;
}

} // namespace

void SetDemo(Demo d) { g_demo = d; g_ds = DemoState(); }
Demo GetDemo() { return g_demo; }
void SetDemoLoad(bool on) { g_ds.load = on; }

Snapshot ReadSnapshot() { return g_demo == Demo::Off ? ReadReal() : ReadDemo(); }

DeviceInfo ReadDeviceInfo()
{
    DeviceInfo d;
    if (g_demo != Demo::Off) {
        d.manufacturer = L"FixSomeBits";
        d.model = L"DemoBook 14";
        d.serial = L"DEMO-0001";
        d.computer = L"DEMO-PC";
        d.os = L"Windows 11 Pro";
        return d;
    }
    const wchar_t* key = L"HARDWARE\\DESCRIPTION\\System\\BIOS";
    Smbios sm = ReadSmbios();
    d.manufacturer = !sm.manufacturer.empty() ? sm.manufacturer : CleanDmi(RegString(key, L"SystemManufacturer"));
    d.model = !sm.product.empty() ? sm.product : CleanDmi(RegString(key, L"SystemProductName"));
    // Lenovo stores the type number in "product" and the readable name in "version"
    if (ToLower(d.manufacturer) == L"lenovo" && !sm.version.empty())
        d.model = d.model.empty() ? sm.version : sm.version + L" (" + d.model + L")";
    d.serial = sm.serial;
    d.computer = ComputerName();
    d.os = OsName();
    return d;
}
