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
#include "config.h"
#include "config/ConfigWinSnow.h"

#include <CpputilsDebug.h>
#include <format.h>
#include <string_utils.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>

using namespace Tools;

// ────────────────────────────────────────────────────────────────────────
// Particle type

const char * particleTypeName( ParticleType type )
{
    switch( type ) {
        case ParticleType::Snow: return "snow";
        case ParticleType::Rain: return "rain";
    }

    return "snow";
}

bool parseParticleType( const std::string & text, ParticleType & type )
{
    const std::string lower = Tools::tolower( text );

    if( lower == "snow" ) {
        type = ParticleType::Snow;
        return true;
    }

    if( lower == "rain" ) {
        type = ParticleType::Rain;
        return true;
    }

    return false;
}

// ────────────────────────────────────────────────────────────────────────
// Color

bool parseColor( const std::string & text, std::uint32_t & color )
{
    if( text.size() != 6 ) {
        return false;
    }

    std::uint32_t value = 0;

    for( const char c : text ) {
        if( !std::isxdigit( static_cast<unsigned char>( c ) ) ) {
            return false;
        }

        value <<= 4;
        value |= static_cast<std::uint32_t>( std::isdigit( static_cast<unsigned char>( c ) ) ? c - '0' : std::tolower( static_cast<unsigned char>( c ) ) - 'a' + 10 );
    }

    color = value;
    return true;
}

std::string formatColor( std::uint32_t color )
{
    return Tools::format( "%02X%02X%02X",
                          (color >> 16) & 0xFF,
                          (color >> 8) & 0xFF,
                          color & 0xFF );
}

bool parseWindowProvider( const std::string & text, std::string & provider )
{
    std::string lower;
    lower.reserve( text.size() );

    for( const char c : text ) {
        lower.push_back( static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) ) );
    }

    if( lower == "auto" || lower == "none" || lower == "dbus" ||
        lower == "fifo" || lower == "sway" || lower == "hyprland" ) {
        provider = lower;
        return true;
    }

    return false;
}

// ────────────────────────────────────────────────────────────────────────
// Monitor list

std::vector<std::string> parseMonitorList( const std::string & text )
{
    std::vector<std::string> monitors;
    std::string current;

    auto flush = [&monitors, &current]() {
        const std::string::size_type begin = current.find_first_not_of( " \t\r\n" );

        if( begin != std::string::npos ) {
            const std::string::size_type end = current.find_last_not_of( " \t\r\n" );
            monitors.push_back( current.substr( begin, end - begin + 1 ) );
        }

        current.clear();
    };

    for( const char c : text ) {
        if( c == ',' || c == ';' ) {
            flush();
        } else {
            current += c;
        }
    }

    flush();

    return monitors;
}

std::string joinMonitorList( const std::vector<std::string> & monitors )
{
    std::string text;

    for( const auto & monitor : monitors ) {
        if( !text.empty() ) {
            text += ',';
        }
        text += monitor;
    }

    return text;
}

// ────────────────────────────────────────────────────────────────────────
// Default locations

namespace {

std::filesystem::path configDirectory()
{
#if defined(WIN32) || defined(_WIN32)
    if( const char * appdata = std::getenv( "APPDATA" ); appdata && *appdata ) {
        return std::filesystem::path( appdata ) / "WinSnow";
    }

    if( const char * profile = std::getenv( "USERPROFILE" ); profile && *profile ) {
        return std::filesystem::path( profile ) / "AppData" / "Roaming" / "WinSnow";
    }
#else
    if( const char * xdg = std::getenv( "XDG_CONFIG_HOME" ); xdg && *xdg ) {
        return std::filesystem::path( xdg ) / "winsnow";
    }

    if( const char * home = std::getenv( "HOME" ); home && *home ) {
        return std::filesystem::path( home ) / ".config" / "winsnow";
    }
#endif

    return std::filesystem::path( "." );
}

} // namespace

