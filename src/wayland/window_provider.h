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

#include "config.h"
#include "pile.h"      // wsn::WindowRect

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace wsn {
namespace wayland {

/// One full set of windows snow can lie on, in global compositor coordinates
/// (the same space as wl_output.geometry x/y and the KWin frame geometry).
/// Produced by a WindowProvider and consumed by the per-output ledge builder.
struct WindowSnapshot
{
    std::vector<WindowRect> windows;    ///< topmost first
    std::uint64_t           serial{0};  ///< bumped on every new snapshot
};

/// Source of window rectangles for the lying-snow feature.
///
/// Providers either push (D-Bus, FIFO: a producer writes a snapshot) or pull
/// (sway, Hyprland: a tool is run on a timer). The main loop integrates them
/// through `pollFd()`/`onReadable()`/`tick()` and then asks `takeSnapshot()`.
class WindowProvider
{
public:
    virtual ~WindowProvider() = default;

    /// Human readable name for the log ("dbus", "fifo", "sway", ...).
    virtual const char * name() const = 0;

    /// File descriptor to add to the Wayland poll set, or -1 for pure pull
    /// providers. When it becomes readable call onReadable().
    virtual int pollFd() const { return -1; }
    virtual void onReadable() {}

    /// Periodic tick for pull providers, `dt` in seconds. Push providers do
    /// nothing here. Called from the main loop when it wakes up on timeout.
    virtual void tick( double /*dt*/ ) {}

    /// Returns true and fills `out` when a snapshot newer than the last call is
    /// available. May be called after every poll wake-up.
    virtual bool takeSnapshot( WindowSnapshot & /*out*/ ) { return false; }
};

/// Builds the provider selected by the configuration. `enabled` is set to false
/// (and nullptr returned) when no provider is usable; the caller then keeps the
/// snow falling without piles.
std::unique_ptr<WindowProvider> createWindowProvider( const Config & config, bool * enabled );

/// FIFO transport factory (provider_fifo.cpp).
std::unique_ptr<WindowProvider> createFifoProvider();

/// D-Bus transport factory (provider_dbus.cpp); nullptr when not compiled in or
/// the bus/name is unavailable.
std::unique_ptr<WindowProvider> createDbusProvider();

/// Parses the line based snapshot format:
///
///   BEGIN
///   <id> <x> <y> <width> <height> [app_id ...]
///   ...
///   END
///
/// Only the region between the first BEGIN and the following END is used.
/// Returns false when no complete block was found; malformed lines are skipped.
bool parseWindowSnapshot( const std::string & text, std::vector<WindowRect> & out );

/// Stable-per-run id for a window token (a uuid or any space-free word).
std::uintptr_t hashWindowId( const std::string & token );

} // namespace wayland
} // namespace wsn
