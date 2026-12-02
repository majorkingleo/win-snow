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
// Native test for the rain simulation and its renderer.
// Build and run with scripts/test-engine-linux.sh
#include "snow/rain.h"
#include "snow/renderer.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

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

wsn::RainParams makeParams( int particles = 400 )
{
    wsn::RainParams params;
    params.maxParticles = particles;
    params.speed = 1.0;

    return params;
}

void checkDropsInside( const wsn::RainEngine & engine, const std::string & what )
{
    for( const wsn::RainDrop & drop : engine.drops() ) {
        const bool inside = drop.x >= 0.0 && drop.x < WIDTH &&
                            drop.y >= 0.0 && drop.y < HEIGHT;

        if( !inside ) {
            std::cerr << "FAIL: " << what << ": drop at (" << drop.x << ", "
                      << drop.y << ") is outside " << WIDTH << "x" << HEIGHT << std::endl;
            ++g_failures;
            return;
        }
    }
}

void testLongRun()
{
    wsn::RainEngine engine( 2025 );
    engine.configure( makeParams( 400 ) );

    double minSpeed = 1e9;
    double maxSpeed = 0.0;
    double maxSlant = 0.0;
    int minLength = 1000;
    int maxLength = 0;
    bool reachedFull = false;

    for( int frame = 0; frame < 600; ++frame ) {
        engine.update( FRAME, WIDTH, HEIGHT );

        if( engine.count() > 400 ) {
            std::cerr << "FAIL: more drops than allowed on frame " << frame << std::endl;
            ++g_failures;
            break;
        }

        checkDropsInside( engine, "frame " + std::to_string( frame ) );

        if( engine.count() == 400 ) {
            reachedFull = true;
        }

        for( const wsn::RainDrop & drop : engine.drops() ) {
            minSpeed = (drop.dy < minSpeed) ? drop.dy : minSpeed;
            maxSpeed = (drop.dy > maxSpeed) ? drop.dy : maxSpeed;
            maxSlant = (std::abs( drop.dx ) > maxSlant) ? std::abs( drop.dx ) : maxSlant;
            minLength = (drop.length < minLength) ? drop.length : minLength;
            maxLength = (drop.length > maxLength) ? drop.length : maxLength;
        }

        if( g_failures > 5 ) {
            return;
        }
    }

    check( reachedFull, "the rain fills the screen" );
    checkEqual( engine.count(), static_cast<std::size_t>( 400 ), "the rain stays full" );
    checkEqual( engine.missing(), static_cast<std::size_t>( 0 ), "nothing is missing once full" );

    check( minSpeed >= 700.0, "rain speed respects the lower bound" );
    check( maxSpeed <= 1100.0, "rain speed respects the upper bound" );
    check( maxSlant <= 80.0, "slant respects the upper bound" );
    check( minLength >= 8, "drop length respects the lower bound" );
    check( maxLength <= 20, "drop length respects the upper bound" );
    check( minLength < maxLength, "drop lengths vary" );
}

void testDeterministic()
{
    wsn::RainEngine a( 77 );
    wsn::RainEngine b( 77 );
    a.configure( makeParams( 200 ) );
    b.configure( makeParams( 200 ) );

    for( int frame = 0; frame < 200; ++frame ) {
        a.update( FRAME, WIDTH, HEIGHT );
        b.update( FRAME, WIDTH, HEIGHT );
    }

    checkEqual( a.count(), b.count(), "same seed produces the same count" );

    for( std::size_t i = 0; i < a.count() && i < b.count(); ++i ) {
        if( a.drops()[i].x != b.drops()[i].x || a.drops()[i].y != b.drops()[i].y ) {
            std::cerr << "FAIL: same seed diverges at drop " << i << std::endl;
            ++g_failures;
            break;
        }
    }
}

void testHugeStepIsClamped()
{
    wsn::RainEngine engine( 5 );
    engine.configure( makeParams( 50 ) );

    engine.update( 5.0, WIDTH, HEIGHT );

    checkDropsInside( engine, "after a five second step" );
}

