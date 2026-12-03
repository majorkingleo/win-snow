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
#include "renderer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace wsn {

namespace {

/// Multiplies every channel of a premultiplied pixel by `factor`/255.
/// For a premultiplied value that is the same as fading it towards
/// transparent: colour and alpha are scaled together, so the result stays
/// premultiplied and the invariant rgb <= alpha holds.
inline std::uint32_t fade( std::uint32_t pixel, std::uint32_t factor )
{
    if( factor >= 255u ) {
        return pixel;
    }

    const std::uint32_t alpha = ((pixel >> 24) & 0xFFu) * factor / 255u;
    const std::uint32_t red   = ((pixel >> 16) & 0xFFu) * factor / 255u;
    const std::uint32_t green = ((pixel >>  8) & 0xFFu) * factor / 255u;
    const std::uint32_t blue  = ( pixel        & 0xFFu) * factor / 255u;

    return (alpha << 24) | (red << 16) | (green << 8) | blue;
}

/// Source-over for two premultiplied pixels: `src + dst * (1 - srcAlpha)`.
inline std::uint32_t over( std::uint32_t source, std::uint32_t destination )
{
    if( source == 0u ) {
        return destination;
    }

    const std::uint32_t alpha = source >> 24;

    if( alpha >= 255u || destination == 0u ) {
        return source;
    }

    const std::uint32_t rest = 255u - alpha;

    const std::uint32_t dstA = ((destination >> 24) & 0xFFu) * rest / 255u;
    const std::uint32_t dstR = ((destination >> 16) & 0xFFu) * rest / 255u;
    const std::uint32_t dstG = ((destination >>  8) & 0xFFu) * rest / 255u;
    const std::uint32_t dstB = ( destination        & 0xFFu) * rest / 255u;

    const std::uint32_t outA = alpha + dstA;
    const std::uint32_t outR = ((source >> 16) & 0xFFu) + dstR;
    const std::uint32_t outG = ((source >>  8) & 0xFFu) + dstG;
    const std::uint32_t outB = ( source        & 0xFFu) + dstB;

    return (outA << 24) | (outR << 16) | (outG << 8) | outB;
}

/// Blends one pixel with premultiplied source-over, clipped to the buffer.
inline void blendPixel( std::uint32_t * buffer, int width, int height, int x, int y,
                        std::uint32_t source, std::uint32_t factor )
{
    if( x < 0 || y < 0 || x >= width || y >= height ) {
        return;
    }

    const std::size_t index = static_cast<std::size_t>( y ) * static_cast<std::size_t>( width )
                            + static_cast<std::size_t>( x );

    buffer[index] = over( fade( source, factor ), buffer[index] );
}

} // namespace

void clear( std::uint32_t * buffer, int width, int height )
{
    if( buffer == nullptr || width <= 0 || height <= 0 ) {
        return;
    }

    std::memset( buffer, 0, static_cast<std::size_t>( width ) * static_cast<std::size_t>( height ) * sizeof( std::uint32_t ) );
}

std::uint32_t depthFactor( std::uint8_t z )
{
    // Re-derived from the visual behaviour: a flake at the back is roughly half
    // as bright and half as opaque as one at the front.
    const std::uint32_t factor = 255u - static_cast<std::uint32_t>( z ) / 2u;

    return (factor < 64u) ? 64u : factor;
}

void blitSprite( std::uint32_t * buffer, int width, int height,
                 const Sprite & sprite, int x, int y,
                 std::uint32_t factor )
{
    if( buffer == nullptr || sprite.empty() || width <= 0 || height <= 0 ) {
        return;
    }

    // Clip the sprite rectangle against the buffer once, then walk only the
    // visible part. Sprites are small, but a flake at the edge would otherwise
    // run the clipping test for every pixel.
    const int startX = (x < 0) ? -x : 0;
    const int startY = (y < 0) ? -y : 0;
    const int endX = (x + sprite.width  > width ) ? (width  - x) : sprite.width;
    const int endY = (y + sprite.height > height) ? (height - y) : sprite.height;

    if( startX >= endX || startY >= endY ) {
        return;
    }

    for( int sy = startY; sy < endY; ++sy ) {
        const std::uint32_t * sourceRow = sprite.pixels.data()
                                        + static_cast<std::size_t>( sy ) * static_cast<std::size_t>( sprite.width );
        std::uint32_t * destinationRow = buffer
                                       + static_cast<std::size_t>( y + sy ) * static_cast<std::size_t>( width );

        for( int sx = startX; sx < endX; ++sx ) {
            const std::uint32_t source = sourceRow[sx];

            if( source == 0u ) {
                continue;
            }

            destinationRow[x + sx] = over( fade( source, factor ), destinationRow[x + sx] );
        }
    }
}

