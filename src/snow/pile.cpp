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
#include "pile.h"

#include <algorithm>
#include <cmath>

namespace wsn {

namespace {

// Shape of a pile. The corners of a window stay free for at least this many
// pixels (or a quarter of the pile height, whichever is more), and from there
// the pile rises over a distance of twice its height, a gentle slope.
constexpr float MIN_CORNER_INSET = 12.0f;
constexpr float CORNER_INSET_FACTOR = 0.25f;
constexpr float RAMP_FACTOR = 2.0f;

// A flake settles on the lowest column within this many columns of where it
// hit, which keeps the pile level instead of growing a spike.
constexpr int SETTLE_RADIUS = 4;

// Pile height one flake adds to the column it settles on and to each neighbour,
// in snow layers.
constexpr float GROWTH_CENTER = 1.0f;
constexpr float GROWTH_SIDE = 0.5f;

// Ledges narrower than this are not worth a pile.
constexpr int MIN_LEDGE_WIDTH = 8;

// A window wider than this is not a window a pile can sit on.
constexpr int MAX_LEDGE_WIDTH = 16384;

// Only this many windows carry snow; the rest of a crowded desktop is hidden
// anyway.
constexpr std::size_t MAX_LEDGES = 64;

// A moved window shakes its snow off as flying flakes: one per this much
// summed pile height, at most this many for one window and one move.
constexpr double RELEASE_PER_HEIGHT = 0.05;
constexpr std::size_t MAX_RELEASE_PER_WINDOW = 600;

} // namespace

std::vector<Span> subtractSpans( int first, int last, std::vector<Span> blockers )
{
    std::vector<Span> result;

    if( first >= last ) {
        return result;
    }

    std::sort( blockers.begin(), blockers.end() );

    int cursor = first;

    for( const Span & blocker : blockers ) {
        if( blocker.second <= cursor ) {
            continue;
        }

        if( blocker.first >= last ) {
            break;
        }

        if( blocker.first > cursor ) {
            result.emplace_back( cursor, blocker.first );
        }

        cursor = std::max( cursor, blocker.second );

        if( cursor >= last ) {
            return result;
        }
    }

    if( cursor < last ) {
        result.emplace_back( cursor, last );
    }

    return result;
}

std::vector<Ledge> buildLedges( const std::vector<WindowRect> & windows,
                                int width, int height, bool behind )
{
    std::vector<Ledge> ledges;

    if( width <= 0 || height <= 0 ) {
        return ledges;
    }

    // Spans of the row `row` covered by the windows above `self`: the only ones
    // that can hide a pile drawn on top of the other windows.
    auto blockersOf = [&windows]( int row, std::size_t self ) {
        std::vector<Span> blockers;

        for( std::size_t j = 0; j < self; ++j ) {
            const WindowRect & other = windows[j];

            if( other.top <= row && other.bottom > row ) {
                blockers.emplace_back( other.left, other.right );
            }
        }

        return blockers;
    };

    for( std::size_t i = 0; i < windows.size() && ledges.size() < MAX_LEDGES; ++i ) {
        const WindowRect & window = windows[i];

        // A top edge on the first row or outside the layer has no room above it.
        if( window.top < 1 || window.top >= height ) {
            continue;
        }

        const int span = window.right - window.left;

        if( span < MIN_LEDGE_WIDTH || span > MAX_LEDGE_WIDTH ) {
            continue;
        }

        Ledge ledge;
        ledge.id = window.id;
        ledge.x0 = window.left;
        ledge.x1 = window.right;
        ledge.y = window.top;

        // Under the windows the compositor hides what a window covers, row by
        // row, so the ledge stays whole and a drift simply continues behind an
        // overlapping window. Cutting the span here would end the pile in a
        // vertical wall wherever another window covered only its lower rows.
        // Above the windows only the windows above this one hide its pile.
        const int left = std::max( window.left, 0 );
        const int right = std::min( window.right, width );

        ledge.visible = behind ? std::vector<Span>{ { left, right } }
                               : subtractSpans( left, right, blockersOf( window.top - 1, i ) );

        if( !ledge.visible.empty() ) {
            ledges.push_back( std::move( ledge ) );
        }
    }

    // The floor is the bottom of the layer, i.e. the top of the taskbar. Windows
    // can stand on it, but under the windows they hide their part of it anyway.
    Ledge floor;
    floor.id = 0;
    floor.x0 = 0;
    floor.x1 = width;
    floor.y = height;
    floor.visible = { { 0, width } };

    ledges.push_back( std::move( floor ) );

    return ledges;
}

// ────────────────────────────────────────────────────────────────────────
// Piles

void Piles::configure( bool enabled, int unit, double maxHeight )
{
    m_unit = std::max( 1, unit );
    m_maxHeight = static_cast<float>( std::max( 1.0, maxHeight ) );

    if( !enabled ) {
        clear();
    }

    m_enabled = enabled;
}

void Piles::clear()
{
    m_entries.clear();
    m_released.clear();
}

void Piles::dropAll()
{
    for( Entry & entry : m_entries ) {
        std::fill( entry.heights.begin(), entry.heights.end(), 0.0f );
    }

    m_released.clear();
}

std::vector<SnowRelease> Piles::takeReleased()
{
    std::vector<SnowRelease> released;
    released.swap( m_released );

    return released;
}

void Piles::release( const Entry & entry, int moveX, int moveY )
{
    double total = 0.0;

    for( const Span & span : entry.ledge.visible ) {
        for( int x = span.first; x < span.second; ++x ) {
            total += columnHeight( entry, x );
        }
    }

    const std::size_t count = std::min( MAX_RELEASE_PER_WINDOW,
                                        static_cast<std::size_t>( total * RELEASE_PER_HEIGHT ) );

    if( count == 0 ) {
        return;
    }

    // Walk along the pile and drop a flake each time another share of the
    // snow has gone by, so high places give more flakes than low ones.
    const double step = total / static_cast<double>( count );
    double target = step * 0.5;
    double sum = 0.0;
    std::size_t emitted = 0;

    for( const Span & span : entry.ledge.visible ) {
        for( int x = span.first; x < span.second && emitted < count; ++x ) {
            const double h = columnHeight( entry, x );

            sum += h;

            while( sum >= target && emitted < count ) {
                SnowRelease bit;
                bit.x = x;
                bit.y = entry.ledge.y;
                bit.height = h;
                bit.moveX = moveX;
                bit.moveY = moveY;
                m_released.push_back( bit );

                target += step;
                ++emitted;
            }
        }
    }
}

float Piles::capAt( const Entry & entry, int column ) const
{
    const int width = static_cast<int>( entry.heights.size() );

    // A pile needs room above its window.
    const float limit = std::min( m_maxHeight, static_cast<float>( entry.ledge.y - 1 ) );

    if( limit <= 0.0f ) {
        return 0.0f;
    }

    // Distance from the nearer end. The first columns stay empty: the corners
    // of a window are rounded and snow there would hang in the air.
    const float edge = static_cast<float>( std::min( column, width - 1 - column ) );
    const float inset = std::max( MIN_CORNER_INSET, limit * CORNER_INSET_FACTOR );
    const float ramp = limit * RAMP_FACTOR;

    const float t = std::min( 1.0f, (edge - inset) / ramp );

    if( t <= 0.0f ) {
        return 0.0f;
    }

    // Quarter sine: rises quickly after the corner and flattens on top.
    return limit * std::sin( t * 1.57079633f );
}

void Piles::setLedges( const std::vector<Ledge> & ledges, const std::vector<WindowRect> * windows )
{
    if( !m_enabled ) {
        return;
    }

    // Snow of a window that is gone flies off where it lay.
    if( windows != nullptr ) {
        for( const Entry & old : m_entries ) {
            if( old.ledge.id == 0 ) {
                continue;
            }

            const auto sameId = [&old]( const WindowRect & window ) { return window.id == old.ledge.id; };

            if( std::none_of( windows->begin(), windows->end(), sameId ) ) {
                release( old, 0, 0 );
            }
        }
    }

    std::vector<Entry> entries;
    entries.reserve( ledges.size() );

    for( const Ledge & ledge : ledges ) {
        Entry entry;
        entry.ledge = ledge;

        const std::size_t width = static_cast<std::size_t>( std::max( 0, ledge.x1 - ledge.x0 ) );

        for( Entry & old : m_entries ) {
            if( old.ledge.id != ledge.id ) {
                continue;
            }

            // A window that moved shakes its snow off. The floor stays put.
            const int moveX = ledge.x0 - old.ledge.x0;
            const int moveY = ledge.y - old.ledge.y;

            if( ledge.id != 0 && (moveX != 0 || moveY != 0) ) {
                release( old, moveX, moveY );
            } else {
                entry.heights = std::move( old.heights );
            }

            break;
        }

        entry.heights.resize( width, 0.0f );

        // A lower limit, a smaller window or a window moved down towards the
        // top of the screen takes snow away.
        for( std::size_t column = 0; column < entry.heights.size(); ++column ) {
            entry.heights[column] = std::min( entry.heights[column], capAt( entry, static_cast<int>( column ) ) );
        }

        entries.push_back( std::move( entry ) );
    }

    m_entries = std::move( entries );
}

bool Piles::isVisible( const Entry & entry, int x ) const
{
    for( const Span & span : entry.ledge.visible ) {
        if( x >= span.first && x < span.second ) {
            return true;
        }
    }

    return false;
}

float Piles::height( std::size_t index, int x ) const
{
    if( index >= m_entries.size() ) {
        return 0.0f;
    }

    return columnHeight( m_entries[index], x );
}

float Piles::columnHeight( const Entry & entry, int x ) const
{
    const int column = x - entry.ledge.x0;

    if( column < 0 || column >= static_cast<int>( entry.heights.size() ) ) {
        return 0.0f;
    }

    return entry.heights[static_cast<std::size_t>( column )];
}

bool Piles::land( double /*px*/, double py, double x, double y )
{
    if( !m_enabled ) {
        return false;
    }

    const int ix = static_cast<int>( std::floor( x ) );

    for( Entry & entry : m_entries ) {
        const Ledge & ledge = entry.ledge;

        // Already below the surface line: it passes the window on the side or
        // started inside it.
        if( py >= static_cast<double>( ledge.y ) ) {
            continue;
        }

        const int column = ix - ledge.x0;

        if( column < 0 || column >= static_cast<int>( entry.heights.size() ) || !isVisible( entry, ix ) ) {
            continue;
        }

        const double surface = static_cast<double>( ledge.y ) - entry.heights[static_cast<std::size_t>( column )];

        if( y < surface ) {
            continue;
        }

        deposit( entry, column );
        return true;
    }

    return false;
}

void Piles::deposit( Entry & entry, int column )
{
    const int width = static_cast<int>( entry.heights.size() );
    const float unit = static_cast<float>( m_unit );

    int best = -1;
    float bestHeight = 0.0f;

    // Nearest columns first, so a tie goes to the column that was hit.
    for( int distance = 0; distance <= SETTLE_RADIUS; ++distance ) {
        for( int side = 0; side < 2; ++side ) {
            if( distance == 0 && side == 1 ) {
                continue;
            }

            const int candidate = column + (side == 0 ? distance : -distance);

            if( candidate < 0 || candidate >= width ) {
                continue;
            }

            const float current = entry.heights[static_cast<std::size_t>( candidate )];

            if( current >= capAt( entry, candidate ) ) {
                continue;
            }

            if( best < 0 || current < bestHeight - 0.001f ) {
                best = candidate;
                bestHeight = current;
            }
        }
    }

    // Nothing lower within reach: the pile is full here and the flake melts.
    if( best < 0 ) {
        return;
    }

    auto add = [&entry, width, this]( int index, float amount ) {
        if( index < 0 || index >= width ) {
            return;
        }

        float & slot = entry.heights[static_cast<std::size_t>( index )];
        slot = std::min( slot + amount, capAt( entry, index ) );
    };

    add( best, GROWTH_CENTER * unit );
    add( best - 1, GROWTH_SIDE * unit );
    add( best + 1, GROWTH_SIDE * unit );
}

} // namespace wsn
