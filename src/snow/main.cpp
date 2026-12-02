/* -copyright-
# WinSnow: let it snow on your Windows desktop
# Copyright (C) 2026 WinSnow contributors
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program.  If not, see <http://www.gnu.org/licenses/>.
#-endcopyright-
*/
// wsnow.exe entry point.
//
// Phase 2: one click-through layered window over the primary monitor, driven by
// a DwmFlush paced animation loop that shows a self test pattern. Phase 3
// replaces the pattern with the snow engine.
#include "animator.h"
#include "config.h"
#include "overlay.h"

#include <windows.h>

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <string>

namespace {

constexpr UINT_PTR TIMER_QUIT = 1;
constexpr double STATS_INTERVAL_SECONDS = 5.0;

// Table lookup for the self test wave; recomputing sin() per pixel per frame is
// wasted work even for a pattern that only exists to prove the loop runs.
constexpr int WAVE_TABLE_SIZE = 1024;

float g_wave[WAVE_TABLE_SIZE];

void initWaveTable()
{
    for( int i = 0; i < WAVE_TABLE_SIZE; ++i ) {
        g_wave[i] = static_cast<float>( std::sin( 2.0 * 3.14159265358979323846 * i / WAVE_TABLE_SIZE ) );
    }
}

void logMessage( const char * format, ... )
{
    char buffer[1024];

    va_list arguments;
    va_start( arguments, format );
    std::vsnprintf( buffer, sizeof( buffer ), format, arguments );
    va_end( arguments );

    std::fprintf( stderr, "[winsnow] %s\n", buffer );
    std::fflush( stderr );

    OutputDebugStringA( "[winsnow] " );
    OutputDebugStringA( buffer );
    OutputDebugStringA( "\n" );
}

/// Work area of the primary monitor, in physical pixels.
RECT primaryWorkArea()
{
    RECT area{};

    POINT origin{ 0, 0 };
    const HMONITOR monitor = MonitorFromPoint( origin, MONITOR_DEFAULTTOPRIMARY );

    MONITORINFO info{};
    info.cbSize = sizeof( info );

    if( monitor != nullptr && GetMonitorInfoW( monitor, &info ) ) {
        area = info.rcWork;
    } else {
        area.left = 0;
        area.top = 0;
        area.right = GetSystemMetrics( SM_CXSCREEN );
        area.bottom = GetSystemMetrics( SM_CYSCREEN );
    }

    return area;
}

/// Moving diagonal wave in the configured colour. Proves three things at once:
/// the DIB reaches the screen, the alpha is per pixel rather than uniform, and
/// the loop keeps redrawing.
void drawSelfTestPattern( wsn::Overlay & overlay, std::uint32_t color, double phase )
{
    const int width = overlay.width();
    const int height = overlay.height();

    if( width <= 0 || height <= 0 ) {
        return;
    }

    std::uint32_t * pixels = overlay.pixels();

    const std::uint32_t red   = (color >> 16) & 0xFF;
    const std::uint32_t green = (color >>  8) & 0xFF;
    const std::uint32_t blue  = color & 0xFF;

    const double phaseOffset = phase * 0.5;

    for( int y = 0; y < height; ++y ) {
        const int rowBase = (y * 3) % WAVE_TABLE_SIZE;

        for( int x = 0; x < width; ++x ) {
            const int index = (rowBase + x * 2 + static_cast<int>( phaseOffset * WAVE_TABLE_SIZE )) & (WAVE_TABLE_SIZE - 1);

            // (1 + sin) / 2 -> 0..1, then scaled down so the pattern stays faint.
            const std::uint32_t wave = static_cast<std::uint32_t>( (g_wave[index] + 1.0f) * 110.0f );
            const std::uint32_t alpha = (wave > 255u) ? 255u : wave;

            pixels[static_cast<std::size_t>( y ) * static_cast<std::size_t>( width ) + static_cast<std::size_t>( x )] =
                (alpha << 24) | (red * alpha / 255u) << 16 | (green * alpha / 255u) << 8 | (blue * alpha / 255u);
        }
    }
}

} // namespace

int main( int argc, char ** argv )
{
    ConfigOverrides overrides;

    if( !parseArgs( argc, argv, overrides ) ) {
        // Either the usage was printed or an error was reported.
        return 1;
    }

    Config config;
    const std::string configPath = overrides.config_path ? *overrides.config_path : defaultConfigPath();

    if( !loadConfig( config, configPath ) ) {
        logMessage( "configuration '%s' could not be read, using defaults", configPath.c_str() );
    }

    applyOverrides( config, overrides );

    logMessage( "config '%s': type=%s particles=%d speed=%.2f scale=%d color=%06X",
                configPath.c_str(), particleTypeName( config.type ), config.particles,
                config.speed, config.scale, config.color );

    // Must happen before any window is created, otherwise the monitor rectangle
    // and the DIB would be in scaled units.
    wsn::enablePerMonitorDpi();

    const HINSTANCE instance = GetModuleHandleW( nullptr );
    const RECT area = primaryWorkArea();

    logMessage( "primary work area: %ld,%ld %ldx%ld",
                area.left, area.top, area.right - area.left, area.bottom - area.top );

    wsn::Overlay overlay;

    if( !overlay.create( instance, area, "overlay" ) ) {
        logMessage( "cannot create the overlay window" );
        MessageBoxW( nullptr, L"WinSnow could not create its overlay window.",
                     L"WinSnow", MB_ICONERROR | MB_OK );
        return 1;
    }

    initWaveTable();

    double phase = 0.0;
    double statsTimer = 0.0;
    std::uint64_t lastFrameCount = 0;

    wsn::Animator animator( [&]( double dt ) {
        phase += dt;
        drawSelfTestPattern( overlay, config.color, phase );
        overlay.present();

        statsTimer += dt;

        if( statsTimer >= STATS_INTERVAL_SECONDS ) {
            const std::uint64_t frames = animator.frames();
            logMessage( "%.0f fps over the last %.0f s (%llu frames total)",
                        static_cast<double>( frames - lastFrameCount ) / statsTimer,
                        statsTimer,
                        static_cast<unsigned long long>( frames ) );
            lastFrameCount = frames;
            statsTimer = 0.0;
        }
    } );

    animator.start( 60.0 );

    logMessage( "overlay presented %dx%d, animation started", overlay.width(), overlay.height() );

    HWND quitWindow = overlay.window();

    if( overrides.quit_after_ms ) {
        SetTimer( quitWindow, TIMER_QUIT, static_cast<UINT>( *overrides.quit_after_ms ), nullptr );
        logMessage( "quitting after %d ms", *overrides.quit_after_ms );
    }

    MSG message;

    while( true ) {
        const BOOL result = GetMessageW( &message, nullptr, 0, 0 );

        if( result == 0 ) {
            break;      // WM_QUIT
        }

        if( result == -1 ) {
            logMessage( "GetMessage failed (%lu)", static_cast<unsigned long>( GetLastError() ) );
            break;
        }

        if( message.hwnd == quitWindow && message.message == WM_TIMER && message.wParam == TIMER_QUIT ) {
            PostQuitMessage( 0 );
            continue;
        }

        TranslateMessage( &message );
        DispatchMessageW( &message );
    }

    if( overrides.quit_after_ms ) {
        KillTimer( quitWindow, TIMER_QUIT );
    }

    animator.stop();

    logMessage( "stopped after %llu frames", static_cast<unsigned long long>( animator.frames() ) );

    overlay.destroy();

    logMessage( "exiting" );

    return 0;
}
