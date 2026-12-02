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
#include "app.h"

#include "flake_resources.h"
#include "renderer.h"

#include <chrono>
#include <random>

namespace wsn {

namespace {

RECT primaryWorkArea()
{
    RECT area{};

    POINT origin{ 0, 0 };
    const HMONITOR monitor = MonitorFromPoint( origin, MONITOR_DEFAULTTOPRIMARY );

    MONITORINFO info{};
    info.cbSize = sizeof( info );

    if( monitor != nullptr && GetMonitorInfoW( monitor, &info ) ) {
        area = info.rcWork;
    } else {
        area.left = 0;
        area.top = 0;
        area.right = GetSystemMetrics( SM_CXSCREEN );
        area.bottom = GetSystemMetrics( SM_CYSCREEN );
    }

    return area;
}

std::uint32_t randomSeed()
{
    // A fixed seed would show the same snowfall on every start; mix the clock
    // with the process id instead.
    const auto now = std::chrono::steady_clock::now().time_since_epoch().count();

    std::random_device device;

    return static_cast<std::uint32_t>( now ^ (static_cast<long long>( device() ) << 17) ^ GetCurrentProcessId() );
}

} // namespace

SnowApp::SnowApp() = default;

SnowApp::~SnowApp()
{
    stop();
}

bool SnowApp::start( HINSTANCE instance, const Config & config, std::string * error )
{
    m_instance = instance;
    m_config = config;

    if( !loadFlakesFromResources( instance, m_cache, error ) ) {
        return false;
    }

    const RECT area = primaryWorkArea();

    if( !m_overlay.create( instance, area, "overlay" ) ) {
        if( error ) {
            *error = "cannot create the overlay window";
        }
        return false;
    }

    m_snow.setSeed( randomSeed() );
    m_rain.setSeed( randomSeed() );

    configureEngines( m_overlay.width(), m_overlay.height() );

    m_animator = std::make_unique<Animator>( [this]( double dt ) { frame( dt ); } );
    m_animator->start( 60.0 );

    m_started = true;

    return true;
}

void SnowApp::stop()
{
    if( m_animator ) {
        m_animator->stop();
        m_animator.reset();
    }

    m_overlay.destroy();
    m_started = false;
}

void SnowApp::configureEngines( int width, int height )
{
    (void)width;
    (void)height;

    EngineParams snowParams;
    snowParams.maxParticles = m_config.particles;
    snowParams.speed = m_config.speed;
    snowParams.scale = m_config.scale;
    snowParams.patternCount = m_cache.count();

    m_snow.configure( snowParams );

    RainParams rainParams;
    rainParams.maxParticles = m_config.particles * 2;    // rain reads better when denser
    rainParams.speed = m_config.speed;

    m_rain.configure( rainParams );
}

void SnowApp::applyConfig( const Config & config )
{
    const bool typeChanged = (config.type != m_config.type);

    m_config = config;

    configureEngines( m_overlay.width(), m_overlay.height() );

    if( typeChanged ) {
        // Switching between snow and rain starts a fresh screen of the new kind
        // instead of leaving the old particles frozen in place.
        m_snow.reset();
        m_rain.reset();
    }

    if( m_animator ) {
        m_animator->stop();
        m_animator->start( 60.0 );
    }
}

std::uint64_t SnowApp::frames() const
{
    return m_animator ? m_animator->frames() : 0;
}

void SnowApp::frame( double dt )
{
    const int width = m_overlay.width();
    const int height = m_overlay.height();

    if( width <= 0 || height <= 0 ) {
        return;
    }

    if( m_config.type == ParticleType::Rain ) {
        m_rain.update( dt, width, height );
        renderRain( m_rain, m_overlay.pixels(), width, height, m_config.color );
    } else {
        m_snow.update( dt, width, height );
        render( m_snow, m_cache, m_overlay.pixels(), width, height, m_config.color );
    }

    m_overlay.present();
}

} // namespace wsn
