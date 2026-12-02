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
#include "engine.h"

#include <algorithm>
#include <cmath>

namespace wsn {

namespace {

// Speeds are pixels per second. The range is deliberately wide and skewed
// towards the slow end so the screen does not look like a conveyor belt: the
// exponential distribution below puts most flakes near `minFall`.
constexpr double MIN_FALL_SPEED = 100.0;
constexpr double MAX_FALL_SPEED = 300.0;
constexpr double MAX_DRIFT_SPEED = 30.0;

// A frame that takes longer than this is treated as this long, so pausing the
// process (or a debugger break) does not teleport every flake off screen.
constexpr double MAX_STEP_SECONDS = 0.10;

// Depth range used for the per-flake shading in the renderer.
constexpr std::uint8_t MAX_DEPTH = 250;

} // namespace

Engine::Engine( std::uint32_t seed )
: m_params(),
  m_flakes(),
  m_rng( seed )
{
    m_flakes.reserve( 1024 );
}

void Engine::configure( const EngineParams & params )
{
    m_params = params;

    if( m_params.maxParticles < 0 ) {
        m_params.maxParticles = 0;
    }

    if( m_params.scale < 1 ) {
        m_params.scale = 1;
    }

    if( m_params.patternCount < 1 ) {
        m_params.patternCount = 1;
    }

    if( !(m_params.spawnPerSecond > 0.0) ) {
        m_params.spawnPerSecond = 40.0;
    }

    if( !(m_params.speed > 0.0) ) {
        m_params.speed = 1.0;
    }

    if( m_flakes.size() > static_cast<std::size_t>( m_params.maxParticles ) ) {
        m_flakes.resize( static_cast<std::size_t>( m_params.maxParticles ) );
    }
}

void Engine::setSeed( std::uint32_t seed )
{
    m_rng.seed( seed );
}

void Engine::reset()
{
    m_flakes.clear();
    m_spawnAccumulator = 0.0;
}

std::size_t Engine::missing() const
{
    const std::size_t wanted = static_cast<std::size_t>( m_params.maxParticles );

    return (m_flakes.size() >= wanted) ? 0 : (wanted - m_flakes.size());
}

// ────────────────────────────────────────────────────────────────────────
// Random numbers

double Engine::uniform()
{
    // [0, 1)
    return static_cast<double>( m_rng() >> 8 ) * (1.0 / 16777216.0);
}

double Engine::exponential()
{
    // Inverse transform of the exponential distribution with mean 1. The
    // uniform value is kept away from 1 so the logarithm stays finite.
    double u = uniform();

    if( u >= 1.0 ) {
        u = 0.999999999;
    }

    return -std::log( 1.0 - u );
}

// ────────────────────────────────────────────────────────────────────────
// Spawning and updating

void Engine::spawnOne( int width, int height )
{
    if( width <= 0 || height <= 0 ) {
        return;
    }

    Flake flake;

    flake.x = uniform() * static_cast<double>( width );
    flake.y = 0.0;

    // Skew towards slow flakes: most of the exponential mass is below 1, so
    // dividing by 3 and clamping keeps the average near a third of the range.
    const double spread = std::min( 1.0, exponential() / 3.0 );
    flake.dy = MIN_FALL_SPEED + spread * (MAX_FALL_SPEED - MIN_FALL_SPEED);
    flake.dx = (uniform() * 2.0 - 1.0) * MAX_DRIFT_SPEED;

    flake.z = static_cast<std::uint8_t>( uniform() * static_cast<double>( MAX_DEPTH ) );
    flake.scale = m_params.scale;

    const int patterns = std::max( 1, m_params.patternCount );
    flake.sprite = static_cast<int>( uniform() * static_cast<double>( patterns ) );

    if( flake.sprite >= patterns ) {
        flake.sprite = patterns - 1;
    }

    m_flakes.push_back( flake );
}

void Engine::update( double dt, int width, int height )
{
    if( dt < 0.0 ) {
        dt = 0.0;
    }

    if( dt > MAX_STEP_SECONDS ) {
        dt = MAX_STEP_SECONDS;
    }

    // Move, then drop everything that left the area. Flakes leave through the
    // bottom; the sides only happen with drift, and those come back in at the
    // top like the ones that fell through.
    const double speed = m_params.speed;
    const bool wasFull = m_flakes.size() >= static_cast<std::size_t>( m_params.maxParticles );

    std::size_t kept = 0;

    for( std::size_t i = 0; i < m_flakes.size(); ++i ) {
        Flake & flake = m_flakes[i];

        flake.x += flake.dx * speed * dt;
        flake.y += flake.dy * speed * dt;

        const bool inside = flake.x >= 0.0 && flake.y >= 0.0 &&
                            flake.x < static_cast<double>( width ) &&
                            flake.y < static_cast<double>( height );

        if( inside ) {
            if( kept != i ) {
                m_flakes[kept] = flake;
            }

            ++kept;
        }
    }

    m_flakes.resize( kept );

    const std::size_t target = static_cast<std::size_t>( m_params.maxParticles );

    if( wasFull ) {
        // A full screen stays full: flakes that just left are replaced in the
        // same frame, otherwise the density would drift downwards whenever a
        // flake falls faster than the fill rate.
        while( m_flakes.size() < target ) {
            spawnOne( width, height );
        }

        m_spawnAccumulator = 0.0;
        return;
    }

    // Still filling: add flakes at a fixed rate, independent of the frame rate,
    // so the screen does not start with a wall of snow.
    m_spawnAccumulator += m_params.spawnPerSecond * dt;

    while( m_spawnAccumulator >= 1.0 && m_flakes.size() < target ) {
        spawnOne( width, height );
        m_spawnAccumulator -= 1.0;
    }

    // Do not bank a backlog; a resize would otherwise release a burst.
    if( m_spawnAccumulator >= 1.0 ) {
        m_spawnAccumulator = 1.0;
    }
}

} // namespace wsn
