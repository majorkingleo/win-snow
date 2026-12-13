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

#include "engine.h"
#include "flake.h"
#include "rain.h"

#include <cstdint>

namespace wsn {

/// The DIB the renderer writes into is premultiplied ARGB, so a fully
/// transparent pixel is 0 and the compositor can blend it straight onto the
/// desktop without knowing the colour of the background.

/// Sets every pixel to fully transparent.
void clear( std::uint32_t * buffer, int width, int height );

/// Depth shading factor for a flake of depth `z` (0 = near, 250 = far).
/// Returns 255 for a flake in front and something near 130 for the farthest
/// ones, which makes them dimmer and more transparent at the same time.
std::uint32_t depthFactor( std::uint8_t z );

/// Blends one sprite into the buffer with source-over compositing.
///
/// `x`/`y` may be negative or past the edges; the sprite is clipped. Both the
/// sprite and the buffer are premultiplied, so a single multiply per channel
/// is enough. `factor` scales the sprite (255 = unchanged) and is used for the
/// depth shading.
void blitSprite( std::uint32_t * buffer, int width, int height,
                 const Sprite & sprite, int x, int y,
                 std::uint32_t factor = 255 );

/// Draws the snow lying on the ledges, without clearing the buffer. Does
/// nothing while the piles are disabled. `render()` calls it first: full rows
/// are stored, not blended, so it belongs on a freshly cleared buffer.
///
/// The pile is shaded from a bright crest down to a bluish shadow where it
/// touches the window, its crest is uneven (deterministic, so it does not
/// flicker) and its body carries a little grain, so a deep drift does not look
/// like a flat white slab.
void renderPiles( const Piles & piles,
                  std::uint32_t * buffer, int width, int height,
                  std::uint32_t color );

/// Clears the buffer and draws every flake of `engine` into it.
void render( const Engine & engine, SpriteCache & cache,
             std::uint32_t * buffer, int width, int height,
             std::uint32_t color );

/// Draws a straight line with premultiplied source-over, clipped to the buffer.
void drawLine( std::uint32_t * buffer, int width, int height,
               double x0, double y0, double x1, double y1,
               std::uint32_t pixel, std::uint32_t factor = 255 );

/// Clears the buffer and draws every drop of `engine` as a short slanted line.
void renderRain( const RainEngine & engine,
                 std::uint32_t * buffer, int width, int height,
                 std::uint32_t color );

} // namespace wsn
