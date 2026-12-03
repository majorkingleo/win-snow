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
#include "flake.h"
#include "flake_resources.h"
#include "logging.h"
#include "sprite_gdiplus.h"

#include <windows.h>

#include <cstdio>
#include <string>
#include <vector>

namespace {

constexpr UINT_PTR TIMER_QUIT = 1;
constexpr UINT_PTR TIMER_ZORDER = 2;
constexpr double STATS_INTERVAL_SECONDS = 5.0;

/// Writes every sprite of the executable as a binary PPM so the anti-aliasing
/// can be looked at without a desktop. Used while bringing up phase 4.
int dumpSprites( HINSTANCE instance, const std::string & directory )
{
    wsn::SpriteCache cache;
    std::string error;

    if( !wsn::loadFlakesFromResources( instance, cache, &error ) ) {
        wsn::logMessage( "cannot load the flake resources: %s", error.c_str() );
        return 1;
    }

    if( wsn::initGdiPlus() ) {
        cache.setRenderer( wsn::renderSpriteGdiPlus );
    }

    int written = 0;

    for( int id = 0; id < cache.count(); ++id ) {
        const wsn::Sprite & pattern = cache.pattern( id );
        std::printf( "flake%d: %dx%d\n", id, pattern.width, pattern.height );

        for( int scale = 1; scale <= 4; ++scale ) {
            // Nearest neighbour for comparison next to the anti-aliased one.
            for( int variant = 0; variant < 2; ++variant ) {
                const wsn::Sprite sprite = (variant == 0)
                    ? wsn::tintSprite( wsn::scaleSprite( pattern, scale ), 0xFFFFFF )
                    : cache.get( id, scale, 0xFFFFFF );

                const std::string path = directory + "/flake" + std::to_string( id )
                                       + "-s" + std::to_string( scale )
                                       + (variant == 0 ? "-plain" : "-aa") + ".ppm";

                std::FILE * file = std::fopen( path.c_str(), "wb" );

                if( file == nullptr ) {
                    wsn::logMessage( "cannot write '%s'", path.c_str() );
                    return 1;
                }

                std::fprintf( file, "P6\n%d %d\n255\n", sprite.width, sprite.height );

                for( const std::uint32_t pixel : sprite.pixels ) {
                    const std::uint32_t alpha = (pixel >> 24) & 0xFF;
                    unsigned char rgb[3] = {
                        static_cast<unsigned char>( ((pixel >> 16) & 0xFF) + 40 * (255 - alpha) / 255 ),
                        static_cast<unsigned char>( ((pixel >>  8) & 0xFF) + 24 * (255 - alpha) / 255 ),
                        static_cast<unsigned char>( ( pixel        & 0xFF) + 56 * (255 - alpha) / 255 ),
                    };
                    std::fwrite( rgb, 1, 3, file );
                }

                std::fclose( file );
                ++written;
            }
        }
    }

    std::printf( "wrote %d sprite images to %s\n", written, directory.c_str() );

    return 0;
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
        wsn::logMessage( "configuration '%s' could not be read, using defaults", configPath.c_str() );
    }

    applyOverrides( config, overrides );

    wsn::logMessage( "config '%s': type=%s particles=%d speed=%.2f scale=%d color=%06X",
                configPath.c_str(), particleTypeName( config.type ), config.particles,
                config.speed, config.scale, config.color );

    // Must happen before any window is created, otherwise the monitor rectangle
    // and the DIB would be in scaled units.
    wsn::enablePerMonitorDpi();


    const HINSTANCE instance = GetModuleHandleW( nullptr );

    if( overrides.dump_sprites ) {
        return dumpSprites( instance, *overrides.dump_sprites );
    }

    wsn::SnowApp app;

    std::string error;

    if( !app.start( instance, config, configPath, overrides, &error ) ) {
        wsn::logMessage( "cannot start: %s", error.c_str() );
        MessageBoxW( nullptr, L"WinSnow could not start. See the log for details.",
                     L"WinSnow", MB_ICONERROR | MB_OK );
        return 1;
    }

    wsn::logMessage( "%zu monitor(s) covered, first one %dx%d, %d flake patterns, animation started",
                app.layerCount(), app.firstWidth(), app.firstHeight(), app.patternCount() );

    if( app.layerCount() == 0 ) {
        wsn::logMessage( "no monitor left to draw on (every monitor is ignored)" );
    }

    const HWND messageWindow = app.messageWindow();

    if( overrides.quit_after_ms ) {
        SetTimer( messageWindow, TIMER_QUIT, static_cast<UINT>( *overrides.quit_after_ms ), nullptr );
        wsn::logMessage( "quitting after %d ms", *overrides.quit_after_ms );
    }

    std::uint64_t lastFrameCount = 0;
    bool quitting = false;
    MSG message;

    // Keeps the overlay behind the application windows when the shell shuffles
    // the desktop windows; a no-op in the normal topmost mode.
    SetTimer( messageWindow, TIMER_ZORDER, 1000, nullptr );

    while( !quitting ) {
        // Wait at most a second for a message, then log the frame rate. The
        // animation runs on its own thread, so this is only bookkeeping.
        const DWORD timeout = static_cast<DWORD>( STATS_INTERVAL_SECONDS * 1000.0 );

        const BOOL result = MsgWaitForMultipleObjects( 0, nullptr, FALSE, timeout, QS_ALLINPUT );

        if( result == WAIT_TIMEOUT ) {
            const std::uint64_t frames = app.frames();
            wsn::logMessage( "%.0f fps over the last %.0f s (%llu frames total)",
                        static_cast<double>( frames - lastFrameCount ) / STATS_INTERVAL_SECONDS,
                        STATS_INTERVAL_SECONDS,
                        static_cast<unsigned long long>( frames ) );
            lastFrameCount = frames;
            continue;
        }

        if( result != WAIT_OBJECT_0 ) {
            wsn::logMessage( "message wait failed (%lu)", static_cast<unsigned long>( GetLastError() ) );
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

            if( message.hwnd == messageWindow && message.message == WM_TIMER && message.wParam == TIMER_ZORDER ) {
                app.keepZOrder();
                continue;
            }

            if( message.message == WM_DISPLAYCHANGE ) {
                wsn::logMessage( "display configuration changed, rebuilding the overlays" );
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

    wsn::logMessage( "stopped after %llu frames", static_cast<unsigned long long>( frames ) );
    wsn::logMessage( "exiting" );

    return 0;
}
