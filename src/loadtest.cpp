// SPDX-License-Identifier: GPL-3.0-or-later
// BatteryCheck - load test: the notebook runs on battery under full CPU load
// Copyright (c) 2026 Markus Debus
//
// Course: 20 seconds without load (reference), then full CPU load. Rated are
//  - the voltage drop between both phases (the higher the internal resistance
//    of the cells, the larger the drop) and
//  - a charge level that drops faster than the power consumption explains.
// The limits are rules of thumb, not standardised values.
#include <algorithm>
#include <cmath>
#include "loadtest.h"

void LoadTest::Start(const Snapshot& s, int minutes)
{
    running_ = true;
    load_ = false;
    end_ = TestEnd::None;
    minutes_ = std::max(1, minutes);
    t0_ = s.t;
    fullSum_ = s.FullSum();
    samples_.clear();
    OnSnapshot(s);
}

int LoadTest::SecondsLeft() const { return std::max(0, (int)std::ceil(TotalSeconds() - Elapsed())); }

bool LoadTest::OnSnapshot(const Snapshot& s)
{
    if (!running_) return false;
    if (s.onAc) { Stop(TestEnd::AcConnected); return false; }

    TestSample x;
    x.t = s.t - t0_;
    x.percent = s.Percent();
    x.active = s.ActiveIndex();
    x.load = load_;
    double w = 0;
    if (s.Power(w) && w > 0) x.watts = w;
    if (x.active >= 0 && s.batteries[(size_t)x.active].voltage > 0) x.volts = s.batteries[(size_t)x.active].voltage / 1000.0;
    samples_.push_back(x);

    if (x.t >= kIdleSeconds) load_ = true;
    if (x.t >= TotalSeconds()) { Stop(TestEnd::Finished); return false; }
    if (x.percent >= 0 && x.percent <= kStopCharge) { Stop(TestEnd::LowCharge); return false; }
    return true;
}

TestResult LoadTest::Evaluate() const
{
    TestResult r;
    r.end = end_;
    if (samples_.empty()) return r;

    // time under load and average power
    double loadStart = -1, energy = 0, powerTime = 0;   // Ws
    for (size_t i = 0; i < samples_.size(); ++i) {
        const TestSample& x = samples_[i];
        if (!x.load) continue;
        if (loadStart < 0) loadStart = i ? samples_[i - 1].t : x.t;
        if (x.t - loadStart < 5 || !i) continue;        // the firmware needs a moment
        double dt = x.t - samples_[i - 1].t;
        if (x.watts > 0) { energy += x.watts * dt; powerTime += dt; }
    }
    const double end = samples_.back().t;
    r.loadSeconds = loadStart >= 0 ? (int)(end - loadStart) : 0;
    if (powerTime > 0) r.avgWatts = energy / powerTime;

    // charge level
    double pStart = -1, pLast = -1, pLoad = -1;
    for (const TestSample& x : samples_) {
        if (x.percent < 0) continue;
        if (pStart < 0) pStart = x.percent;
        if (!x.load) pLoad = x.percent;             // last value before the load
        pLast = x.percent;
    }
    r.startPercent = pStart;
    r.endPercent = pLast;
    const double drop = pLoad - pLast;              // percentage points under load

    if (r.avgWatts > 0 && fullSum_ > 0) {
        r.runtimeMin = (int)(fullSum_ * 0.06 / r.avgWatts);
        r.expected = 100.0 * r.avgWatts * r.loadSeconds / 3.6 / fullSum_;
        if (pLoad >= 0) r.excess = std::max(0.0, drop - r.expected);
    }
    // the observed drop counts if it is faster than the calculated one
    if (drop >= 3 && r.loadSeconds >= 60) {
        int seen = (int)(r.loadSeconds / 60.0 * 100 / drop);
        r.runtimeMin = r.runtimeMin < 0 ? seen : std::min(r.runtimeMin, seen);
    }
    // firmware without a power value: derive it from the charge level
    if (r.avgWatts < 0 && fullSum_ > 0 && drop > 0 && r.loadSeconds >= 120)
        r.avgWatts = drop / 100.0 * fullSum_ * 3.6 / r.loadSeconds;

    // voltage drop: last 10 s without load against 20..60 s under load, same battery only
    int ref = -1;
    double u0 = 0, u1 = 0, w0 = 0, w1 = 0;
    int n0 = 0, n1 = 0, m0 = 0, m1 = 0;
    for (const TestSample& x : samples_)
        if (!x.load) ref = x.active;
    r.battery = ref;
    for (const TestSample& x : samples_) {
        if (x.volts <= 0 || x.active != ref || loadStart < 0) continue;
        if (!x.load && x.t >= loadStart - 10) {
            u0 += x.volts; ++n0;
            if (x.watts > 0) { w0 += x.watts; ++m0; }
        }
        if (x.load && x.t >= loadStart + 20 && x.t <= loadStart + 60) {
            u1 += x.volts; ++n1;
            if (x.watts > 0) { w1 += x.watts; ++m1; }
        }
    }
    if (n0 && n1) {
        bool enoughLoad = !m0 || !m1 || w1 / m1 > 1.3 * w0 / m0;   // otherwise there is nothing to compare
        if (enoughLoad) r.sagPercent = std::max(0.0, 100.0 * (u0 / n0 - u1 / n1) / (u0 / n0));
    }

    bool levelMoved = pStart >= 0 && pLast >= 0 && pStart != pLast;
    if (r.loadSeconds < 60 || (r.sagPercent < 0 && !levelMoved)) return r;
    if (r.sagPercent >= 12 || (r.excess >= 10 && r.excess >= r.expected)) r.level = Level::Bad;
    else if (r.sagBad() || r.excessBad()) r.level = Level::Worn;
    else if (end_ == TestEnd::Finished || end_ == TestEnd::LowCharge) r.level = Level::Good;
    // an aborted test can show a weakness, but it is never "passed"
    return r;
}

// ---------------------------------------------------------------- CPU load

DWORD WINAPI CpuLoad::Thread(void* self)
{
    CpuLoad* c = static_cast<CpuLoad*>(self);
    volatile double sink = 0;
    double a[8] = { 1.1, 1.2, 1.3, 1.4, 1.5, 1.6, 1.7, 1.8 };
    while (!InterlockedCompareExchange(&c->stop_, 0, 0)) {
        for (int n = 0; n < 20000; ++n)
            for (double& v : a) v = v * 1.0000001 + 0.0000001 * v * v / (v + 1.0);
        for (double& v : a) { sink = sink + v; v = 1.0 + (v - std::floor(v)); }
    }
    return 0;
}

void CpuLoad::Set(bool on)
{
    if (on == !threads_.empty()) return;
    if (on) {
        InterlockedExchange(&stop_, 0);
        DWORD n = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
        n = std::max<DWORD>(1, std::min<DWORD>(n, 256));
        for (DWORD i = 0; i < n; ++i) {
            HANDLE h = CreateThread(nullptr, 0, Thread, this, CREATE_SUSPENDED, nullptr);
            if (!h) break;
            SetThreadPriority(h, THREAD_PRIORITY_LOWEST);
            ResumeThread(h);
            threads_.push_back(h);
        }
    } else {
        InterlockedExchange(&stop_, 1);
        for (HANDLE h : threads_) {
            WaitForSingleObject(h, 5000);
            CloseHandle(h);
        }
        threads_.clear();
    }
}
