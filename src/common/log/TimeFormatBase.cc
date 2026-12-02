#include "TimeFormatBase.h"
#include <format>
#include <cstdlib>
#include <ctime>

#ifdef WIN32
#  include <windows.h>
#endif

TimeFormatBase::TimeFormatBase()
{
    // Prefer explicit env var override (minutes offset, e.g. "120" for UTC+2)
    // Otherwise auto-detect from OS
    if (const char* env = getenv("TZ_OFFSET_MINUTES")) {
        m_utc_offset = std::chrono::minutes{ std::atoi(env) };
    } else {
        m_utc_offset = local_utc_offset_minutes();
    }
}

std::string TimeFormatBase::format_timestamp( const std::chrono::utc_clock::time_point & timestamp ) const
{
    // Convert UTC wall-clock time to local by adding the stored offset
    const auto sys_when = std::chrono::utc_clock::to_sys( timestamp );
    const auto local_when = sys_when + m_utc_offset;
    const auto local_ms_when = std::chrono::time_point_cast<std::chrono::milliseconds>(local_when);

    return std::format( "{0:%Y}-{0:%m}-{0:%d} {0:%H}:{0:%M}:{0:%S}", local_ms_when );
}

/// Returns the local UTC offset as std::chrono::minutes.
/// On Windows: uses GetTimeZoneInformation (works even when TZ is not set).
/// On Linux/macOS: uses tzset() + the POSIX timezone global.
std::chrono::minutes TimeFormatBase::local_utc_offset_minutes()
{
#ifdef WIN32
    TIME_ZONE_INFORMATION tzi{};
    DWORD r = GetTimeZoneInformation(&tzi);
    int off = -tzi.Bias;          // Bias is minutes *west* of UTC
    if (r == TIME_ZONE_ID_DAYLIGHT)
        off -= tzi.DaylightBias;  // DaylightBias is typically -60
    return std::chrono::minutes{off};
#else
    // POSIX: timezone is seconds *west* of UTC (opposite sign to UTC offset)
    ::tzset();
    long off_seconds = -::timezone;
    if (::daylight) {
        // Check if DST is actually in effect right now
        std::time_t now = std::time(nullptr);
        std::tm local_tm{};
        ::localtime_r(&now, &local_tm);
        if (local_tm.tm_isdst > 0)
            off_seconds += 3600;
    }
    return std::chrono::minutes{off_seconds / 60};
#endif
}
