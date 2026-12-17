// MATTER — shared test settings.
// CPU-time limits assume a desktop-class core. Shared CI machines are slower and noisy, so the
// limits are multiplied by MATTER_CPU_TOLERANCE (environment, default 1).
#pragma once
#include <cstdlib>
#include <string>

namespace matter_test {
inline double cpuTolerance() {
    const char* v = std::getenv("MATTER_CPU_TOLERANCE");
    const double t = v ? std::atof(v) : 1.0;
    return t > 0 ? t : 1.0;
}
// first Python 3 interpreter found on PATH ("python3", then "python")
inline std::string python() {
#ifdef _WIN32
    return std::system("python --version > NUL 2>&1") == 0 ? "python" : "python3";
#else
    return std::system("python3 --version > /dev/null 2>&1") == 0 ? "python3" : "python";
#endif
}
} // namespace matter_test
