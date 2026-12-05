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
#include "config/ConfigWinSnow.h"
#include "config.h"

Configfile2::SectionKey<ConfigSectionWinSnow> ConfigSectionWinSnow::KEY( "winsnow" );

ConfigSectionWinSnow::ConfigSectionWinSnow( const std::string & name, Configfile2 * config_file )
: Section( name, config_file ),
  Type( "Type", "snow" ),
  Particles( "Particles", 200 ),
  Speed( "Speed", 1.0 ),
  Scale( "Scale", 1 ),
  Color( "Color", "FFFFFF" ),
  IgnoreMonitors( "IgnoreMonitors", "" ),
  BehindWindows( "BehindWindows", true ),
  LyingSnow( "LyingSnow", true ),
  SnowHeight( "SnowHeight", 3.0 ),
  WindowProvider( "WindowProvider", "auto" ),
  LogFile( "LogFile", defaultLogPath() )
{
    registerValue( &Type );
    registerValue( &Particles );
    registerValue( &Speed );
    registerValue( &Scale );
    registerValue( &Color );
    registerValue( &IgnoreMonitors );
    registerValue( &BehindWindows );
    registerValue( &LyingSnow );
    registerValue( &SnowHeight );
    registerValue( &WindowProvider );
    registerValue( &LogFile );
}

void ConfigSectionWinSnow::registerSection( Configfile2 * config_file )
{
    config_file->registerSection( new ConfigSectionWinSnow( KEY.name, config_file ) );
}
