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

#include "flake.h"

#include <cstdint>

namespace wsn {

/// Starts the GDI+ session. Must be called before `renderSpriteGdiPlus`, and
/// the session ends when the process exits.
bool initGdiPlus();

/// Renders a pattern into a tinted, scaled sprite with anti-aliased edges.
///
/// Every set pixel of the pattern becomes a small filled circle, so a flake
/// looks like soft dots instead of hard squares. This runs once per
/// `(pattern, scale, colour)` and the result is cached, so the per-frame cost
/// stays a plain sprite blit.
///
/// Returns an empty sprite when GDI+ is unavailable, in which case
/// `SpriteCache` falls back to its own nearest neighbour renderer.
Sprite renderSpriteGdiPlus( const Sprite & pattern, int scale, std::uint32_t color );

} // namespace wsn
