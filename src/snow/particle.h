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

#include <cstdint>

namespace wsn {

/// One snowflake.
///
/// Coordinates are simulation units, which are logical pixels of the monitor
/// the flake belongs to. `z` is the depth used for shading: 0 is near, 250 is
/// far away. `sprite` indexes the sprite cache built from the XPM patterns.
struct Flake
{
    double  x{0};
    double  y{0};
    std::uint8_t z{0};
    double  dx{0};
    double  dy{0};
    int     scale{1};
    int     sprite{0};

    /// Seconds left of a turbulent flight (a flake shaken off a moving window).
    /// While it is above 0 the velocity is pushed around at random and relaxes
    /// towards `targetDx`/`targetDy`, the way the flake falls afterwards.
    double  life{0};
    double  targetDx{0};
    double  targetDy{0};
};

/// One raindrop; drawn as a short slanted line, not as a sprite.
struct RainDrop
{
    double  x{0};
    double  y{0};
    double  dx{0};
    double  dy{0};
    int     length{6};
    std::uint8_t z{0};
};

} // namespace wsn
