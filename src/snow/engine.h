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

#include "particle.h"
#include "pile.h"

#include <cstdint>
#include <random>
#include <vector>

namespace wsn {

/// Tuning values for one engine, normally filled from Config.
struct EngineParams
{
    /// Upper bound for the number of flakes on screen.
    int    maxParticles{200};

    /// Multiplier applied to every particle speed.
    double speed{1.0};

    /// Size multiplier handed to the sprite cache.
    int    scale{1};

    /// Number of flake patterns the sprite cache provides; sprite ids are
    /// drawn from [0, patternCount).
    int    patternCount{1};

    /// How many flakes are added per second while the screen still has room.
    /// Filling gradually avoids a wall of snow on the first frame.
    double spawnPerSecond{40.0};

    /// Flakes that reach a window's top edge or the floor stay there and build
    /// a pile instead of falling on.
    bool   lyingSnow{false};

    /// Highest a pile may get, in pixels.
    double pileHeight{8.0};
};

/// Snow simulation for one monitor.
///
/// The engine only owns positions and velocities: it never touches pixels, so
/// it is identical on every platform and testable without a window. Time is
/// passed in seconds, so the result does not depend on the frame rate.
class Engine
{
public:
    /// Fixed seed by default so behaviour can be reproduced in tests; the
    /// application seeds from the system clock.
    explicit Engine( std::uint32_t seed = 0x5EED1234u );

    void configure( const EngineParams & params );
    const EngineParams & params() const { return m_params; }

    void setSeed( std::uint32_t seed );

    /// Empties the screen; the flakes then fill in at `spawnPerSecond`.
    void reset();

    /// Advances the simulation by `dt` seconds inside a `width` x `height`
    /// area. The step is clamped so a stalled frame cannot teleport flakes.
    void update( double dt, int width, int height );

    const std::vector<Flake> & flakes() const { return m_flakes; }

    /// The surfaces and the snow lying on them. The caller keeps the ledges
    /// current with `piles().setLedges()`.
    Piles & piles() { return m_piles; }
    const Piles & piles() const { return m_piles; }

    std::size_t count() const { return m_flakes.size(); }

    /// Flakes that left the area are recycled; this is the number the engine
    /// still wants to add.
    std::size_t missing() const;

private:
    Flake makeFlake( int width );
    void spawnOne( int width, int height );
    void blow( const SnowRelease & release, int width );

    double uniform();
    double exponential();

    EngineParams         m_params;
    std::vector<Flake>   m_flakes;
    Piles                m_piles;
    std::mt19937         m_rng;
    double               m_spawnAccumulator{0.0};
};

} // namespace wsn
