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

#include <memory>

namespace wsn {
namespace wayland {

/// Command channel of a running instance: `org.winsnow.Control` with
/// `Reload()`.
///
/// Deliberately independent of the window provider: the settings window must be
/// able to ask for a reload even when lying snow (and with it the provider) is
/// switched off, because that very file change may be what turns it back on.
class Control
{
public:
    virtual ~Control() = default;

    /// File descriptor to add to the poll set, or -1 when unavailable.
    virtual int pollFd() const = 0;

    /// Dispatches whatever libdbus has queued.
    virtual void onReadable() = 0;

    /// True once when a client asked for a reload since the last call.
    virtual bool takeReloadRequest() = 0;
};

/// Null when the session bus is unavailable, the name is already owned (a
/// second instance) or the build has no D-Bus support.
std::unique_ptr<Control> createControl();

} // namespace wayland
} // namespace wsn
