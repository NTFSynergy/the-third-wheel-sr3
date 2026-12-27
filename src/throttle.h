// The Third Wheel. Copyright (C) 2026 NTFSynergy. GPL-3.0-or-later, see COPYRIGHT.md.
#pragma once
#include <chrono>

// For log lines that can repeat every few milliseconds. Hit() returns 0 to stay
// quiet, otherwise how many events the line stands for. One thread only.
class LogThrottle {
    std::chrono::steady_clock::time_point m_last;
    bool     m_started = false;
    unsigned m_count = 0;
public:
    unsigned Hit()
    {
        ++m_count;
        const auto now = std::chrono::steady_clock::now();
        if (m_started && now - m_last < std::chrono::seconds(30)) return 0;
        m_started = true;
        m_last = now;
        const unsigned n = m_count;
        m_count = 0;
        return n;
    }
};
