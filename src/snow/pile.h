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

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace wsn {

/// Half open horizontal span [first, second).
using Span = std::pair<int, int>;

/// A top level window as the engine sees it: a rectangle in layer
/// coordinates. `id` identifies the window between two scans so its pile
/// follows it when it moves.
struct WindowRect
{
    std::uintptr_t id{0};
    int            left{0};
    int            top{0};
    int            right{0};
    int            bottom{0};
};

/// A horizontal surface snow can lie on. Snow rests in the rows above `y`.
///
/// `x0`/`x1` is the full extent of the surface and carries the pile; only the
/// `visible` spans can be seen, so only there flakes land and the pile is drawn.
struct Ledge
{
    std::uintptr_t id{0};       ///< 0 is the floor, anything else a window
    int            x0{0};
    int            x1{0};
    int            y{0};
    std::vector<Span> visible;
};

/// `[first, last)` minus every blocker, in ascending order.
std::vector<Span> subtractSpans( int first, int last, std::vector<Span> blockers );

/// Builds the ledges of one layer.
///
/// `windows` is ordered from the topmost window down and is already in layer
/// coordinates. `behind` says the layer is drawn behind every window, so the
/// compositor hides the covered part of a pile row by row: every ledge then
/// spans its whole window, and snow keeps lying behind a window that overlaps
/// it. Without `behind` the layer is on top of the windows, so only the windows
/// above a pile hide it and its ledge is cut where they cover the row above it.
/// The floor always spans the layer.
std::vector<Ledge> buildLedges( const std::vector<WindowRect> & windows,
                                int width, int height, bool behind );

/// One bit of snow shaken off a pile: where it was and how the window moved.
///
/// The pile is `height` pixels high at `x`; the snow sat in the rows between
/// `y - height` and `y`. `moveX`/`moveY` is how far the window moved.
struct SnowRelease
{
    double x{0.0};
    double y{0.0};
    double height{0.0};
    double moveX{0.0};
    double moveY{0.0};
};

/// Snow that has settled on ledges.
///
/// A pile is a row of column heights for each ledge. Piles stay with their
/// window while it is still; a window that is moved shakes its snow off, which
/// is handed out by `takeReleased()`, and a closed one loses it.
class Piles
{
public:
    /// `unit` is the pixel size of one snow layer; it follows the flake scale.
    /// `maxHeight` is the highest a pile may get, in pixels. A pile is lower
    /// towards the ends of a ledge and leaves the corners free, so it looks like
    /// a rounded heap and not like a slab.
    void configure( bool enabled, int unit, double maxHeight = 8.0 );

    bool enabled() const { return m_enabled; }

    /// Forgets every pile and every ledge.
    void clear();

    /// Takes the snow off every surface, and what was about to fly off, without
    /// a trace. The surfaces stay.
    void dropAll();

    /// Replaces the surfaces. Piles of ledges that are still there are kept
    /// unless their window moved.
    ///
    /// `windows` is every window currently on the layer, hidden or not. A
    /// ledge that is gone while its window is not in the list belongs to a
    /// window that was closed (or minimized), and its snow is flushed away. A
    /// window that is only covered by others just loses its snow quietly. With
    /// no list nothing is flushed.
    void setLedges( const std::vector<Ledge> & ledges,
                    const std::vector<WindowRect> * windows = nullptr );

    /// Tests a flake that moved from (`px`, `py`) to (`x`, `y`). When it hit a
    /// surface the snow is added to the pile and true is returned: the flake is
    /// used up.
    bool land( double px, double py, double x, double y );

    /// The snow that was shaken off windows since the last call; the caller
    /// turns it into flying flakes.
    std::vector<SnowRelease> takeReleased();

    std::size_t ledgeCount() const { return m_entries.size(); }

    const Ledge & ledge( std::size_t index ) const { return m_entries[index].ledge; }

    /// Height of the pile in pixels at column `x` (layer coordinates), 0 where
    /// the ledge has no column.
    float height( std::size_t index, int x ) const;

private:
    struct Entry
    {
        Ledge              ledge;
        std::vector<float> heights;     ///< relative to ledge.x0
    };

    /// Highest the pile of `entry` may get at `column`.
    float capAt( const Entry & entry, int column ) const;

    bool isVisible( const Entry & entry, int x ) const;
    float columnHeight( const Entry & entry, int x ) const;
    void deposit( Entry & entry, int column );
    void release( const Entry & entry, int moveX, int moveY );

    std::vector<Entry> m_entries;
    std::vector<SnowRelease> m_released;
    bool               m_enabled{false};
    int                m_unit{1};
    float              m_maxHeight{8.0f};
};

} // namespace wsn