std::string defaultConfigPath()
{
    return (configDirectory() / "config.ini").string();
}

std::string defaultLogPath()
{
    return (configDirectory() / "winsnow.log").string();
}

// ────────────────────────────────────────────────────────────────────────
// INI file

bool loadConfig( Config & config, const std::string & path )
{
    namespace fs = std::filesystem;

    try {
        const fs::path file( path );

        if( file.has_parent_path() ) {
            fs::create_directories( file.parent_path() );
        }

        Configfile2 * ini = Configfile2::createInstance( path );
        ConfigSectionWinSnow::registerSection( ini );

        // Creates the file and writes every missing key with its default.
        ini->read( true );

        const ConfigSectionWinSnow & section = Configfile2::get( ConfigSectionWinSnow::KEY );

        if( !parseParticleType( section.getType(), config.type ) ) {
            std::cerr << "config: unknown Type '" << section.getType() << "', using 'snow'" << std::endl;
            config.type = ParticleType::Snow;
        }

        config.particles = section.getParticles();
        config.speed = section.getSpeed();
        config.scale = section.getScale();
        config.ignore_monitors = parseMonitorList( section.getIgnoreMonitors() );
        config.behind_windows = section.isBehindWindows();
        config.lying_snow = section.isLyingSnow();
        config.snow_height_cm = section.getSnowHeight();

        if( !(config.snow_height_cm > 0.0) ) {
            std::cerr << "config: invalid SnowHeight, using 3" << std::endl;
            config.snow_height_cm = 3.0;
        }

        if( !parseWindowProvider( section.getWindowProvider(), config.window_provider ) ) {
            std::cerr << "config: unknown WindowProvider '" << section.getWindowProvider()
                      << "', using 'auto'" << std::endl;
            config.window_provider = "auto";
        }

        if( !parseColor( section.getColor(), config.color ) ) {
            std::cerr << "config: invalid Color '" << section.getColor() << "', using FFFFFF" << std::endl;
            config.color = 0x00FFFFFF;
        }

    } catch( const std::exception & error ) {
        std::cerr << "config: cannot read '" << path << "': " << error.what() << std::endl;
        return false;
    }

    return true;
}

bool saveConfig( const Config & config, const std::string & path )
{
    namespace fs = std::filesystem;

    try {
        const fs::path file( path );

        if( file.has_parent_path() ) {
            fs::create_directories( file.parent_path() );
        }

        // A fstream in in|out mode does not create the file, so touch it first.
        if( !fs::exists( file ) ) {
            std::ofstream touch( path, std::ios_base::app );
        }

        Leo::Ini ini( path, std::ios_base::in | std::ios_base::out );

        if( !ini ) {
            throw STDERR_EXCEPTION( Tools::format( "cannot open config file '%s'", path ) );
        }

        ini.add_comment_sign( "#" );

        // Keep comments and unknown keys of an existing file.
        ini.read();

        const std::string section = ConfigSectionWinSnow::KEY.name;

        auto writeKey = [&ini, &section]( const std::string & key, const std::string & value ) {
            ini.write( Leo::Ini::Element( Leo::Ini::Element::TYPE::KEY, section, key, value ) );
        };

        // LogFile is not part of Config; keep whatever the file already holds.
        Leo::Ini::Element log_file( Leo::Ini::Element::TYPE::KEY, section, "LogFile", defaultLogPath() );
        const bool have_log_file = ini.read( log_file );

        writeKey( "Type", particleTypeName( config.type ) );
        writeKey( "Particles", Tools::x2s( config.particles ) );
        writeKey( "Speed", Tools::x2s( config.speed ) );
        writeKey( "Scale", Tools::x2s( config.scale ) );
        writeKey( "Color", formatColor( config.color ) );
        writeKey( "IgnoreMonitors", joinMonitorList( config.ignore_monitors ) );
        writeKey( "BehindWindows", config.behind_windows ? "true" : "false" );
        writeKey( "LyingSnow", config.lying_snow ? "true" : "false" );
        writeKey( "SnowHeight", Tools::x2s( config.snow_height_cm ) );
        writeKey( "WindowProvider", config.window_provider );
        writeKey( "LogFile", have_log_file ? log_file.value : defaultLogPath() );

        ini.write();

    } catch( const std::exception & error ) {
        std::cerr << "config: cannot write '" << path << "': " << error.what() << std::endl;
        return false;
    }

    return true;
}

