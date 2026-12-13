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
#include <array>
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

/// Scales the colour channels of a premultiplied pixel and keeps its alpha, so
/// the pixel gets darker without letting more of the background through. Every
/// factor is 0..255; `rgb <= alpha` still holds afterwards.
inline std::uint32_t shade( std::uint32_t pixel, std::uint32_t red,
                            std::uint32_t green, std::uint32_t blue )
{
    const std::uint32_t alpha = pixel >> 24;
    const std::uint32_t r = ((pixel >> 16) & 0xFFu) * red / 255u;
    const std::uint32_t g = ((pixel >>  8) & 0xFFu) * green / 255u;
    const std::uint32_t b = ( pixel        & 0xFFu) * blue / 255u;

    return (alpha << 24) | (r << 16) | (g << 8) | b;
}

/// Cheap 32 bit mixer for the surface texture.
inline std::uint32_t mix( std::uint32_t value )
{
    value ^= value >> 16;
    value *= 0x7feb352du;
    value ^= value >> 15;
    value *= 0x846ca68bu;
    value ^= value >> 16;

    return value;
}

/// Smooth one dimensional value noise in [-1, 1]: one new value every `cell`
/// columns, interpolated in between. Deterministic, so the snow surface does not
/// flicker from frame to frame.
float columnNoise( int column, int cell, std::uint32_t seed )
{
    if( cell < 1 ) {
        cell = 1;
    }

    const int index = (column >= 0) ? column / cell : -((-column + cell - 1) / cell);
    const float f = static_cast<float>( column - index * cell ) / static_cast<float>( cell );
    const float smooth = f * f * (3.0f - 2.0f * f);

    const auto valueAt = [seed]( int at ) {
        return static_cast<float>( mix( static_cast<std::uint32_t>( at ) * 0x9e3779b9u ^ seed ) & 0xFFFFu )
             / 32767.5f - 1.0f;
    };

    const float a = valueAt( index );
    const float b = valueAt( index + 1 );

    return a + (b - a) * smooth;
}

/// Fixed per pixel brightness wobble for the body of a pile, -4..3. A table
/// instead of a hash keeps the inner loop cheap: lying snow covers a lot of
/// pixels every frame.
constexpr std::array<int, 256> makeGrain()
{
    std::array<int, 256> table{};
    std::uint32_t state = 0x2545f491u;

    for( std::size_t i = 0; i < table.size(); ++i ) {
        state = state * 1664525u + 1013904223u;
        table[i] = static_cast<int>( state >> 29 ) - 4;
    }

    return table;
}

