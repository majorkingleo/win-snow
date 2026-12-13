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
// Native test for the snow piles on windows and on the floor.
// Build and run with scripts/test-engine-linux.sh
#include "snow/engine.h"
#include "snow/pile.h"
#include "snow/renderer.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {

constexpr int WIDTH = 800;
constexpr int HEIGHT = 600;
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

wsn::WindowRect window( std::uintptr_t id, int left, int top, int right, int bottom )
{
    wsn::WindowRect rect;
    rect.id = id;
    rect.left = left;
    rect.top = top;
    rect.right = right;
    rect.bottom = bottom;

    return rect;
}

const wsn::Ledge * findLedge( const std::vector<wsn::Ledge> & ledges, std::uintptr_t id )
{
    for( const wsn::Ledge & ledge : ledges ) {
        if( ledge.id == id ) {
            return &ledge;
        }
    }

    return nullptr;
}

void testSubtractSpans()
{
    using wsn::Span;

    checkEqual( wsn::subtractSpans( 0, 10, {} ).size(), static_cast<std::size_t>( 1 ), "no blockers keep the span" );

    const std::vector<Span> middle = wsn::subtractSpans( 0, 100, { {40, 60} } );
    check( middle == std::vector<Span>( { {0, 40}, {60, 100} } ), "a blocker in the middle splits the span" );

    const std::vector<Span> overlap = wsn::subtractSpans( 0, 100, { {50, 70}, {30, 55}, {-10, 5} } );
    check( overlap == std::vector<Span>( { {5, 30}, {70, 100} } ), "overlapping blockers merge" );

    check( wsn::subtractSpans( 10, 20, { {0, 30} } ).empty(), "a covering blocker leaves nothing" );
}

void testLedgesOnTop()
{
    // A window above a lower one, which is partly covered by it.
    const std::vector<wsn::WindowRect> windows = {
        window( 1, 100, 100, 300, 300 ),
        window( 2, 200, 200, 500, 400 ),
    };

    const std::vector<wsn::Ledge> ledges = wsn::buildLedges( windows, WIDTH, HEIGHT, false );

    const wsn::Ledge * upper = findLedge( ledges, 1 );
    const wsn::Ledge * lower = findLedge( ledges, 2 );
    const wsn::Ledge * floor = findLedge( ledges, 0 );

    check( upper != nullptr && lower != nullptr && floor != nullptr, "a ledge per window and the floor" );

    if( upper == nullptr || lower == nullptr || floor == nullptr ) {
        return;
    }

    checkEqual( upper->y, 100, "the ledge sits on the top edge" );
    checkEqual( upper->visible.size(), static_cast<std::size_t>( 1 ), "the topmost window is fully visible" );
    checkEqual( floor->y, HEIGHT, "the floor is the bottom of the layer" );

    // Window 1 is above window 2 and covers the row over window 2's top edge
    // from 100 to 300, so only the rest of that ledge is visible.
    check( lower->visible == std::vector<wsn::Span>( { {300, 500} } ), "the window above hides part of the ledge below" );
}

void testLedgesBehind()
{
    // Under the windows every ledge stays whole: the compositor hides the part
    // a window covers, row by row, so a drift continues behind a window that
    // overlaps it instead of ending in a vertical wall at its edge.
    const std::vector<wsn::WindowRect> windows = {
        window( 1, 100, 250, 300, 350 ),
        window( 2, 200, 100, 500, 400 ),
    };

    const std::vector<wsn::Ledge> ledges = wsn::buildLedges( windows, WIDTH, HEIGHT, true );

    const wsn::Ledge * upper = findLedge( ledges, 1 );
    const wsn::Ledge * lower = findLedge( ledges, 2 );
    const wsn::Ledge * floor = findLedge( ledges, 0 );

    check( upper != nullptr && lower != nullptr && floor != nullptr,
           "every window keeps its ledge and the floor stays" );

    if( upper == nullptr || lower == nullptr || floor == nullptr ) {
        return;
    }

    check( upper->visible == std::vector<wsn::Span>( { {100, 300} } ),
           "a window below does not cut the pile behind it" );
    check( lower->visible == std::vector<wsn::Span>( { {200, 500} } ),
           "a window above does not cut the pile behind it either" );
    check( floor->visible == std::vector<wsn::Span>( { {0, WIDTH} } ), "the floor spans the layer" );

    // Both windows reach the bottom: the floor ledge stays, a window only hides
    // its own part of it.
    const std::vector<wsn::WindowRect> tall = { window( 3, 0, 100, WIDTH, HEIGHT ) };
    const std::vector<wsn::Ledge> covered = wsn::buildLedges( tall, WIDTH, HEIGHT, true );

    check( findLedge( covered, 0 ) != nullptr, "a maximized window leaves the floor ledge" );
}

