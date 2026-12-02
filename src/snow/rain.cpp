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
#include "rain.h"

#include <algorithm>
#include <cmath>

namespace wsn {

namespace {

// Pixels per second. Rain is roughly an order of magnitude faster than snow and
// has a much narrower speed range, so it reads as one sheet of drops.
constexpr double MIN_FALL_SPEED = 700.0;
constexpr double MAX_FALL_SPEED = 1100.0;
constexpr double MAX_SLANT_SPEED = 80.0;

constexpr int MIN_DROP_LENGTH = 8;
constexpr int MAX_DROP_LENGTH = 20;

constexpr double MAX_STEP_SECONDS = 0.10;
constexpr std::uint8_t MAX_DEPTH = 250;

} // namespace

RainEngine::RainEngine( std::uint32_t seed )
: m_params(),
  m_drops(),
  m_rng( seed )
{
    m_drops.reserve( 2048 );
}

void RainEngine::configure( const RainParams & params )
{
    m_params = params;

    if( m_params.maxParticles < 0 ) {
        m_params.maxParticles = 0;
    }

    if( !(m_params.spawnPerSecond > 0.0) ) {
        m_params.spawnPerSecond = 400.0;
    }

    if( !(m_params.speed > 0.0) ) {
        m_params.speed = 1.0;
    }

    if( m_drops.size() > static_cast<std::size_t>( m_params.maxParticles ) ) {
        m_drops.resize( static_cast<std::size_t>( m_params.maxParticles ) );
    }
}

void RainEngine::setSeed( std::uint32_t seed )
{
    m_rng.seed( seed );
}

void RainEngine::reset()
{
    m_drops.clear();
    m_spawnAccumulator = 0.0;
}

std::size_t RainEngine::missing() const
{
    const std::size_t wanted = static_cast<std::size_t>( m_params.maxParticles );

    return (m_drops.size() >= wanted) ? 0 : (wanted - m_drops.size());
}

double RainEngine::uniform()
{
    return static_cast<double>( m_rng() >> 8 ) * (1.0 / 16777216.0);
}

double RainEngine::exponential()
{
    double u = uniform();

    if( u >= 1.0 ) {
        u = 0.999999999;
    }

    return -std::log( 1.0 - u );
}

void RainEngine::spawnOne( int width, int height )
{
    if( width <= 0 || height <= 0 ) {
        return;
    }

    RainDrop drop;

    drop.x = uniform() * static_cast<double>( width );
    drop.y = 0.0;

    const double spread = std::min( 1.0, exponential() / 3.0 );
    drop.dy = MIN_FALL_SPEED + spread * (MAX_FALL_SPEED - MIN_FALL_SPEED);
    drop.dx = (uniform() * 2.0 - 1.0) * MAX_SLANT_SPEED;

    drop.length = MIN_DROP_LENGTH + static_cast<int>( uniform() * static_cast<double>( MAX_DROP_LENGTH - MIN_DROP_LENGTH + 1 ) );

    if( drop.length > MAX_DROP_LENGTH ) {
        drop.length = MAX_DROP_LENGTH;
    }

    drop.z = static_cast<std::uint8_t>( uniform() * static_cast<double>( MAX_DEPTH ) );

    m_drops.push_back( drop );
}

void RainEngine::update( double dt, int width, int height )
{
    if( dt < 0.0 ) {
        dt = 0.0;
    }

    if( dt > MAX_STEP_SECONDS ) {
        dt = MAX_STEP_SECONDS;
    }

    const double speed = m_params.speed;
    const bool wasFull = m_drops.size() >= static_cast<std::size_t>( m_params.maxParticles );

    std::size_t kept = 0;

    for( std::size_t i = 0; i < m_drops.size(); ++i ) {
        RainDrop & drop = m_drops[i];

        drop.x += drop.dx * speed * dt;
        drop.y += drop.dy * speed * dt;

        const bool inside = drop.x >= 0.0 && drop.y >= 0.0 &&
                            drop.x < static_cast<double>( width ) &&
                            drop.y < static_cast<double>( height );

        if( inside ) {
            if( kept != i ) {
                m_drops[kept] = drop;
            }

            ++kept;
        }
    }

    m_drops.resize( kept );

    const std::size_t target = static_cast<std::size_t>( m_params.maxParticles );

    if( wasFull ) {
        while( m_drops.size() < target ) {
            spawnOne( width, height );
        }

        m_spawnAccumulator = 0.0;
        return;
    }

    m_spawnAccumulator += m_params.spawnPerSecond * dt;

    while( m_spawnAccumulator >= 1.0 && m_drops.size() < target ) {
        spawnOne( width, height );
        m_spawnAccumulator -= 1.0;
    }

    if( m_spawnAccumulator >= 1.0 ) {
        m_spawnAccumulator = 1.0;
    }
}

} // namespace wsn
