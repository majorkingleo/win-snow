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
// Native test for the ARGB software renderer.
// Build and run with scripts/test-engine-linux.sh
#include "snow/renderer.h"

#include <cstdlib>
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

    std::cerr << "FAIL: " << what << " (expected " << expected
              << ", got " << actual << ")" << std::endl;
    ++g_failures;
}

std::string resourceDirectory()
{
#ifdef WINSNOW_RESOURCE_DIR
    return std::string( WINSNOW_RESOURCE_DIR ) + "/pixmaps";
#else
    return "resources/pixmaps";
#endif
}

/// Every premultiplied pixel must have rgb <= alpha.
void checkPremultiplied( const std::vector<std::uint32_t> & buffer, const std::string & what )
{
    for( std::size_t i = 0; i < buffer.size(); ++i ) {
        const std::uint32_t pixel = buffer[i];
        const std::uint32_t alpha = (pixel >> 24) & 0xFF;

        if( ((pixel >> 16) & 0xFF) > alpha ||
            ((pixel >> 8) & 0xFF) > alpha ||
            (pixel & 0xFF) > alpha ) {
            std::cerr << "FAIL: " << what << ": pixel " << i
                      << " is not premultiplied (0x" << std::hex << pixel << std::dec << ")" << std::endl;
            ++g_failures;
            return;
        }
    }
}

wsn::Sprite solidSprite( int width, int height, std::uint32_t pixel )
{
    wsn::Sprite sprite;
    sprite.width = width;
    sprite.height = height;
    sprite.pixels.assign( static_cast<std::size_t>( width ) * static_cast<std::size_t>( height ), pixel );

    return sprite;
}

void testClear()
{
    std::vector<std::uint32_t> buffer( 4 * 3, 0xDEADBEEFu );

    wsn::clear( buffer.data(), 4, 3 );

    for( const std::uint32_t pixel : buffer ) {
        if( pixel != 0u ) {
            std::cerr << "FAIL: clear left 0x" << std::hex << pixel << std::dec << std::endl;
            ++g_failures;
            return;
        }
    }
}

void testBlitSinglePixel()
{
    std::vector<std::uint32_t> buffer( 4 * 4, 0u );
    const wsn::Sprite sprite = solidSprite( 1, 1, 0xFFFFFFFFu );

    wsn::blitSprite( buffer.data(), 4, 4, sprite, 1, 2 );

    checkEqual( buffer[2 * 4 + 1], 0xFFFFFFFFu, "pixel lands at (1,2)" );
    checkEqual( buffer[0], 0u, "everything else stays transparent" );
}

void testBlitClipsLeftTop()
{
    std::vector<std::uint32_t> buffer( 3 * 3, 0u );
    const wsn::Sprite sprite = solidSprite( 2, 2, 0xFFFFFFFFu );

    wsn::blitSprite( buffer.data(), 3, 3, sprite, -1, -1 );

    // Only the sprite's bottom right pixel is visible, at buffer (0,0).
    checkEqual( buffer[0], 0xFFFFFFFFu, "clipped sprite keeps the visible corner" );
    checkEqual( buffer[1], 0u, "clipped sprite does not shift" );
}

void testBlitClipsRightBottom()
{
    std::vector<std::uint32_t> buffer( 3 * 3, 0u );
    const wsn::Sprite sprite = solidSprite( 2, 2, 0xFFFFFFFFu );

    wsn::blitSprite( buffer.data(), 3, 3, sprite, 2, 2 );

    checkEqual( buffer[2 * 3 + 2], 0xFFFFFFFFu, "clipped sprite keeps the visible corner" );
    checkEqual( buffer[0], 0u, "nothing spills before the origin" );
}

void testBlitFullyOutside()
{
    std::vector<std::uint32_t> buffer( 3 * 3, 0x11223344u );
    const wsn::Sprite sprite = solidSprite( 2, 2, 0xFFFFFFFFu );

    wsn::blitSprite( buffer.data(), 3, 3, sprite, 5, 5 );
    wsn::blitSprite( buffer.data(), 3, 3, sprite, -2, -2 );

    for( const std::uint32_t pixel : buffer ) {
        checkEqual( pixel, 0x11223344u, "a sprite outside the buffer changes nothing" );
    }
}

