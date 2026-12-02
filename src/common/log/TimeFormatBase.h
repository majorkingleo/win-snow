#pragma once

#include <chrono>
#include <string>

/// Base class for all components that need UTC→local timestamp formatting.
/// Provides a cached UTC offset (auto-detected or overridden via the
/// TZ_OFFSET_MINUTES environment variable) and a common format_timestamp()
/// implementation.
class TimeFormatBase
{
protected:
    std::chrono::minutes m_utc_offset{0};  // local = UTC + offset

public:
    /// Constructs the base and initialises m_utc_offset from the
    /// TZ_OFFSET_MINUTES env-var (if set) or from the OS time-zone.
    TimeFormatBase();

    virtual ~TimeFormatBase() = default;

    /// Formats a UTC time_point as a local-time string
    /// in the form "2026-04-08 14:23:05.123".
    std::string format_timestamp( const std::chrono::utc_clock::time_point & timestamp ) const;

    /// Returns the local UTC offset as std::chrono::minutes.
    /// On Windows: uses GetTimeZoneInformation.
    /// On Linux/macOS: uses tzset() + the POSIX timezone global.
    static std::chrono::minutes local_utc_offset_minutes();
};