// ────────────────────────────────────────────────────────────────────────
// Command line

bool ConfigOverrides::empty() const
{
    return !type && !particles && !speed && !scale && !color && !ignore_monitors && !behind_windows && !lying_snow && !snow_height_cm && !window_provider;
}

namespace {

void printUsage( const char * program )
{
    std::cout
        << "usage: " << program << " [options]\n"
        << "\n"
        << "  --type snow|rain        particle kind\n"
        << "  --particles N           maximum number of particles per monitor\n"
        << "  --speed F               speed multiplier, greater than zero\n"
        << "  --scale N               snowflake size multiplier, 1 or greater\n"
        << "  --color RRGGBB          particle color, six hex digits\n"
        << "  --ignore A,B            monitor names to skip, comma separated\n"
        << "  --behind-windows on|off draw behind the application windows\n"
        << "  --lying-snow on|off     snow lies on windows and on the floor\n"
        << "  --snow-height CM        highest pile of lying snow in centimetres\n"
        << "  --window-provider NAME  auto|none|dbus|fifo|sway|hyprland (Wayland)\n"
        << "  --config FILE           use FILE instead of the default config\n"
        << "  --quit-after-ms N       quit after N milliseconds (test hook)\n"
        << "  --dump-sprites DIR      write the rendered sprites as PPM and exit\n"
        << "  -h, --help              show this page\n";
}

bool parsePositiveInt( const char * text, int & value )
{
    try {
        const int parsed = std::stoi( text );

        if( parsed < 1 ) {
            return false;
        }

        value = parsed;
        return true;
    } catch( const std::exception & ) {
        return false;
    }
}

bool parseSwitch( const char * text, bool & value )
{
    const std::string word = text;

    if( word == "on" || word == "true" || word == "1" ) {
        value = true;
        return true;
    }

    if( word == "off" || word == "false" || word == "0" ) {
        value = false;
        return true;
    }

    return false;
}

bool parsePositiveDouble( const char * text, double & value )
{
    try {
        const double parsed = std::stod( text );

        if( !(parsed > 0.0) ) {
            return false;
        }

        value = parsed;
        return true;
    } catch( const std::exception & ) {
        return false;
    }
}

} // namespace

