#pragma once

#include <chrono>

// Seconds since some fixed moment, for measuring time limits
inline double now_seconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}
