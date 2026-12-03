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
#include "tray.h"

#include <windows.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace wsn {

/// One monitor: its overlay window and the simulation that runs on it.
///
/// Each monitor gets its own engine so the flake density does not depend on how
/// the virtual desktop is arranged, and so a monitor can be skipped entirely.
struct MonitorLayer
{
    Overlay      overlay;
    Engine       snow;
    RainEngine   rain;
    std::string  name;          ///< "\\.\DISPLAY1"
    std::string  shortName;     ///< "DISPLAY1"
    int          dpi{96};       ///< effective DPI, to turn centimetres into pixels
};

/// Owns the overlays, the sprite cache, the simulations and the frame loop.
class SnowApp
{
public:
    SnowApp();
    ~SnowApp();

    SnowApp( const SnowApp & ) = delete;
    SnowApp & operator=( const SnowApp & ) = delete;

    /// Creates the control window, one overlay per monitor and starts the
    /// animation loop. `error` gets a readable message on failure.
    ///
    /// `configPath` and `overrides` are kept so a reload can re-read the file
    /// and apply the command line on top of it again.
    bool start( HINSTANCE instance, const Config & config,
                const std::string & configPath, const ConfigOverrides & overrides,
                std::string * error = nullptr );

    /// Stops the loop and destroys every window. Safe to call twice.
    void stop();

    /// Applies a new configuration to the running simulation.
    void applyConfig( const Config & config );

    /// Re-enumerates the monitors; used on WM_DISPLAYCHANGE.
    void refreshMonitors();

    /// Restores the "behind the windows" position when the shell moved it;
    /// called from the message thread on a timer. No-op in the normal mode.
    void keepZOrder();

    /// Re-reads the configuration file and applies it to the running app.
    /// Triggered by `reloadConfigMessage()` from the settings application.
    void reloadConfig();

    /// Suspends the frame callback; the loop thread keeps waiting. Used for the
    /// session lock, power suspend and the tray menu.
    void setPaused( bool paused );
    bool paused() const;

    /// Toggles pause and updates the tray tooltip.
    void togglePause();

    /// Shows the tray menu at the current cursor position.
    void showTrayMenu();

    /// Handles one of the tray menu commands.
    void onTrayCommand( unsigned command );

    /// Starts the settings application; step 5.2 fills this in.
    void requestSettings();

    /// Puts the tray icon back after Explorer restarted.
    void refreshTrayIcon();

    const Config & config() const { return m_config; }

    /// Hidden top level window that receives broadcast messages and can be
    /// found by the settings application.
    HWND messageWindow() const { return m_control; }

    std::size_t layerCount() const { return m_layers.size(); }

    /// Number of flake patterns loaded from the executable's resources.
    int patternCount() const { return m_cache.count(); }

    /// Area covered on the first monitor; for the log line.
    int firstWidth() const;
    int firstHeight() const;

    std::uint64_t frames() const;

private:
    bool createControlWindow( std::string * error );
    void createTray();
    void createLayers();
    void destroyLayers();

    void configureLayer( MonitorLayer & layer );
    void updateLedges( double dt );
    void frame( double dt );

    HINSTANCE                                  m_instance{nullptr};
    Config                                     m_config;
    std::string                                m_configPath;
    ConfigOverrides                            m_overrides;
    SpriteCache                                m_cache;
    std::vector<std::unique_ptr<MonitorLayer>> m_layers;
    std::unique_ptr<Animator>                  m_animator;
    HWND                                       m_control{nullptr};
    TrayIcon                                   m_tray;
    HICON                                      m_trayIcon{nullptr};
    HMENU                                      m_trayMenu{nullptr};
    bool                                       m_started{false};
    double                                     m_scanElapsed{1.0};
    bool                                       m_desktopKnown{false};
    std::vector<unsigned char>                 m_desktopId;
};

/// Window message the settings application broadcasts to ask the running
/// wsnow.exe to re-read its configuration file. Registered once per process.
UINT reloadConfigMessage();

/// Window title of the hidden control window, i.e. what `FindWindowW` uses to
/// locate a running instance.
const wchar_t * controlWindowTitle();

/// Tray menu command ids.
enum TrayCommand : unsigned
{
    TRAY_PAUSE    = 1001,
    TRAY_RELOAD   = 1002,
    TRAY_SETTINGS = 1003,
    TRAY_QUIT     = 1004
};

/// Window message the tray icon callback arrives with.
constexpr UINT WM_WINSNOW_TRAY = WM_APP + 1;

} // namespace wsn