void testSnowBehindAnOverlappingWindow()
{
    // Window 1 is in front and covers the top edge of window 2 from 200 to 400.
    const std::vector<wsn::WindowRect> windows = {
        window( 1, 100, 100, 400, 500 ),
        window( 2, 200, 300, 700, 600 ),
    };

    wsn::Piles behind;
    behind.configure( true, 1 );
    behind.setLedges( wsn::buildLedges( windows, WIDTH, HEIGHT, true ), &windows );

    std::size_t index = 0;

    for( std::size_t i = 0; i < behind.ledgeCount(); ++i ) {
        if( behind.ledge( i ).id == 2 ) {
            index = i;
        }
    }

    // x = 250 lies behind window 1.
    for( int i = 0; i < 200; ++i ) {
        behind.land( 250.0, 298.0, 250.0, 301.0 );
    }

    check( behind.height( index, 250 ) > 0.0f,
           "under the windows snow also lands where another window covers the ledge" );

    // On top of the windows the covering window keeps the snow off that part.
    wsn::Piles ontop;
    ontop.configure( true, 1 );
    ontop.setLedges( wsn::buildLedges( windows, WIDTH, HEIGHT, false ), &windows );

    index = 0;

    for( std::size_t i = 0; i < ontop.ledgeCount(); ++i ) {
        if( ontop.ledge( i ).id == 2 ) {
            index = i;
        }
    }

    for( int i = 0; i < 200; ++i ) {
        ontop.land( 250.0, 298.0, 250.0, 301.0 );
    }

    checkEqual( ontop.height( index, 250 ), 0.0f,
                "above the windows the covering window keeps the ledge clear" );
}

void testLedgesSkipped()
{
    const std::vector<wsn::WindowRect> windows = {
        window( 1, 0, 0, WIDTH, HEIGHT ),           // maximized: no room above
        window( 2, 10, 50, 14, 90 ),                // too narrow
        window( 3, 100, HEIGHT + 5, 300, HEIGHT + 50 ),     // below the layer
    };

    const std::vector<wsn::Ledge> ledges = wsn::buildLedges( windows, WIDTH, HEIGHT, false );

    checkEqual( ledges.size(), static_cast<std::size_t>( 1 ), "only the floor is left" );
}

void testLanding()
{
    wsn::Piles piles;
    piles.configure( true, 1 );
    piles.setLedges( wsn::buildLedges( { window( 7, 100, 200, 300, 400 ) }, WIDTH, HEIGHT, false ) );

    check( !piles.land( 150.0, 190.0, 150.0, 195.0 ), "a flake above the surface keeps falling" );
    check( piles.land( 150.0, 198.0, 150.0, 201.0 ), "a flake crossing the top edge lands" );
    check( !piles.land( 50.0, 198.0, 50.0, 201.0 ), "a flake beside the window does not land" );
    check( !piles.land( 150.0, 250.0, 150.0, 255.0 ), "a flake already inside does not land" );

    std::size_t windowIndex = 0;

    for( std::size_t i = 0; i < piles.ledgeCount(); ++i ) {
        if( piles.ledge( i ).id == 7 ) {
            windowIndex = i;
        }
    }

    float total = 0.0f;

    for( int x = 100; x < 300; ++x ) {
        total += piles.height( windowIndex, x );
    }

    check( total > 0.0f, "the landed flake raised the pile" );
}

void testPileFollowsWindow()
{
    wsn::Piles piles;
    piles.configure( true, 1 );
    piles.setLedges( wsn::buildLedges( { window( 7, 100, 200, 300, 400 ) }, WIDTH, HEIGHT, false ) );

    for( int i = 0; i < 20; ++i ) {
        piles.land( 150.0, 198.0, 150.0, 201.0 );
    }

    // A window that only gets a new size on its right keeps its snow.
    piles.setLedges( wsn::buildLedges( { window( 7, 100, 200, 320, 400 ) }, WIDTH, HEIGHT, false ) );
    check( piles.takeReleased().empty(), "a window that stays does not shake its snow off" );

    std::size_t windowIndex = 0;

    for( std::size_t i = 0; i < piles.ledgeCount(); ++i ) {
        if( piles.ledge( i ).id == 7 ) {
            windowIndex = i;
        }
    }

    check( piles.height( windowIndex, 150 ) > 0.0f, "the pile stays on a window that does not move" );

    // The window closes: its snow is gone.
    piles.setLedges( wsn::buildLedges( {}, WIDTH, HEIGHT, false ) );
    checkEqual( piles.ledgeCount(), static_cast<std::size_t>( 1 ), "only the floor remains" );
}

