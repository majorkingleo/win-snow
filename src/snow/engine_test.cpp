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
// Native test for the snow simulation.
// Build and run with scripts/test-engine-linux.sh
#include "snow/engine.h"

#include <cstdlib>
#include <iostream>
#include <string>

namespace {

constexpr int WIDTH = 1920;
constexpr int HEIGHT = 1080;
constexpr double FRAME = 1.0 / 60.0;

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

    std::cerr << "FAIL: " << what << " (expected " << expected
              << ", got " << actual << ")" << std::endl;
    ++g_failures;
}

void checkFlakesInside( const wsn::Engine & engine, const std::string & what )
{
    for( const wsn::Flake & flake : engine.flakes() ) {
        const bool inside = flake.x >= 0.0 && flake.x < WIDTH &&
                            flake.y >= 0.0 && flake.y < HEIGHT;

        if( !inside ) {
            std::cerr << "FAIL: " << what << ": flake at (" << flake.x << ", "
                      << flake.y << ") is outside " << WIDTH << "x" << HEIGHT << std::endl;
            ++g_failures;
            return;
        }
    }
}

wsn::EngineParams makeParams( int particles = 200 )
{
    wsn::EngineParams params;
    params.maxParticles = particles;
    params.patternCount = 7;
    params.scale = 2;
    params.speed = 1.0;

    return params;
}

void testStartsEmpty()
{
    wsn::Engine engine;

    checkEqual( engine.count(), static_cast<std::size_t>( 0 ), "a new engine has no flakes" );
    checkEqual( engine.missing(), static_cast<std::size_t>( 200 ), "default max particles is 200" );

    engine.configure( makeParams( 50 ) );
    checkEqual( engine.missing(), static_cast<std::size_t>( 50 ), "missing reports the free slots" );
}

void testLongRun()
{
    wsn::Engine engine( 1234 );
    engine.configure( makeParams( 200 ) );

    double minSpeed = 1e9;
    double maxSpeed = 0.0;
    double maxDrift = 0.0;
    bool reachedFull = false;

    for( int frame = 0; frame < 1000; ++frame ) {
        engine.update( FRAME, WIDTH, HEIGHT );

        if( engine.count() > 200 ) {
            std::cerr << "FAIL: more flakes than allowed on frame " << frame << std::endl;
            ++g_failures;
            break;
        }

        checkFlakesInside( engine, "frame " + std::to_string( frame ) );

        if( engine.count() == 200 ) {
            reachedFull = true;
        }

        for( const wsn::Flake & flake : engine.flakes() ) {
            minSpeed = (flake.dy < minSpeed) ? flake.dy : minSpeed;
            maxSpeed = (flake.dy > maxSpeed) ? flake.dy : maxSpeed;
            maxDrift = (std::abs( flake.dx ) > maxDrift) ? std::abs( flake.dx ) : maxDrift;
        }

        if( g_failures > 5 ) {
            return;
        }
    }

    // The population saturates and then fluctuates by a few flakes, because
    // one leaves the bottom and one enters at the top in different frames.
    check( reachedFull, "the screen fills up" );
    check( engine.count() >= 190, "the screen stays full" );

    check( minSpeed >= 100.0, "fall speed respects the lower bound" );
    check( maxSpeed <= 300.0, "fall speed respects the upper bound" );
    check( maxDrift <= 30.0, "drift respects the upper bound" );
    check( maxDrift > 0.0, "drift is not always zero" );
    check( minSpeed < maxSpeed, "fall speeds vary between flakes" );
}

void testFlakeFields()
{
    wsn::Engine engine( 99 );
    wsn::EngineParams params = makeParams( 80 );
    params.scale = 3;
    params.patternCount = 7;
    engine.configure( params );

    engine.update( 3.0, WIDTH, HEIGHT );   // clamped, but enough to spawn

    check( engine.count() > 0, "the engine spawns flakes" );

    for( const wsn::Flake & flake : engine.flakes() ) {
        if( flake.sprite < 0 || flake.sprite >= 7 ) {
            std::cerr << "FAIL: sprite id " << flake.sprite << " out of range" << std::endl;
            ++g_failures;
        }

        if( flake.z > 250 ) {
            std::cerr << "FAIL: depth " << int( flake.z ) << " out of range" << std::endl;
            ++g_failures;
        }

        if( flake.scale != 3 ) {
            std::cerr << "FAIL: scale " << flake.scale << " does not come from the params" << std::endl;
            ++g_failures;
        }
    }
}

