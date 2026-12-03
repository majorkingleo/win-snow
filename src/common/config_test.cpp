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
// Native test for the platform independent configuration layer.
// Build and run with scripts/test-engine-linux.sh
#include "config.h"
#include "snow/particle.h"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void check( bool condition, const std::string & what )
{
    if( condition ) {
        return;
    }

    std::cerr << "FAIL: " << what << std::endl;
    ++g_failures;
}

template <class T>
void checkEqual( const T & actual, const T & expected, const std::string & what )
{
    if( actual == expected ) {
        return;
    }

    std::cerr << "FAIL: " << what << " (expected '" << expected
              << "', got '" << actual << "')" << std::endl;
    ++g_failures;
}

std::vector<std::string> makeArgs( std::initializer_list<const char *> args )
{
    std::vector<std::string> storage;

    for( const char * arg : args ) {
        storage.push_back( arg );
    }

    return storage;
}

ConfigOverrides runParseArgs( std::initializer_list<const char *> args, bool & ok )
{
    std::vector<std::string> storage = makeArgs( args );
    std::vector<char *> argv;

    for( auto & arg : storage ) {
        argv.push_back( arg.data() );
    }

    ConfigOverrides overrides;
    ok = parseArgs( static_cast<int>( argv.size() ), argv.data(), overrides );
    return overrides;
}

void testParticleType()
{
    ParticleType type{};

    check( parseParticleType( "snow", type ) && type == ParticleType::Snow, "parse snown" ) ;
    check( parseParticleType( "RAIN", type ) && type == ParticleType::Rain, "parse RAIN" );
    check( parseParticleType( "Rain", type ) && type == ParticleType::Rain, "parse Rain" );
    check( !parseParticleType( "hail", type ), "reject hail" );
    check( std::string( particleTypeName( ParticleType::Rain ) ) == "rain", "name rain" );
}

void testColor()
{
    std::uint32_t color = 0;

    check( parseColor( "AACCFF", color ) && color == 0x00AACCFF, "parse AACCFF" );
    check( parseColor( "aaccff", color ) && color == 0x00AACCFF, "parse lowercase" );
    check( !parseColor( "12345", color ), "reject five digits" );
    check( !parseColor( "1234567", color ), "reject seven digits" );
    check( !parseColor( "GGGGGG", color ), "reject non hex" );
    checkEqual( formatColor( 0x00102030 ), std::string( "102030" ), "format 102030" );
}

void testMonitorList()
{
    const std::vector<std::string> monitors = parseMonitorList( " DP-1, HDMI-A-1 ,, " );

    checkEqual( monitors.size(), static_cast<std::size_t>( 2 ), "monitor count" );
    checkEqual( monitors.at( 0 ), std::string( "DP-1" ), "first monitor" );
    checkEqual( monitors.at( 1 ), std::string( "HDMI-A-1" ), "second monitor" );
    checkEqual( joinMonitorList( monitors ), std::string( "DP-1,HDMI-A-1" ), "join monitors" );
    check( parseMonitorList( "" ).empty(), "empty monitor list" );
}

void testParseArgs()
{
    bool ok = false;

    ConfigOverrides overrides = runParseArgs( { "wsnow" }, ok );
    check( ok, "empty command line parses" );
    check( overrides.empty(), "empty command line sets no override" );

    overrides = runParseArgs( { "wsnow", "--type", "rain", "--particles", "50",
                                "--speed", "1.5", "--scale", "3",
                                "--color", "AABBCC", "--ignore", "DP-1,HDMI-A-1" }, ok );
    check( ok, "full command line parses" );
    check( overrides.type && *overrides.type == ParticleType::Rain, "type override" );
    check( overrides.particles && *overrides.particles == 50, "particles override" );
    check( overrides.speed && *overrides.speed == 1.5, "speed override" );
    check( overrides.scale && *overrides.scale == 3, "scale override" );
    check( overrides.color && *overrides.color == 0x00AABBCC, "color override" );
    check( overrides.ignore_monitors && overrides.ignore_monitors->size() == 2, "ignore override" );

    runParseArgs( { "wsnow", "--type", "hail" }, ok );
    check( !ok, "reject unknown type" );

    overrides = runParseArgs( { "wsnow", "--behind-windows", "on" }, ok );
    check( ok && overrides.behind_windows && *overrides.behind_windows, "behind-windows on" );

    overrides = runParseArgs( { "wsnow", "--behind-windows", "off" }, ok );
    check( ok && overrides.behind_windows && !*overrides.behind_windows, "behind-windows off" );

    runParseArgs( { "wsnow", "--behind-windows", "maybe" }, ok );
    check( !ok, "reject unknown behind-windows value" );

    overrides = runParseArgs( { "wsnow", "--lying-snow", "off" }, ok );
    check( ok && overrides.lying_snow && !*overrides.lying_snow, "lying-snow off" );

    overrides = runParseArgs( { "wsnow", "--lying-snow", "on" }, ok );
    check( ok && overrides.lying_snow && *overrides.lying_snow, "lying-snow on" );

    runParseArgs( { "wsnow", "--lying-snow", "maybe" }, ok );
    check( !ok, "reject unknown lying-snow value" );

    overrides = runParseArgs( { "wsnow", "--snow-height", "1.5" }, ok );
    check( ok && overrides.snow_height_cm && *overrides.snow_height_cm == 1.5, "snow-height override" );

    runParseArgs( { "wsnow", "--snow-height", "0" }, ok );
    check( !ok, "reject zero snow height" );

    runParseArgs( { "wsnow", "--particles", "0" }, ok );
    check( !ok, "reject zero particles" );

    runParseArgs( { "wsnow", "--speed", "-1" }, ok );
    check( !ok, "reject negative speed" );

    runParseArgs( { "wsnow", "--scale", "nope" }, ok );
    check( !ok, "reject non numeric scale" );

    runParseArgs( { "wsnow", "--color", "12345" }, ok );
    check( !ok, "reject short color" );

    runParseArgs( { "wsnow", "--nonsense" }, ok );
    check( !ok, "reject unknown option" );

    runParseArgs( { "wsnow", "--particles" }, ok );
    check( !ok, "reject option without value" );

    runParseArgs( { "wsnow", "--help" }, ok );
    check( !ok, "help is not a run" );
}