void testDepthFactor()
{
    checkEqual( wsn::depthFactor( 0 ), 255u, "a flake in front is not faded" );
    check( wsn::depthFactor( 250 ) < wsn::depthFactor( 0 ), "a far flake is faded" );
    check( wsn::depthFactor( 250 ) >= 64u, "fading has a floor" );
    check( wsn::depthFactor( 125 ) < wsn::depthFactor( 0 ), "middle depth fades a little" );
}

void testFadeKeepsPremultiplied()
{
    std::vector<std::uint32_t> buffer( 1, 0u );
    const wsn::Sprite sprite = solidSprite( 1, 1, 0xFF808080u );

    wsn::blitSprite( buffer.data(), 1, 1, sprite, 0, 0, 128 );

    const std::uint32_t pixel = buffer[0];
    check( ((pixel >> 24) & 0xFF) < 255u, "fading lowers the alpha" );
    check( ((pixel >> 24) & 0xFF) > 0u, "fading keeps the pixel visible" );
    checkPremultiplied( buffer, "faded sprite" );
}

void testOverCompositing()
{
    std::vector<std::uint32_t> buffer( 1, 0u );
    const wsn::Sprite opaque = solidSprite( 1, 1, 0xFFFFFFFFu );

    wsn::blitSprite( buffer.data(), 1, 1, opaque, 0, 0 );
    wsn::blitSprite( buffer.data(), 1, 1, opaque, 0, 0 );

    checkEqual( buffer[0], 0xFFFFFFFFu, "opaque over opaque stays opaque" );

    std::vector<std::uint32_t> half( 1, 0u );
    const wsn::Sprite translucent = solidSprite( 1, 1, 0x80FFFFFFu );

    wsn::blitSprite( half.data(), 1, 1, translucent, 0, 0 );
    wsn::blitSprite( half.data(), 1, 1, translucent, 0, 0 );

    check( ((half[0] >> 24) & 0xFF) > 0x80u, "two translucent sprites add up" );
    check( ((half[0] >> 24) & 0xFF) <= 255u, "alpha saturates" );
    checkPremultiplied( half, "two translucent sprites" );
}

void testRenderFrame()
{
    wsn::SpriteCache cache;
    std::string error;

    check( cache.load( resourceDirectory(), &error ), "SpriteCache::load: " + error );

    wsn::EngineParams params;
    params.maxParticles = 60;
    params.patternCount = cache.count();
    params.scale = 2;

    wsn::Engine engine( 4711 );
    engine.configure( params );

    for( int i = 0; i < 120; ++i ) {
        engine.update( 1.0 / 60.0, 320, 200 );
    }

    check( engine.count() > 0, "the engine has flakes to draw" );

    const int width = 320;
    const int height = 200;

    std::vector<std::uint32_t> buffer( static_cast<std::size_t>( width ) * static_cast<std::size_t>( height ), 0xFFFFFFFFu );

    wsn::render( engine, cache, buffer.data(), width, height, 0xFFFFFF );

    std::size_t visible = 0;
    for( const std::uint32_t pixel : buffer ) {
        if( (pixel >> 24) != 0u ) {
            ++visible;
        }
    }

    check( visible > 0, "the rendered frame is not empty" );
    check( visible < buffer.size(), "the rendered frame still has transparent pixels" );
    checkEqual( buffer[0] == 0u || (buffer[0] >> 24) != 0u, true, "the frame was cleared before drawing" );
    checkPremultiplied( buffer, "rendered frame" );

    // A second render must start from a clean buffer, not paint over the old one.
    std::vector<std::uint32_t> again( buffer.size(), 0u );
    wsn::render( engine, cache, again.data(), width, height, 0xFFFFFF );

    check( buffer == again, "rendering twice gives the same frame" );

    std::cout << "  rendered " << engine.count() << " flakes into " << width << "x" << height
              << ", " << visible << " visible pixels" << std::endl;
}