void testDeterministic()
{
    wsn::Engine a( 4242 );
    wsn::Engine b( 4242 );
    a.configure( makeParams( 100 ) );
    b.configure( makeParams( 100 ) );

    for( int frame = 0; frame < 300; ++frame ) {
        a.update( FRAME, WIDTH, HEIGHT );
        b.update( FRAME, WIDTH, HEIGHT );
    }

    checkEqual( a.count(), b.count(), "same seed produces the same count" );

    for( std::size_t i = 0; i < a.count() && i < b.count(); ++i ) {
        if( a.flakes()[i].x != b.flakes()[i].x || a.flakes()[i].y != b.flakes()[i].y ) {
            std::cerr << "FAIL: same seed diverges at flake " << i << std::endl;
            ++g_failures;
            break;
        }
    }
}

void testFrameRateIndependence()
{
    wsn::Engine fast( 7 );
    wsn::Engine slow( 7 );
    fast.configure( makeParams( 150 ) );
    slow.configure( makeParams( 150 ) );

    for( int i = 0; i < 600; ++i ) {          // 10 s at 60 fps
        fast.update( 1.0 / 60.0, WIDTH, HEIGHT );
    }

    for( int i = 0; i < 300; ++i ) {          // 10 s at 30 fps
        slow.update( 1.0 / 30.0, WIDTH, HEIGHT );
    }

    const long difference = static_cast<long>( fast.count() ) - static_cast<long>( slow.count() );

    check( difference >= -2 && difference <= 2,
           "the fill rate does not depend on the frame rate (60 fps: "
           + std::to_string( fast.count() ) + ", 30 fps: "
           + std::to_string( slow.count() ) + ")" );
}

void testHugeStepIsClamped()
{
    wsn::Engine engine( 5 );
    engine.configure( makeParams( 50 ) );

    engine.update( 5.0, WIDTH, HEIGHT );      // clamped to 0.1 s

    checkFlakesInside( engine, "after a five second step" );
}

void testEmptyArea()
{
    wsn::Engine engine( 6 );
    engine.configure( makeParams( 20 ) );

    engine.update( 1.0, 0, 0 );

    checkEqual( engine.count(), static_cast<std::size_t>( 0 ), "no flakes in a zero sized area" );
}

void testReset()
{
    wsn::Engine engine( 8 );
    engine.configure( makeParams( 60 ) );

    for( int i = 0; i < 300; ++i ) {
        engine.update( FRAME, WIDTH, HEIGHT );
    }

    check( engine.count() > 0, "flakes exist before the reset" );

    engine.reset();

    checkEqual( engine.count(), static_cast<std::size_t>( 0 ), "reset clears the screen" );
    checkEqual( engine.missing(), static_cast<std::size_t>( 60 ), "reset frees every slot" );
}

void testConfigureShrinks()
{
    wsn::Engine engine( 9 );
    engine.configure( makeParams( 100 ) );

    for( int i = 0; i < 300; ++i ) {
        engine.update( FRAME, WIDTH, HEIGHT );
    }

    check( engine.count() > 60, "the engine filled more than the new limit" );

    engine.configure( makeParams( 40 ) );

    check( engine.count() <= 40, "lowering the limit drops the surplus flakes" );
}

void testZeroParticles()
{
    wsn::Engine engine( 10 );
    engine.configure( makeParams( 0 ) );

    for( int i = 0; i < 100; ++i ) {
        engine.update( FRAME, WIDTH, HEIGHT );
    }

    checkEqual( engine.count(), static_cast<std::size_t>( 0 ), "a zero limit spawns nothing" );
}

} // namespace

int main()
{
    testStartsEmpty();
    testLongRun();
    testFlakeFields();
    testDeterministic();
    testFrameRateIndependence();
    testHugeStepIsClamped();
    testEmptyArea();
    testReset();
    testConfigureShrinks();
    testZeroParticles();

    if( g_failures > 0 ) {
        std::cerr << g_failures << " check(s) failed" << std::endl;
        return EXIT_FAILURE;
    }

    std::cout << "engine tests: all checks passed" << std::endl;
    return EXIT_SUCCESS;
}
