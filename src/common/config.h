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

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

/// Particle kind the engine simulates.
enum class ParticleType {
    Snow,
    Rain
};

/// Name used in the config file and on the command line.
const char * particleTypeName( ParticleType type );

/// Parses "snow" or "rain"; returns false for anything else.
bool parseParticleType( const std::string & text, ParticleType & type );

/// Complete runtime configuration, file defaults already merged.
struct Config
{
    ParticleType             type{ParticleType::Snow};
    int                      particles{200};
    double                   speed{1.0};
    int                      scale{1};
    std::uint32_t            color{0x00FFFFFF};
    std::vector<std::string> ignore_monitors;

    /// Draw between the desktop and the application windows instead of on top
    /// of everything.
    bool                     behind_windows{true};

    /// Snow stays on the top edge of windows and on the floor, as in xsnow.
    bool                     lying_snow{true};

    /// Highest a pile of lying snow may get, in centimetres on screen.
    double                   snow_height_cm{3.0};

    /// Where window rectangles for lying snow come from on Wayland:
    /// "auto", "none", "dbus", "fifo", "sway" or "hyprland".
    std::string              window_provider{"auto"};
};

/// Values given on the command line; only the set members override the file.
struct ConfigOverrides
{
    std::optional<ParticleType>             type;
    std::optional<int>                      particles;
    std::optional<double>                   speed;
    std::optional<int>                      scale;
    std::optional<std::uint32_t>            color;
    std::optional<std::vector<std::string>> ignore_monitors;
    std::optional<bool>                     behind_windows;
    std::optional<bool>                     lying_snow;
    std::optional<double>                   snow_height_cm;
    std::optional<std::string>              window_provider;

    /// Set by `--config FILE`; the caller decides what to do with it.
    std::optional<std::string>              config_path;

    /// Test hook: quit after this many milliseconds. Used by the smoke test.
    std::optional<int>                      quit_after_ms;

    /// Debug hook: write the rendered sprites as PPM files and exit.
    std::optional<std::string>              dump_sprites;

    bool empty() const;
};

/// Parses the command line. Returns false on error (message already printed).
/// `--help` prints the usage text and returns false as well.
bool parseArgs( int argc, char ** argv, ConfigOverrides & overrides );

/// Applies the command line values on top of the file configuration.
void applyOverrides( Config & config, const ConfigOverrides & overrides );

/// %APPDATA%\WinSnow\config.ini on Windows, ~/.config/winsnow/config.ini elsewhere.
std::string defaultConfigPath();

/// Path of the log file next to the config file.
std::string defaultLogPath();

/// Loads the INI file; creates the directory and the file when missing.
/// Returns false only when the file exists but cannot be read.
bool loadConfig( Config & config, const std::string & path );

/// Writes every key back to the INI file, creating it when missing.
bool saveConfig( const Config & config, const std::string & path );

/// "AACCFF" -> 0x00AACCFF. Returns false for anything but six hex digits.
bool parseColor( const std::string & text, std::uint32_t & color );

/// Validates a window-provider name (auto, none, dbus, fifo, sway, hyprland)
/// and lower-cases it. Returns false for anything else.
bool parseWindowProvider( const std::string & text, std::string & provider );

/// 0x00AACCFF -> "AACCFF".
std::string formatColor( std::uint32_t color );

/// Comma separated list, surrounding whitespace removed, empty entries dropped.
std::vector<std::string> parseMonitorList( const std::string & text );
std::string joinMonitorList( const std::vector<std::string> & monitors );
