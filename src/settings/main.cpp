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
// wsnow-settings.exe: the FOX settings window.
//
// FOX is used here and nowhere else: the snow engine needs a per-pixel alpha,
// click-through window that FOX cannot provide, but a themed settings dialog is
// exactly what the toolkit is for.
#include "autostart.h"
#include "config.h"
#include "settingswindow.h"

#include "fx.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace {

/// The configuration path is either the first plain argument (wsnow.exe passes
/// it when the tray item is used) or `--config FILE`.
std::string findConfigPath( int argc, char ** argv )
{
    for( int i = 1; i < argc; ++i ) {
        const std::string argument( argv[i] );

        if( argument == "--config" && (i + 1) < argc ) {
            return argv[i + 1];
        }

        if( !argument.empty() && argument[0] != '-' && argument[0] != '/' ) {
            return argument;
        }
    }

    return defaultConfigPath();
}

/// `--autostart on|off|status` works without a display, so an installer or a
/// desktop file can flip the login entry without opening the dialog. Returns
/// true when the option was given at all.
bool handleAutostartOption( int argc, char ** argv, int & result )
{
    for( int i = 1; i < argc; ++i ) {
        if( std::strcmp( argv[i], "--autostart" ) != 0 ) {
            continue;
        }

        const std::string what = (i + 1) < argc ? argv[i + 1] : "status";

        if( what == "status" ) {
            std::printf( "%s: %s (%s)\n", wsn::autostartLocation().c_str(),
                         wsn::autostartEnabled() ? "enabled" : "disabled",
                         wsn::engineExecutablePath().empty()
                             ? "engine not found"
                             : wsn::engineExecutablePath().c_str() );
            result = 0;

            return true;
        }

        if( what != "on" && what != "off" ) {
            std::fprintf( stderr, "usage: --autostart on|off|status\n" );
            result = 2;

            return true;
        }

        const bool enable = ( what == "on" );

        if( !wsn::setAutostart( enable ) ) {
            std::fprintf( stderr, "cannot update %s\n", wsn::autostartLocation().c_str() );
            result = 1;

            return true;
        }

        std::printf( "%s %s\n", enable ? "enabled" : "disabled",
                     wsn::autostartLocation().c_str() );
        result = 0;

        return true;
    }

    return false;
}

} // namespace

int main( int argc, char ** argv )
{
    int autostartResult = 0;

    if( handleAutostartOption( argc, argv, autostartResult ) ) {
        return autostartResult;
    }

    const std::string configPath = findConfigPath( argc, argv );

    // Deliberately on the heap and never deleted: FXApp's Win32 destructor
    // closes the display before the remaining windows are gone, which calls
    // back into the closed display and crashes. FOX itself avoids this by
    // calling exit() from its quit handler. The process exit reclaims it.
    FXApp * application = new FXApp( "WinSnow Settings", "WinSnow" );

    // Only the built-in presets, never a theme file from the desktop.
    application->setAllowedThemes( THEME_PRESET_ALL, THEME_PRESET_BREEZE );

    application->init( argc, argv );

    SettingsWindow * window = new SettingsWindow( application, configPath );

    application->create();

    window->show( PLACEMENT_SCREEN );

    const int result = application->run();

    delete window;

    return result;
}