void testClosedWindowFlushesSnow()
{
    wsn::Piles piles;
    piles.configure( true, 1, 40.0 );

    const std::vector<wsn::WindowRect> both = {
        window( 7, 100, 300, 700, 500 ),
        window( 8, 100, 50, 400, 200 ),
    };

    piles.setLedges( wsn::buildLedges( both, WIDTH, HEIGHT, false ), &both );

    for( int round = 0; round < 10; ++round ) {
        for( int x = 100; x < 700; ++x ) {
            for( int i = 0; i < 40; ++i ) {
                piles.land( x, 290.0, x, 301.0 );
                piles.land( x, 40.0, x, 51.0 );
            }
        }
    }

    // Same windows again: nothing is shaken off.
    piles.setLedges( wsn::buildLedges( both, WIDTH, HEIGHT, false ), &both );
    check( piles.takeReleased().empty(), "windows that stay keep their snow" );

    // Window 7 is closed.
    const std::vector<wsn::WindowRect> rest = { window( 8, 100, 50, 400, 200 ) };
    piles.setLedges( wsn::buildLedges( rest, WIDTH, HEIGHT, false ), &rest );

    const std::vector<wsn::SnowRelease> released = piles.takeReleased();

    bool onClosed = !released.empty();

    for( const wsn::SnowRelease & bit : released ) {
        onClosed = onClosed && bit.y == 300.0;
    }

    check( onClosed, "a closed window flushes its snow, and only its own" );

    // A window that only gets covered does not flush; its ledge just goes.
    const std::vector<wsn::WindowRect> covered = {
        window( 9, 0, 0, WIDTH, HEIGHT ),
        window( 8, 100, 50, 400, 200 ),
    };
    piles.setLedges( wsn::buildLedges( covered, WIDTH, HEIGHT, false ), &covered );
    check( piles.takeReleased().empty(), "a covered window does not flush" );
}

void testDropAllClearsEverything()
{
    wsn::Piles piles;
    piles.configure( true, 1, 40.0 );

    const std::vector<wsn::WindowRect> windows = { window( 7, 100, 300, 700, 500 ) };
    piles.setLedges( wsn::buildLedges( windows, WIDTH, HEIGHT, false ), &windows );

    for( int round = 0; round < 10; ++round ) {
        for( int x = 0; x < WIDTH; ++x ) {
            for( int i = 0; i < 40; ++i ) {
                piles.land( x, 290.0, x, 301.0 );
                piles.land( x, 590.0, x, 601.0 );
            }
        }
    }

    // Another desktop: the snow goes without flying off, even when the windows
    // of the old desktop are gone at the next scan.
    piles.dropAll();

    const std::vector<wsn::WindowRect> none;
    piles.setLedges( wsn::buildLedges( none, WIDTH, HEIGHT, false ), &none );
    check( piles.takeReleased().empty(), "nothing flies off after the desktop changed" );

    float total = 0.0f;

    for( std::size_t i = 0; i < piles.ledgeCount(); ++i ) {
        for( int x = 0; x < WIDTH; ++x ) {
            total += piles.height( i, x );
        }
    }

    checkEqual( total, 0.0f, "the floor is clean after the desktop changed" );
}

