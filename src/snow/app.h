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

#include "animator.h"
#include "config.h"
#include "engine.h"
#include "flake.h"
#include "overlay.h"
#include "rain.h"

#include <windows.h>

#include <cstdint>
#include <memory>
#include <string>

namespace wsn {

/// Owns one overlay, the sprite cache, the simulation and the frame loop.
///
/// Everything the application needs to snow lives here so the entry point stays
/// a thin shell: parse the command line, start the app, pump messages, stop.
class SnowApp
{
public:
    SnowApp();
    ~SnowApp();

    SnowApp( const SnowApp & ) = delete;
    SnowApp & operator=( const SnowApp & ) = delete;

    /// Creates the overlay, loads the sprites from the executable's resources
    /// and starts the animation loop. `error` gets a readable message on
    /// failure.
    bool start( HINSTANCE instance, const Config & config, std::string * error = nullptr );

    /// Stops the loop and destroys the window. Safe to call twice.
    void stop();

    /// Applies a new configuration to the running simulation.
    void applyConfig( const Config & config );

    const Config & config() const { return m_config; }

    const Overlay & overlay() const { return m_overlay; }

    /// Number of flake patterns loaded from the executable's resources.
    int patternCount() const { return m_cache.count(); }

    std::uint64_t frames() const;

private:
    void frame( double dt );
    void configureEngines( int width, int height );

    HINSTANCE                 m_instance{nullptr};
    Config                    m_config;
    SpriteCache               m_cache;
    Engine                    m_snow;
    RainEngine                m_rain;
    Overlay                   m_overlay;
    std::unique_ptr<Animator> m_animator;
    bool                      m_started{false};
};

} // namespace wsn