void testResetAndZero()
{
    wsn::RainEngine engine( 8 );
    engine.configure( makeParams( 100 ) );

    for( int i = 0; i < 200; ++i ) {
        engine.update( FRAME, WIDTH, HEIGHT );
    }

    check( engine.count() > 0, "drops exist before the reset" );

    engine.reset();
    checkEqual( engine.count(), static_cast<std::size_t>( 0 ), "reset clears the rain" );

    wsn::RainEngine empty( 9 );
    empty.configure( makeParams( 0 ) );

    for( int i = 0; i < 60; ++i ) {
        empty.update( FRAME, WIDTH, HEIGHT );
    }

    checkEqual( empty.count(), static_cast<std::size_t>( 0 ), "a zero limit spawns nothing" );
}

void testDrawLine()
{
    std::vector<std::uint32_t> buffer( 8 * 8, 0u );

    wsn::drawLine( buffer.data(), 8, 8, 0, 0, 7, 0, 0xFFFFFFFFu );

    for( int x = 0; x < 8; ++x ) {
        checkEqual( buffer[x], 0xFFFFFFFFu, "horizontal line covers row 0" );
    }

    checkEqual( buffer[8], 0u, "the line does not bleed into the next row" );

    // A line that starts and ends outside the buffer must not write anything
    // outside it and must not crash.
    std::vector<std::uint32_t> outside( 4 * 4, 0u );
    wsn::drawLine( outside.data(), 4, 4, -10, -10, -5, -5, 0xFFFFFFFFu );

    for( const std::uint32_t pixel : outside ) {
        checkEqual( pixel, 0u, "a line outside the buffer changes nothing" );
    }
}

void testRenderRain()
{
    const int width = 320;
    const int height = 200;

    // The engine works in the same pixel space as the buffer it is drawn into.
    wsn::RainEngine engine( 4242 );
    engine.configure( makeParams( 200 ) );

    for( int i = 0; i < 180; ++i ) {
        engine.update( FRAME, width, height );
    }

    check( engine.count() > 0, "the rain engine has drops to draw" );

    std::vector<std::uint32_t> buffer( static_cast<std::size_t>( width ) * static_cast<std::size_t>( height ), 0xFFFFFFFFu );

    wsn::renderRain( engine, buffer.data(), width, height, 0xFFFFFF );

    std::size_t visible = 0;

    for( const std::uint32_t pixel : buffer ) {
        if( (pixel >> 24) != 0u ) {
            ++visible;
        }

        const std::uint32_t alpha = (pixel >> 24) & 0xFF;

        if( ((pixel >> 16) & 0xFF) > alpha ||
            ((pixel >> 8) & 0xFF) > alpha ||
            (pixel & 0xFF) > alpha ) {
            std::cerr << "FAIL: rain pixel is not premultiplied" << std::endl;
            ++g_failures;
            break;
        }
    }

    check( visible > 0, "the rendered rain frame is not empty" );
    check( visible < buffer.size(), "the rendered rain frame still has transparent pixels" );

    std::cout << "  rendered " << engine.count() << " drops into " << width << "x" << height
              << ", " << visible << " visible pixels" << std::endl;

    // Rendering twice must produce the same frame, i.e. it starts from clear.
    std::vector<std::uint32_t> again( buffer.size(), 0u );
    wsn::renderRain( engine, again.data(), width, height, 0xFFFFFF );

    check( buffer == again, "rendering the rain twice gives the same frame" );
}

} // namespace

int main()
{
    testLongRun();
    testDeterministic();
    testHugeStepIsClamped();
    testResetAndZero();
    testDrawLine();
    testRenderRain();

    if( g_failures > 0 ) {
        std::cerr << g_failures << " check(s) failed" << std::endl;
        return EXIT_FAILURE;
    }

    std::cout << "rain tests: all checks passed" << std::endl;
    return EXIT_SUCCESS;
}