void testApplyOverrides()
{
    Config config;
    ConfigOverrides overrides;

    overrides.particles = 42;
    overrides.color = 0x00112233;

    applyOverrides( config, overrides );

    checkEqual( config.particles, 42, "particles applied" );
    check( config.color == 0x00112233, "color applied" );
    checkEqual( config.scale, 1, "untouched scale keeps default" );
    check( config.type == ParticleType::Snow, "untouched type keeps default" );
}

void testConfigRoundTrip()
{
    namespace fs = std::filesystem;

    const fs::path directory = fs::temp_directory_path() / "winsnow-config-test";
    const fs::path file = directory / "config.ini";

    fs::remove_all( directory );

    Config saved;
    saved.type = ParticleType::Rain;
    saved.particles = 77;
    saved.speed = 2.5;
    saved.scale = 4;
    saved.color = 0x00123456;
    saved.ignore_monitors = { "DP-1", "HDMI-A-1" };
    saved.behind_windows = false;
    saved.lying_snow = false;
    saved.snow_height_cm = 1.5;

    check( saveConfig( saved, file.string() ), "saveConfig succeeds" );
    check( fs::exists( file ), "config file exists after save" );

    Config loaded;
    loaded.particles = -1;

    check( loadConfig( loaded, file.string() ), "loadConfig succeeds" );

    check( loaded.type == ParticleType::Rain, "round trip type" );
    checkEqual( loaded.particles, 77, "round trip particles" );
    checkEqual( loaded.speed, 2.5, "round trip speed" );
    checkEqual( loaded.scale, 4, "round trip scale" );
    check( loaded.color == 0x00123456, "round trip color" );
    checkEqual( loaded.ignore_monitors.size(), static_cast<std::size_t>( 2 ), "round trip monitors" );
    checkEqual( loaded.ignore_monitors.at( 0 ), std::string( "DP-1" ), "round trip monitor name" );
    check( !loaded.behind_windows, "round trip behind windows" );
    check( !loaded.lying_snow, "round trip lying snow" );
    checkEqual( loaded.snow_height_cm, 1.5, "round trip snow height" );

    // A missing file is created with the defaults.
    const fs::path fresh = directory / "fresh.ini";
    Config defaults;

    check( loadConfig( defaults, fresh.string() ), "loadConfig creates missing file" );
    check( fs::exists( fresh ), "fresh config file exists" );
    checkEqual( defaults.particles, 200, "default particles" );
    check( defaults.type == ParticleType::Snow, "default type" );
    check( defaults.color == 0x00FFFFFF, "default color" );
    checkEqual( defaults.speed, 1.0, "default speed" );
    check( defaults.behind_windows, "behind windows is on by default" );
    check( defaults.lying_snow, "lying snow is on by default" );
    checkEqual( defaults.snow_height_cm, 3.0, "snow height defaults to 3 cm" );

    fs::remove_all( directory );
}

void testParticleDefaults()
{
    const wsn::Flake flake;
    checkEqual( flake.scale, 1, "flake default scale" );
    checkEqual( flake.sprite, 0, "flake default sprite" );

    const wsn::RainDrop drop;
    checkEqual( drop.length, 6, "raindrop default length" );
    checkEqual( drop.dy, 0.0, "raindrop default fall speed" );
}

} // namespace

int main()
{
    testParticleType();
    testColor();
    testMonitorList();
    testParseArgs();
    testApplyOverrides();
    testConfigRoundTrip();
    testParticleDefaults();

    if( g_failures > 0 ) {
        std::cerr << g_failures << " check(s) failed" << std::endl;
        return EXIT_FAILURE;
    }

    std::cout << "config tests: all checks passed" << std::endl;
    return EXIT_SUCCESS;
}