void testMovedWindowShakesSnowOff()
{
    wsn::Piles piles;
    piles.configure( true, 1, 40.0 );
    piles.setLedges( wsn::buildLedges( { window( 7, 100, 300, 700, 500 ) }, WIDTH, HEIGHT, false ) );

    for( int round = 0; round < 10; ++round ) {
        for( int x = 100; x < 700; ++x ) {
            for( int i = 0; i < 40; ++i ) {
                piles.land( x, 290.0, x, 301.0 );
            }
        }
    }

    // The window moves 50 pixels right and 30 down.
    piles.setLedges( wsn::buildLedges( { window( 7, 150, 330, 750, 530 ) }, WIDTH, HEIGHT, false ) );

    const std::vector<wsn::SnowRelease> released = piles.takeReleased();

    check( released.size() > 50, "a moved window shakes snow off" );
    check( piles.takeReleased().empty(), "the released snow is handed out once" );

    bool sane = true;

    for( const wsn::SnowRelease & bit : released ) {
        sane = sane && bit.x >= 100.0 && bit.x < 700.0 && bit.y == 300.0 && bit.height > 0.0 &&
               bit.moveX == 50.0 && bit.moveY == 30.0;
    }

    check( sane, "released snow starts on the old pile and knows how the window moved" );

    std::size_t windowIndex = 0;

    for( std::size_t i = 0; i < piles.ledgeCount(); ++i ) {
        if( piles.ledge( i ).id == 7 ) {
            windowIndex = i;
        }
    }

    float total = 0.0f;

    for( int x = 150; x < 750; ++x ) {
        total += piles.height( windowIndex, x );
    }

    checkEqual( total, 0.0f, "the moved window starts without snow" );

    // The flakes fly and, once the turbulence is over, fall again.
    wsn::Engine engine( 5 );
    wsn::EngineParams params;
    params.maxParticles = 100;
    params.patternCount = 7;
    params.lyingSnow = true;
    engine.configure( params );
    engine.piles().setLedges( wsn::buildLedges( { window( 7, 100, 300, 700, 500 ) }, WIDTH, HEIGHT, false ) );

    for( int round = 0; round < 10; ++round ) {
        for( int x = 100; x < 700; ++x ) {
            for( int i = 0; i < 40; ++i ) {
                engine.piles().land( x, 290.0, x, 301.0 );
            }
        }
    }

    engine.piles().setLedges( wsn::buildLedges( { window( 7, 150, 330, 750, 530 ) }, WIDTH, HEIGHT, false ) );
    engine.update( FRAME, WIDTH, HEIGHT );

    std::size_t flying = 0;
    double fastest = 0.0;

    for( const wsn::Flake & flake : engine.flakes() ) {
        if( flake.life > 0.0 ) {
            ++flying;
            fastest = std::max( fastest, std::hypot( flake.dx, flake.dy ) );
        }
    }

    check( flying > 50, "the engine turns shaken off snow into flying flakes" );
    check( fastest > 150.0, "the flakes are pushed away" );

    for( int i = 0; i < 60 * 8; ++i ) {
        engine.update( FRAME, WIDTH, HEIGHT );
    }

    flying = 0;

    for( const wsn::Flake & flake : engine.flakes() ) {
        if( flake.life > 0.0 ) {
            ++flying;
        }
    }

    checkEqual( flying, static_cast<std::size_t>( 0 ), "the turbulence is over after a few seconds" );
    checkEqual( engine.count(), static_cast<std::size_t>( 100 ), "the extra flakes are gone again" );
}

void testPileIsCapped()
{
    wsn::Piles piles;
    piles.configure( true, 1 );
    piles.setLedges( wsn::buildLedges( { window( 7, 100, 200, 300, 400 ) }, WIDTH, HEIGHT, false ) );

    for( int i = 0; i < 20000; ++i ) {
        piles.land( 200.0, 150.0, 200.0, 201.0 );
    }

    std::size_t windowIndex = 0;

    for( std::size_t i = 0; i < piles.ledgeCount(); ++i ) {
        if( piles.ledge( i ).id == 7 ) {
            windowIndex = i;
        }
    }

    float highest = 0.0f;

    for( int x = 100; x < 300; ++x ) {
        highest = std::max( highest, piles.height( windowIndex, x ) );
    }

    check( highest <= 8.001f, "a pile stops growing at its limit" );
    check( highest >= 7.0f, "a pile reaches its limit" );
    check( piles.height( windowIndex, 100 ) <= 1.001f, "the pile tapers off at the end of the ledge" );
}

void testCornersStayFree()
{
    wsn::Piles piles;
    piles.configure( true, 1, 40.0 );
    piles.setLedges( wsn::buildLedges( { window( 7, 100, 300, 700, 500 ) }, WIDTH, HEIGHT, false ) );

    // Fill the whole ledge, including the corners.
    for( int round = 0; round < 40; ++round ) {
        for( int x = 100; x < 700; ++x ) {
            for( int i = 0; i < 80; ++i ) {
                piles.land( x, 290.0, x, 301.0 );
            }
        }
    }

    std::size_t windowIndex = 0;

    for( std::size_t i = 0; i < piles.ledgeCount(); ++i ) {
        if( piles.ledge( i ).id == 7 ) {
            windowIndex = i;
        }
    }

    // The corners are free for at least the minimum inset on both sides.
    for( int offset = 0; offset < 10; ++offset ) {
        checkEqual( piles.height( windowIndex, 100 + offset ), 0.0f, "left corner is free" );
        checkEqual( piles.height( windowIndex, 699 - offset ), 0.0f, "right corner is free" );
    }

    float highest = 0.0f;
    float previous = 0.0f;
    float biggestStep = 0.0f;

    for( int x = 100; x < 700; ++x ) {
        const float h = piles.height( windowIndex, x );

        highest = std::max( highest, h );
        biggestStep = std::max( biggestStep, std::abs( h - previous ) );
        previous = h;
    }

    check( highest <= 40.001f, "the pile never exceeds the configured height" );
    check( highest >= 38.0f, "the pile reaches the configured height in the middle" );
    check( biggestStep < 3.0f, "the pile has no cliffs" );
}

