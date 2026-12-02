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
// wsnow.exe entry point: command line, configuration, message pump.
#include "app.h"
#include "config.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <string>

namespace {

constexpr UINT_PTR TIMER_QUIT = 1;
constexpr double STATS_INTERVAL_SECONDS = 5.0;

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

    wsn::SnowApp app;
    std::string error;

    if( !app.start( instance, config, &error ) ) {
        logMessage( "cannot start: %s", error.c_str() );
        MessageBoxW( nullptr, L"WinSnow could not start. See the log for details.",
                     L"WinSnow", MB_ICONERROR | MB_OK );
        return 1;
    }

    logMessage( "%zu monitor(s) covered, first one %dx%d, %d flake patterns, animation started",
                app.layerCount(), app.firstWidth(), app.firstHeight(), app.patternCount() );

    if( app.layerCount() == 0 ) {
        logMessage( "no monitor left to draw on (every monitor is ignored)" );
    }

    const HWND messageWindow = app.messageWindow();

    if( overrides.quit_after_ms ) {
        SetTimer( messageWindow, TIMER_QUIT, static_cast<UINT>( *overrides.quit_after_ms ), nullptr );
        logMessage( "quitting after %d ms", *overrides.quit_after_ms );
    }

    std::uint64_t lastFrameCount = 0;
    bool quitting = false;
    MSG message;

    while( !quitting ) {
        // Wait at most a second for a message, then log the frame rate. The
        // animation runs on its own thread, so this is only bookkeeping.
        const DWORD timeout = static_cast<DWORD>( STATS_INTERVAL_SECONDS * 1000.0 );

        const BOOL result = MsgWaitForMultipleObjects( 0, nullptr, FALSE, timeout, QS_ALLINPUT );

        if( result == WAIT_TIMEOUT ) {
            const std::uint64_t frames = app.frames();
            logMessage( "%.0f fps over the last %.0f s (%llu frames total)",
                        static_cast<double>( frames - lastFrameCount ) / STATS_INTERVAL_SECONDS,
                        STATS_INTERVAL_SECONDS,
                        static_cast<unsigned long long>( frames ) );
            lastFrameCount = frames;
            continue;
        }

        if( result != WAIT_OBJECT_0 ) {
            logMessage( "message wait failed (%lu)", static_cast<unsigned long>( GetLastError() ) );
            break;
        }

        while( PeekMessageW( &message, nullptr, 0, 0, PM_REMOVE ) ) {
            if( message.message == WM_QUIT ) {
                quitting = true;
                break;
            }

            if( message.hwnd == messageWindow && message.message == WM_TIMER && message.wParam == TIMER_QUIT ) {
                PostQuitMessage( 0 );
                continue;
            }

            if( message.message == WM_DISPLAYCHANGE ) {
                logMessage( "display configuration changed, rebuilding the overlays" );
                app.refreshMonitors();
                continue;
            }

            TranslateMessage( &message );
            DispatchMessageW( &message );
        }
    }

    if( overrides.quit_after_ms ) {
        KillTimer( messageWindow, TIMER_QUIT );
    }

    const std::uint64_t frames = app.frames();

    app.stop();

    logMessage( "stopped after %llu frames", static_cast<unsigned long long>( frames ) );
    logMessage( "exiting" );

    return 0;
}
