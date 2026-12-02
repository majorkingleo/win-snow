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
// Native test for the XPM flake sprite cache.
// Build and run with scripts/test-engine-linux.sh
#include "snow/flake.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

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

std::size_t visiblePixels( const wsn::Sprite & sprite )
{
    std::size_t count = 0;

    for( const std::uint32_t pixel : sprite.pixels ) {
        if( (pixel >> 24) != 0 ) {
            ++count;
        }
    }

    return count;
}

void testLoadFlake0( const std::string & directory )
{
    int width = 0;
    int height = 0;
    std::vector<std::uint32_t> pixels;
    std::string error;

    const bool ok = wsn::loadXpmToARGB( directory + "/flake0.xpm", width, height, pixels, &error );

    check( ok, "load flake0.xpm: " + error );
    checkEqual( width, 3, "flake0 width" );
    checkEqual( height, 3, "flake0 height" );
    checkEqual( pixels.size(), static_cast<std::size_t>( 9 ), "flake0 pixel count" );

    std::size_t visible = 0;
    for( const std::uint32_t pixel : pixels ) {
        if( (pixel >> 24) != 0 ) {
            ++visible;
        }
    }

    // The 3x3 pattern is ". ." / " . " / ". .": five opaque pixels.
    checkEqual( visible, static_cast<std::size_t>( 5 ), "flake0 opaque pixels" );

    // The XPM colour is black, so premultiplied black is alpha only.
    check( pixels[0] == 0xFF000000u, "flake0 pixel 0 is premultiplied black" );
    check( pixels[1] == 0u, "flake0 pixel 1 is transparent" );

    std::cout << "  flake0.xpm: " << width << " x " << height
              << ", " << visible << " opaque pixels" << std::endl;
}

void testLoadFromMemory( const std::string & directory )
{
    // The Win32 resource loader hands the XPM in as a memory blob, so the same
    // parser has to work without a file.
    std::ifstream file( directory + "/flake1.xpm", std::ios::in | std::ios::binary );

    check( static_cast<bool>( file ), "flake1.xpm can be read for the memory test" );

    const std::string text( (std::istreambuf_iterator<char>( file )), std::istreambuf_iterator<char>() );

    int width = 0;
    int height = 0;
    std::vector<std::uint32_t> pixels;
    std::string error;

    check( wsn::loadXpmFromMemory( text.data(), text.size(), width, height, pixels, &error ),
           "loadXpmFromMemory: " + error );
    checkEqual( width, 8, "memory loaded width" );
    checkEqual( height, 8, "memory loaded height" );
    checkEqual( pixels.size(), static_cast<std::size_t>( 64 ), "memory loaded pixel count" );

    // The file loader must produce exactly the same bitmap.
    int fileWidth = 0;
    int fileHeight = 0;
    std::vector<std::uint32_t> filePixels;

    check( wsn::loadXpmToARGB( directory + "/flake1.xpm", fileWidth, fileHeight, filePixels ),
           "loadXpmToARGB for comparison" );
    check( pixels == filePixels, "memory and file loaders agree" );

    check( !wsn::loadXpmFromMemory( nullptr, 0, width, height, pixels, &error ),
           "empty memory input is rejected" );
}

void testBadInputs()
{
    int width = 0;
    int height = 0;
    std::vector<std::uint32_t> pixels;
    std::string error;

    check( !wsn::loadXpmToARGB( "/nonexistent/flake0.xpm", width, height, pixels, &error ),
           "missing file is rejected" );
    check( !error.empty(), "missing file reports an error" );
}