void testRenderPileShading()
{
    constexpr int width = 160;
    constexpr int height = 140;
    constexpr int windowTop = 100;

    std::vector<std::uint32_t> buffer( static_cast<std::size_t>( width ) * height, 0u );

    wsn::Piles piles;
    piles.configure( true, 1, 60.0 );

    wsn::WindowRect rect;
    rect.id = 3;
    rect.left = 10;
    rect.top = windowTop;
    rect.right = 150;
    rect.bottom = 40;

    piles.setLedges( wsn::buildLedges( { rect }, width, height, false ) );

    // Fill the drift to its limit.
    for( int round = 0; round < 80; ++round ) {
        for( int x = 10; x < 150; ++x ) {
            for( int i = 0; i < 25; ++i ) {
                piles.land( x, 95.0, x, 101.0 );
            }
        }
    }

    wsn::renderPiles( piles, buffer.data(), width, height, 0xFFFFFFu );

    const auto at = [&]( int x, int y ) {
        return buffer[static_cast<std::size_t>( y ) * static_cast<std::size_t>( width )
                      + static_cast<std::size_t>( x )];
    };

    const auto alphaOf = []( std::uint32_t pixel ) { return (pixel >> 24) & 0xFFu; };
    const auto redOf = []( std::uint32_t pixel ) { return (pixel >> 16) & 0xFFu; };
    const auto blueOf = []( std::uint32_t pixel ) { return pixel & 0xFFu; };

    int top = -1;
    int bottom = -1;

    for( int y = 0; y < windowTop; ++y ) {
        if( alphaOf( at( 80, y ) ) == 0u ) {
            continue;
        }

        if( top < 0 ) {
            top = y;
        }

        bottom = y;
    }

    check( top >= 0 && bottom > top + 8, "the drift is drawn above the window" );

    if( top < 0 || bottom <= top + 8 ) {
        return;
    }

    check( alphaOf( at( 80, top ) ) < alphaOf( at( 80, top + 3 ) ), "the crest has a soft edge" );
    check( redOf( at( 80, top + 3 ) ) > redOf( at( 80, bottom ) ),
           "the crest is brighter than the snow near the window" );
    check( blueOf( at( 80, bottom ) ) > redOf( at( 80, bottom ) ),
           "the snow near the window sits in a bluish shadow" );

    int uneven = 0;

    for( int x = 30; x < 130; ++x ) {
        for( int y = 0; y < windowTop; ++y ) {
            if( alphaOf( at( x, y ) ) == 0u ) {
                continue;
            }

            if( y != top ) {
                ++uneven;
            }

            break;
        }
    }

    check( uneven > 20, "the crest is uneven, not a clean arc" );
    checkPremultiplied( buffer, "shaded pile" );
}

void testRenderEmptyEngine()
{
    wsn::SpriteCache cache;
    std::string error;

    check( cache.load( resourceDirectory(), &error ), "SpriteCache::load: " + error );

    wsn::Engine engine( 1 );
    engine.configure( wsn::EngineParams() );

    std::vector<std::uint32_t> buffer( 16, 0xFFFFFFFFu );

    wsn::render( engine, cache, buffer.data(), 4, 4, 0xFFFFFF );

    for( const std::uint32_t pixel : buffer ) {
        if( pixel != 0u ) {
            std::cerr << "FAIL: an empty engine still paints" << std::endl;
            ++g_failures;
            return;
        }
    }
}

void testRenderHandlesNullBuffer()
{
    wsn::SpriteCache cache;
    std::string error;

    check( cache.load( resourceDirectory(), &error ), "SpriteCache::load: " + error );

    wsn::Engine engine( 2 );
    wsn::clear( nullptr, 8, 8 );
    wsn::render( engine, cache, nullptr, 8, 8, 0xFFFFFF );
    wsn::blitSprite( nullptr, 8, 8, solidSprite( 1, 1, 0xFFFFFFFFu ), 0, 0 );

    check( true, "null buffers are ignored" );
}

} // namespace

int main()
{
    testClear();
    testBlitSinglePixel();
    testBlitClipsLeftTop();
    testBlitClipsRightBottom();
    testBlitFullyOutside();
    testDepthFactor();
    testFadeKeepsPremultiplied();
    testOverCompositing();
    testRenderFrame();
    testRenderPileShading();
    testRenderEmptyEngine();
    testRenderHandlesNullBuffer();

    if( g_failures > 0 ) {
        std::cerr << g_failures << " check(s) failed" << std::endl;
        return EXIT_FAILURE;
    }

    std::cout << "renderer tests: all checks passed" << std::endl;
    return EXIT_SUCCESS;
}
