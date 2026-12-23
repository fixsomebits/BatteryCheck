// SPDX-License-Identifier: GPL-3.0-or-later
// BatteryCheck - battery data from the Windows battery driver
// Copyright (c) 2026 Markus Debus
#pragma once
#include <string>
#include <vector>

constexpr int kNone = -1;   // "not reported" for all numbers that cannot be negative

struct Battery {
    // static data
    std::wstring name, manufacturer, serial, chemistry;
    std::wstring madeOn;        // date of manufacture (YYYY-MM-DD), empty if not reported
    int design = kNone;         // mWh (without unit if relative)
    int full = kNone;           // mWh
    int cycles = kNone;         // 0 is treated as "not reported"
    bool relative = false;      // capacities have no unit (BATTERY_CAPACITY_RELATIVE)
    // live data
    int remaining = kNone;      // mWh
    int voltage = kNone;        // mV
    bool hasRate = false;
    int rate = 0;               // mW, negative = discharging
    int tempDeciC = -10000;     // 0.1 degrees Celsius, -10000 = not reported
    bool onAc = false, charging = false, discharging = false, critical = false;

    double Health() const;      // full / design in percent, < 0 = unknown
    double Percent() const;     // charge level in percent, < 0 = unknown
    bool   HasTemp() const { return tempDeciC > -10000; }
};

struct Snapshot {
    std::vector<Battery> batteries;
    bool onAc = false;          // power supply connected (GetSystemPowerStatus)
    double t = 0;               // seconds, monotonic

    double Percent() const;     // all batteries together, < 0 = unknown
    int    FullSum() const;     // mWh, kNone if unknown or without unit
    int    RemainingSum() const;
    bool   Power(double& watts) const;   // discharge power of all batteries in W (> 0 = discharging)
    int    ActiveIndex() const; // battery that is being discharged, or -1
};

struct DeviceInfo {
    std::wstring manufacturer, model, serial, computer, os;
    std::wstring Title() const; // manufacturer + model without duplicates
};

// Level of a rating; the order matters (the worst one wins)
enum class Level { Unknown = 0, Good = 1, Worn = 2, Bad = 3 };
constexpr int kGoodFrom = 80;   // percent of the design capacity
constexpr int kWornFrom = 60;
Level RateHealth(double healthPercent);
int   ShownHealth(double healthPercent);   // rounded down so that the number fits the rating
bool  HealthImplausible(const Battery& b); // looks new although there are many charge cycles

Snapshot   ReadSnapshot();
DeviceInfo ReadDeviceInfo();

// Demo data for trying out the program without a battery (/demo, /demo:worn, ...)
enum class Demo { Off, Good, Worn, Bad, Dual, None, Unknown };
void SetDemo(Demo d);
Demo GetDemo();
void SetDemoLoad(bool on);      // the simulated notebook is under load