void drawLine( std::uint32_t * buffer, int width, int height,
               double x0, double y0, double x1, double y1,
               std::uint32_t pixel, std::uint32_t factor )
{
    if( buffer == nullptr || width <= 0 || height <= 0 || pixel == 0u ) {
        return;
    }

    const double deltaX = x1 - x0;
    const double deltaY = y1 - y0;

    // One step per device pixel along the longer axis; rain lines are short and
    // nearly vertical, so this is a handful of blends per drop.
    const double steps = std::max( std::abs( deltaX ), std::abs( deltaY ) );
    const int count = static_cast<int>( steps + 0.5 );

    if( count <= 0 ) {
        blendPixel( buffer, width, height, static_cast<int>( x0 + 0.5 ), static_cast<int>( y0 + 0.5 ), pixel, factor );
        return;
    }

    for( int i = 0; i <= count; ++i ) {
        const double t = static_cast<double>( i ) / static_cast<double>( count );
        const double x = x0 + deltaX * t;
        const double y = y0 + deltaY * t;

        blendPixel( buffer, width, height,
                    static_cast<int>( x + 0.5 ), static_cast<int>( y + 0.5 ),
                    pixel, factor );
    }
}

void renderRain( const RainEngine & engine,
                 std::uint32_t * buffer, int width, int height,
                 std::uint32_t color )
{
    clear( buffer, width, height );

    if( buffer == nullptr || width <= 0 || height <= 0 ) {
        return;
    }

    // Rain is drawn translucent so overlapping drops build up instead of
    // covering each other with a flat colour.
    constexpr std::uint32_t DROP_ALPHA = 180u;

    const std::uint32_t red   = ((color >> 16) & 0xFFu) * DROP_ALPHA / 255u;
    const std::uint32_t green = ((color >>  8) & 0xFFu) * DROP_ALPHA / 255u;
    const std::uint32_t blue  = ( color        & 0xFFu) * DROP_ALPHA / 255u;
    const std::uint32_t pixel = (DROP_ALPHA << 24) | (red << 16) | (green << 8) | blue;

    for( const RainDrop & drop : engine.drops() ) {
        const double speed = std::sqrt( drop.dx * drop.dx + drop.dy * drop.dy );
        const double factor = (speed > 0.0) ? (static_cast<double>( drop.length ) / speed) : 0.0;

        // The tail trails behind the head, along the direction of travel.
        const double tailX = drop.x - drop.dx * factor;
        const double tailY = drop.y - drop.dy * factor;

        drawLine( buffer, width, height, tailX, tailY, drop.x, drop.y,
                  pixel, depthFactor( drop.z ) );
    }
}

void renderPiles( const Piles & piles,
                  std::uint32_t * buffer, int width, int height,
                  std::uint32_t color )
{
    if( buffer == nullptr || width <= 0 || height <= 0 || !piles.enabled() ) {
        return;
    }

    // Lying snow is nearly opaque; the top layer is a little see-through so
    // the pile has a soft edge.
    constexpr std::uint32_t PILE_ALPHA = 235u;

    const std::uint32_t red   = ((color >> 16) & 0xFFu) * PILE_ALPHA / 255u;
    const std::uint32_t green = ((color >>  8) & 0xFFu) * PILE_ALPHA / 255u;
    const std::uint32_t blue  = ( color        & 0xFFu) * PILE_ALPHA / 255u;
    const std::uint32_t pixel = (PILE_ALPHA << 24) | (red << 16) | (green << 8) | blue;

    for( std::size_t index = 0; index < piles.ledgeCount(); ++index ) {
        const Ledge & ledge = piles.ledge( index );
        const int sink = (ledge.id != 0) ? 1 : 0;

        for( const Span & span : ledge.visible ) {
            const int first = std::max( span.first, 0 );
            const int last = std::min( span.second, width );

            for( int x = first; x < last; ++x ) {
                const float pile = piles.height( index, x );

                if( pile < 0.05f ) {
                    continue;
                }

                const int whole = static_cast<int>( pile );

                // The pile sinks one pixel into a window so no seam shows between
                // the snow and the window edge. The piles are drawn first into a
                // cleared buffer, so full rows can be stored without blending.
                const int bottom = ledge.y + sink - 1;
                const int top = std::max( bottom - whole + 1, 0 );

                for( int row = std::min( bottom, height - 1 ); row >= top; --row ) {
                    buffer[static_cast<std::size_t>( row ) * static_cast<std::size_t>( width )
                           + static_cast<std::size_t>( x )] = pixel;
                }

                // The fractional part becomes a fainter layer on top.
                const float rest = pile - static_cast<float>( whole );

                if( rest >= 0.05f ) {
                    blendPixel( buffer, width, height, x, bottom - whole, pixel,
                                static_cast<std::uint32_t>( rest * 255.0f ) );
                }
            }
        }
    }
}

void render( const Engine & engine, SpriteCache & cache,
             std::uint32_t * buffer, int width, int height,
             std::uint32_t color )
{
    clear( buffer, width, height );

    if( buffer == nullptr || width <= 0 || height <= 0 ) {
        return;
    }

    renderPiles( engine.piles(), buffer, width, height, color );

    for( const Flake & flake : engine.flakes() ) {
        const Sprite & sprite = cache.get( flake.sprite, flake.scale, color );

        if( sprite.empty() ) {
            continue;
        }

        const int x = static_cast<int>( flake.x + 0.5 );
        const int y = static_cast<int>( flake.y + 0.5 );

        blitSprite( buffer, width, height, sprite, x, y, depthFactor( flake.z ) );
    }
}

} // namespace wsn
