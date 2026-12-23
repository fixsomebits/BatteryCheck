// SPDX-License-Identifier: GPL-3.0-or-later
// BatteryCheck - load test: the notebook runs on battery under full CPU load
// Copyright (c) 2026 Markus Debus
#pragma once
#include <windows.h>
#include <vector>
#include "battery.h"

struct TestSample {
    double t = 0;           // seconds since the start of the test
    double percent = -1;    // charge level, < 0 = unknown
    double volts = -1;      // battery in use, < 0 = unknown
    double watts = -1;      // discharge power, < 0 = unknown
    int active = -1;        // index of the battery in use
    bool load = false;
};

enum class TestEnd { None, Finished, LowCharge, AcConnected, User };

struct TestResult {
    Level level = Level::Unknown;   // Unknown = not enough data
    double avgWatts = -1;
    double sagPercent = -1;         // voltage drop when the load is switched on
    double sagWarn = 7, sagFail = 12;   // limits for this load, see SagLimits()
    double excess = -1;             // drop of the charge level that the consumption does not explain (points)
    double expected = 0;            // drop that it does explain
    double startPercent = -1, endPercent = -1;
    int runtimeMin = -1;            // estimated run time from full to empty under this load
    int loadSeconds = 0;
    int battery = -1;               // index of the battery that was tested
    TestEnd end = TestEnd::None;
    bool sagBad() const { return sagPercent >= sagWarn; }
    bool excessBad() const { return excess >= 5 && excess >= 0.5 * expected; }
};

// Limits of the voltage drop in percent. A healthy battery drops the more, the higher the
// additional power is in relation to its design capacity (watts < 0 or wh <= 0: unknown).
void SagLimits(double extraWatts, double designWh, double& warn, double& fail);

// Evaluation without any user interface: gets one snapshot after the other.
class LoadTest {
public:
    static constexpr int kIdleSeconds = 20;
    static constexpr int kMinCharge = 30;       // percent needed to start
    static constexpr int kStopCharge = 8;       // the test ends early below this level

    void Start(const Snapshot& s, int minutes);
    // returns false when the test is over (see End())
    bool OnSnapshot(const Snapshot& s);
    void Stop(TestEnd why) { if (running_) { running_ = false; end_ = why; } }

    bool Running() const { return running_; }
    bool WantLoad() const { return running_ && load_; }
    TestEnd End() const { return end_; }
    int SecondsLeft() const;
    int TotalSeconds() const { return kIdleSeconds + minutes_ * 60; }
    double Elapsed() const { return samples_.empty() ? 0 : samples_.back().t; }
    const std::vector<TestSample>& Samples() const { return samples_; }
    TestResult Evaluate() const;

private:
    bool running_ = false, load_ = false;
    TestEnd end_ = TestEnd::None;
    double t0_ = 0;
    int minutes_ = 5;
    int fullSum_ = kNone;
    std::vector<int> design_;       // mWh of each battery, kNone if unknown
    std::vector<TestSample> samples_;
};

// One busy thread per logical processor (reduced priority, so that Windows stays usable).
class CpuLoad {
public:
    ~CpuLoad() { Set(false); }
    void Set(bool on);
private:
    static DWORD WINAPI Thread(void* self);
    volatile LONG stop_ = 0;
    std::vector<HANDLE> threads_;
};