void testDisabledPiles()
{
    wsn::Piles piles;
    piles.configure( false, 1 );
    piles.setLedges( wsn::buildLedges( { window( 7, 100, 200, 300, 400 ) }, WIDTH, HEIGHT, false ) );

    checkEqual( piles.ledgeCount(), static_cast<std::size_t>( 0 ), "disabled piles keep no ledges" );
    check( !piles.land( 150.0, 198.0, 150.0, 201.0 ), "disabled piles catch nothing" );
}

void testEngineBuildsFloorPile()
{
    wsn::Engine engine( 99 );

    wsn::EngineParams params;
    params.maxParticles = 300;
    params.patternCount = 7;
    params.scale = 1;
    params.lyingSnow = true;

    engine.configure( params );
    engine.piles().setLedges( wsn::buildLedges( {}, WIDTH, HEIGHT, false ) );

    for( int i = 0; i < 60 * 120; ++i ) {
        engine.update( FRAME, WIDTH, HEIGHT );
    }

    float total = 0.0f;

    for( int x = 0; x < WIDTH; ++x ) {
        total += engine.piles().height( 0, x );
    }

    check( total > 20.0f, "snow piled up on the floor" );
    checkEqual( engine.count(), static_cast<std::size_t>( 300 ), "the screen stays full while snow lies" );

    // Without lying snow nothing piles up.
    wsn::Engine plain( 99 );
    params.lyingSnow = false;
    plain.configure( params );
    plain.piles().setLedges( wsn::buildLedges( {}, WIDTH, HEIGHT, false ) );

    for( int i = 0; i < 60 * 30; ++i ) {
        plain.update( FRAME, WIDTH, HEIGHT );
    }

    checkEqual( plain.piles().ledgeCount(), static_cast<std::size_t>( 0 ), "no ledges without lying snow" );

    // A reset empties the piles as well.
    engine.reset();
    check( engine.piles().ledgeCount() == 0, "reset forgets the piles" );
}

void testRenderPiles()
{
    wsn::Piles piles;
    piles.configure( true, 1 );
    piles.setLedges( wsn::buildLedges( { window( 7, 100, 200, 300, 400 ) }, WIDTH, HEIGHT, false ) );

    for( int i = 0; i < 400; ++i ) {
        piles.land( 200.0, 150.0, 200.0, 201.0 );
    }

    std::vector<std::uint32_t> buffer( static_cast<std::size_t>( WIDTH ) * HEIGHT, 0u );

    wsn::renderPiles( piles, buffer.data(), WIDTH, HEIGHT, 0xFFFFFF );

    check( buffer[static_cast<std::size_t>( 199 ) * WIDTH + 200] != 0u, "the pile is drawn just above the edge" );
    check( buffer[static_cast<std::size_t>( 200 ) * WIDTH + 200] != 0u, "the pile sinks one pixel into the window" );
    checkEqual( buffer[static_cast<std::size_t>( 201 ) * WIDTH + 200], 0u, "nothing is drawn inside the window" );
    checkEqual( buffer[static_cast<std::size_t>( 150 ) * WIDTH + 200], 0u, "nothing is drawn high above the pile" );
}

} // namespace

int main()
{
    testSubtractSpans();
    testLedgesOnTop();
    testLedgesBehind();
    testSnowBehindAnOverlappingWindow();
    testLedgesSkipped();
    testLanding();
    testPileFollowsWindow();
    testMovedWindowShakesSnowOff();
    testClosedWindowFlushesSnow();
    testDropAllClearsEverything();
    testPileIsCapped();
    testCornersStayFree();
    testDisabledPiles();
    testEngineBuildsFloorPile();
    testRenderPiles();

    if( g_failures != 0 ) {
        std::cerr << g_failures << " check(s) failed" << std::endl;
        return EXIT_FAILURE;
    }

    std::cout << "pile tests: all checks passed" << std::endl;
    return EXIT_SUCCESS;
}