constexpr std::array<int, 256> GRAIN = makeGrain();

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

    // Shading along the height of a pile: the crest catches the light, the snow
    // that touches the window sits in a slightly blue shadow. The factors scale
    // the colour, so a dark --color stays dark and never turns grey.
    constexpr int CREST_RED = 255, CREST_GREEN = 255, CREST_BLUE = 255;
    constexpr int BASE_RED = 212, BASE_GREEN = 222, BASE_BLUE = 242;

    // The tone of a pixel only depends on how deep it lies in the pile, so it is
    // precomputed in a few steps (once per grain value) and the inner loop just
    // picks an entry. Piles cover a lot of pixels every frame.
    constexpr int TONE_STEPS = 32;
    constexpr int GRAIN_VALUES = 8;      // GRAIN holds -4..3
    constexpr int GRAIN_OFFSET = 4;

    static_assert( TONE_STEPS * GRAIN_VALUES <= 512, "palette stays small" );

    const auto tint = []( int crest, int base, float t ) {
        return crest + static_cast<int>( std::lround( static_cast<float>( base - crest ) * t ) );
    };

    std::uint32_t palette[TONE_STEPS * GRAIN_VALUES];

    for( int step = 0; step < TONE_STEPS; ++step ) {
        const float t = static_cast<float>( step ) / static_cast<float>( TONE_STEPS - 1 );
        const int stepRed = tint( CREST_RED, BASE_RED, t );
        const int stepGreen = tint( CREST_GREEN, BASE_GREEN, t );
        const int stepBlue = tint( CREST_BLUE, BASE_BLUE, t );

        for( int grain = 0; grain < GRAIN_VALUES; ++grain ) {
            const int offset = grain - GRAIN_OFFSET;

            palette[step * GRAIN_VALUES + grain] =
                shade( pixel,
                       static_cast<std::uint32_t>( std::clamp( stepRed + offset, 0, 255 ) ),
                       static_cast<std::uint32_t>( std::clamp( stepGreen + offset, 0, 255 ) ),
                       static_cast<std::uint32_t>( std::clamp( stepBlue + offset, 0, 255 ) ) );
        }
    }

    // Bottom of the stack first: the body of a pile is stored, not blended, so
    // the topmost window's snow has to be written last to stay in front where
    // two drifts share a column.
    for( std::size_t index = piles.ledgeCount(); index > 0; --index ) {
        const std::size_t ledgeIndex = index - 1;
        const Ledge & ledge = piles.ledge( ledgeIndex );
        const int sink = (ledge.id != 0) ? 1 : 0;
        const std::uint32_t seed = mix( static_cast<std::uint32_t>( ledge.id ) ^ 0x51ed270bu );

        for( const Span & span : ledge.visible ) {
            const int first = std::max( span.first, 0 );
            const int last = std::min( span.second, width );

            for( int x = first; x < last; ++x ) {
                const float pile = piles.height( ledgeIndex, x );

                if( pile < 0.05f ) {
                    continue;
                }

                const int whole = std::max( 1, static_cast<int>( pile ) );

                // The pile sinks one pixel into a window so no seam shows between
                // the snow and the window edge. The piles are drawn first into a
                // cleared buffer, so full rows can be stored without blending.
                const int bottom = ledge.y + sink - 1;

                // The crest is not a clean arc: a slow undulation plus a finer
                // ripple, both growing with the pile, so a thin layer stays
                // smooth while a deep drift gets an uneven, wind shaped top.
                const float relief = std::min( 6.0f, static_cast<float>( whole ) * 0.07f );
                const float ripple = 0.70f * columnNoise( x, 37, seed )
                                   + 0.30f * columnNoise( x, 9, seed ^ 0x2545f491u );

                int top = bottom - whole + 1 - static_cast<int>( std::lround( relief * ripple ) );
                top = std::max( top, 0 );

                if( top > bottom ) {
                    continue;
                }

                const int rows = std::max( bottom - top, 1 );
                const int firstRow = std::min( bottom, height - 1 );

                if( firstRow < top ) {
                    continue;
                }

                // One palette step per row, in fixed point, so the inner loop
                // needs no division.
                const int stepSize = ( (TONE_STEPS - 1) << 16 ) / rows;
                int scaled = ( firstRow - top ) * stepSize;
                int row = firstRow;

                // The body is opaque; blending is only needed at the crest.
                for( ; row >= top + 2; --row, scaled -= stepSize ) {
                    const int grain = GRAIN[( (row & 15) << 4 ) | (x & 15)] + GRAIN_OFFSET;
                    const std::uint32_t tone = palette[(scaled >> 16) * GRAIN_VALUES + grain];

                    buffer[static_cast<std::size_t>( row ) * static_cast<std::size_t>( width )
                           + static_cast<std::size_t>( x )] = tone;
                }

                // The two top rows are faded in, which gives the pile a soft
                // grainy edge instead of a cut out silhouette.
                for( ; row >= top; --row, scaled -= stepSize ) {
                    const int grain = GRAIN[( (row & 15) << 4 ) | (x & 15)] + GRAIN_OFFSET;
                    const std::uint32_t tone = palette[(scaled >> 16) * GRAIN_VALUES + grain];

                    blendPixel( buffer, width, height, x, row, tone,
                                (row == top) ? 150u : 215u );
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