void testCacheLoad( const std::string & directory )
{
    wsn::SpriteCache cache;
    std::string error;

    check( cache.load( directory, &error ), "SpriteCache::load: " + error );
    checkEqual( cache.count(), 7, "seven flake patterns (flake0..flake6)" );

    for( int id = 0; id < cache.count(); ++id ) {
        const wsn::Sprite & pattern = cache.pattern( id );
        check( !pattern.empty(), "pattern " + std::to_string( id ) + " is not empty" );
        check( visiblePixels( pattern ) > 0, "pattern " + std::to_string( id ) + " has opaque pixels" );
    }

    // flake2.xpm carries a disabled 16x13 variant inside "#if 0". Reading it
    // would produce the wrong geometry.
    checkEqual( cache.pattern( 2 ).width, 8, "flake2 uses the enabled 8x8 branch" );
    checkEqual( cache.pattern( 2 ).height, 8, "flake2 uses the enabled 8x8 branch (height)" );
}

void testCacheTint( const std::string & directory )
{
    wsn::SpriteCache cache;
    std::string error;

    check( cache.load( directory, &error ), "SpriteCache::load: " + error );

    const wsn::Sprite & white = cache.get( 0, 1, 0xFFFFFF );
    checkEqual( white.width, 3, "tinted sprite keeps the pattern width" );
    check( white.pixels[0] == 0xFFFFFFFFu, "white tint stays opaque" );
    check( white.pixels[1] == 0u, "transparent pixel stays transparent" );

    const wsn::Sprite & tinted = cache.get( 0, 1, 0xAACCFF );
    check( tinted.pixels[0] == 0xFFAACCFFu, "colour is applied to opaque pixels" );

    const wsn::Sprite & scaled = cache.get( 0, 3, 0xFFFFFF );
    checkEqual( scaled.width, 9, "scale 3 triples the width" );
    checkEqual( scaled.height, 9, "scale 3 triples the height" );
    checkEqual( visiblePixels( scaled ), static_cast<std::size_t>( 5 * 9 ), "every source pixel becomes a 3x3 block" );

    // The same request must not build a second sprite.
    const std::size_t before = cache.cached();
    const wsn::Sprite & again = cache.get( 0, 3, 0xFFFFFF );
    check( &again == &scaled, "repeated request returns the cached sprite" );
    checkEqual( cache.cached(), before, "repeated request does not grow the cache" );

    check( cache.get( 999, 1, 0xFFFFFF ).empty() == false, "unknown id clamps to a loaded pattern" );
}

void testTintAndScaleHelpers()
{
    wsn::Sprite one;
    one.width = 1;
    one.height = 1;
    one.pixels = { 0xFF000000u };

    const wsn::Sprite half = wsn::tintSprite( one, 0xFFFFFF );
    check( half.pixels[0] == 0xFFFFFFFFu, "tint of opaque black becomes white" );

    wsn::Sprite clear;
    clear.width = 1;
    clear.height = 1;
    clear.pixels = { 0u };

    check( wsn::tintSprite( clear, 0xFFFFFF ).pixels[0] == 0u, "tinting keeps transparency" );

    const wsn::Sprite doubled = wsn::scaleSprite( one, 2 );
    checkEqual( doubled.width, 2, "scale helper doubles the width" );
    checkEqual( doubled.pixels.size(), static_cast<std::size_t>( 4 ), "scale helper copies pixels" );

    const wsn::Sprite unchanged = wsn::scaleSprite( one, 1 );
    checkEqual( unchanged.width, 1, "scale 1 leaves the sprite alone" );
}

} // namespace

int main( int argc, char ** argv )
{
    std::string directory;

    if( argc > 1 ) {
        directory = argv[1];
    } else {
#ifdef WINSNOW_RESOURCE_DIR
        directory = std::string( WINSNOW_RESOURCE_DIR ) + "/pixmaps";
#else
        directory = "resources/pixmaps";
#endif
    }

    std::cout << "flake tests: using " << directory << std::endl;

    testLoadFlake0( directory );
    testLoadFromMemory( directory );
    testBadInputs();
    testCacheLoad( directory );
    testCacheTint( directory );
    testTintAndScaleHelpers();

    if( g_failures > 0 ) {
        std::cerr << g_failures << " check(s) failed" << std::endl;
        return EXIT_FAILURE;
    }

    std::cout << "flake tests: all checks passed" << std::endl;
    return EXIT_SUCCESS;
}
