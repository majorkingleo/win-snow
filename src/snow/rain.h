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

#include <cstdint>
#include <random>
#include <vector>

namespace wsn {

/// Tuning values for the rain simulation.
struct RainParams
{
    /// Upper bound for the number of drops on screen.
    int    maxParticles{400};

    /// Multiplier applied to every drop speed.
    double speed{1.0};

    /// How many drops are added per second while the screen still has room.
    /// Rain crosses the screen in about a second, so this has to be much
    /// higher than for snow or the density never reaches `maxParticles`.
    double spawnPerSecond{400.0};
};

/// Rain simulation for one monitor.
///
/// Same contract as Engine: it only owns positions and velocities, time is
/// passed in seconds, and a step is clamped so a stalled frame cannot teleport
/// the drops. Rain is much faster than snow, so the limits are different.
class RainEngine
{
public:
    explicit RainEngine( std::uint32_t seed = 0x5EED4321u );

    void configure( const RainParams & params );
    const RainParams & params() const { return m_params; }

    void setSeed( std::uint32_t seed );

    void reset();

    void update( double dt, int width, int height );

    const std::vector<RainDrop> & drops() const { return m_drops; }

    std::size_t count() const { return m_drops.size(); }

    std::size_t missing() const;

private:
    void spawnOne( int width, int height );

    double uniform();
    double exponential();

    RainParams            m_params;
    std::vector<RainDrop> m_drops;
    std::mt19937          m_rng;
    double                m_spawnAccumulator{0.0};
};

} // namespace wsn
