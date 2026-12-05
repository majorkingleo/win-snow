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
#pragma once

#include <Configfile2.h>

/// The `[winsnow]` section of the INI file.
///
/// Every key is read through Configfile2, which writes the default back into
/// the file when the key is missing. The command line is applied on top of
/// the values read here, see ConfigOverrides in config.h.
class ConfigSectionWinSnow : public Configfile2::Section
{
public:
    static Configfile2::SectionKey<ConfigSectionWinSnow> KEY;

    CONFIG_SIMPLE_DECLARE_STR( Type );
    CONFIG_SIMPLE_DECLARE_INT( Particles );
    ValueType<double> Speed;
    double getSpeed() const { return Speed; }
    CONFIG_SIMPLE_DECLARE_INT( Scale );
    CONFIG_SIMPLE_DECLARE_STR( Color );
    CONFIG_SIMPLE_DECLARE_STR( IgnoreMonitors );
    CONFIG_SIMPLE_DECLARE_BOOL( BehindWindows );
    CONFIG_SIMPLE_DECLARE_BOOL( LyingSnow );
    ValueType<double> SnowHeight;
    double getSnowHeight() const { return SnowHeight; }
    CONFIG_SIMPLE_DECLARE_STR( WindowProvider );
    CONFIG_SIMPLE_DECLARE_STR( LogFile );

public:
    ConfigSectionWinSnow( const std::string & name, Configfile2 * config_file );

    static void registerSection( Configfile2 * config_file );
};
