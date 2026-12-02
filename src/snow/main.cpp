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
// Phase 2 spike: one click-through layered window over the primary monitor that
// shows a self test pattern. Phase 3 replaces the pattern with the snow engine.
#include "config.h"
#include "overlay.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <string>

namespace {

constexpr UINT_PTR TIMER_QUIT = 1;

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
        // Fall back to the whole virtual screen.
        area.left = 0;
        area.top = 0;
        area.right = GetSystemMetrics( SM_CXSCREEN );
        area.bottom = GetSystemMetrics( SM_CYSCREEN );
    }

    return area;
}

/// Diagonal alpha ramp in the configured colour. Proves two things at once:
/// the DIB reaches the screen, and the alpha is per pixel rather than uniform.
void fillSelfTestPattern( wsn::Overlay & overlay, std::uint32_t color )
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

    for( int y = 0; y < height; ++y ) {
        const std::uint32_t vertical = static_cast<std::uint32_t>( y ) * 255u / static_cast<std::uint32_t>( height );

        for( int x = 0; x < width; ++x ) {
            const std::uint32_t horizontal = static_cast<std::uint32_t>( x ) * 255u / static_cast<std::uint32_t>( width );
            const std::uint32_t alpha = (horizontal + vertical) / 2u;

            // Premultiplied, matching the DIB contract.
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

    fillSelfTestPattern( overlay, config.color );

    if( !overlay.present() ) {
        logMessage( "cannot present the first frame" );
        return 1;
    }

    logMessage( "overlay presented %dx%d", overlay.width(), overlay.height() );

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

    overlay.destroy();

    logMessage( "exiting" );

    return 0;
}