bool parseArgs( int argc, char ** argv, ConfigOverrides & overrides )
{
    const char * program = (argc > 0 && argv[0]) ? argv[0] : "wsnow";

    for( int i = 1; i < argc; ++i ) {
        const std::string option = argv[i];

        const bool has_value = (i + 1) < argc;

        if( option == "-h" || option == "--help" ) {
            printUsage( program );
            return false;
        }

        if( option == "--config" ) {
            if( !has_value ) {
                std::cerr << "error: --config needs a file name" << std::endl;
                return false;
            }

            overrides.config_path = argv[++i];
            continue;
        }

        const bool known = option == "--type"    || option == "--particles" ||
                           option == "--speed"   || option == "--scale"     ||
                           option == "--color"   || option == "--ignore"    ||
                           option == "--behind-windows" ||
                           option == "--lying-snow" ||
                           option == "--snow-height" ||
                           option == "--window-provider" ||
                           option == "--quit-after-ms" || option == "--dump-sprites";

        if( !known ) {
            std::cerr << "error: unknown option '" << option << "'" << std::endl;
            return false;
        }

        if( !has_value ) {
            std::cerr << "error: option " << option << " needs a value" << std::endl;
            return false;
        }

        const char * value = argv[++i];

        if( option == "--type" ) {
            ParticleType type{};

            if( !parseParticleType( value, type ) ) {
                std::cerr << "error: unknown particle type '" << value << "'" << std::endl;
                return false;
            }

            overrides.type = type;
            continue;
        }

        if( option == "--particles" ) {
            int particles = 0;

            if( !parsePositiveInt( value, particles ) ) {
                std::cerr << "error: --particles needs a number greater than zero" << std::endl;
                return false;
            }

            overrides.particles = particles;
            continue;
        }

        if( option == "--speed" ) {
            double speed = 0;

            if( !parsePositiveDouble( value, speed ) ) {
                std::cerr << "error: --speed needs a number greater than zero" << std::endl;
                return false;
            }

            overrides.speed = speed;
            continue;
        }

        if( option == "--scale" ) {
            int scale = 0;

            if( !parsePositiveInt( value, scale ) ) {
                std::cerr << "error: --scale needs a number of one or greater" << std::endl;
                return false;
            }

            overrides.scale = scale;
            continue;
        }

        if( option == "--color" ) {
            std::uint32_t color = 0;

            if( !parseColor( value, color ) ) {
                std::cerr << "error: --color needs six hexadecimal digits (RRGGBB)" << std::endl;
                return false;
            }

            overrides.color = color;
            continue;
        }

        if( option == "--dump-sprites" ) {
            overrides.dump_sprites = value;
            continue;
        }

        if( option == "--quit-after-ms" ) {
            int milliseconds = 0;

            if( !parsePositiveInt( value, milliseconds ) ) {
                std::cerr << "error: --quit-after-ms needs a number greater than zero" << std::endl;
                return false;
            }

            overrides.quit_after_ms = milliseconds;
            continue;
        }

        if( option == "--ignore" ) {
            overrides.ignore_monitors = parseMonitorList( value );
            continue;
        }

        if( option == "--behind-windows" ) {
            bool behind = false;

            if( !parseSwitch( value, behind ) ) {
                std::cerr << "error: --behind-windows needs on or off" << std::endl;
                return false;
            }

            overrides.behind_windows = behind;
            continue;
        }

        if( option == "--lying-snow" ) {
            bool lying = false;

            if( !parseSwitch( value, lying ) ) {
                std::cerr << "error: --lying-snow needs on or off" << std::endl;
                return false;
            }

            overrides.lying_snow = lying;
            continue;
        }

        if( option == "--snow-height" ) {
            double height = 0;

            if( !parsePositiveDouble( value, height ) ) {
                std::cerr << "error: --snow-height needs a number greater than zero" << std::endl;
                return false;
            }

            overrides.snow_height_cm = height;
            continue;
        }

        if( option == "--window-provider" ) {
            std::string provider;

            if( !parseWindowProvider( value, provider ) ) {
                std::cerr << "error: --window-provider needs auto, none, dbus, fifo, sway or hyprland"
                          << std::endl;
                return false;
            }

            overrides.window_provider = provider;
            continue;
        }
    }

    return true;
}

void applyOverrides( Config & config, const ConfigOverrides & overrides )
{
    if( overrides.type )    config.type = *overrides.type;
    if( overrides.particles ) config.particles = *overrides.particles;
    if( overrides.speed )   config.speed = *overrides.speed;
    if( overrides.scale )   config.scale = *overrides.scale;
    if( overrides.color )   config.color = *overrides.color;
    if( overrides.ignore_monitors ) config.ignore_monitors = *overrides.ignore_monitors;
    if( overrides.behind_windows ) config.behind_windows = *overrides.behind_windows;
    if( overrides.lying_snow ) config.lying_snow = *overrides.lying_snow;
    if( overrides.snow_height_cm ) config.snow_height_cm = *overrides.snow_height_cm;
    if( overrides.window_provider ) config.window_provider = *overrides.window_provider;
}
