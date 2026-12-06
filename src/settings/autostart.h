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

#include <string>

namespace wsn {

/// What a login has to start: the engine, not the settings window. The key is
/// the Run value on Windows and the file name of the desktop entry elsewhere.
std::string autostartName();

/// File name of the engine, which lives next to the running program:
/// "wsnow.exe" on Windows, "wsnow-wayland" elsewhere.
const char * engineExecutableName();

/// Full path of that engine, or empty when it is not next to this program.
std::string engineExecutablePath();

/// Where the entry lives, for the status text and the log:
/// `HKCU\…\CurrentVersion\Run` or `~/.config/autostart/winsnow.desktop`.
std::string autostartLocation();

/// True when the engine was found and a login starts it.
bool autostartEnabled();

/// Writes or removes the entry. False when the engine is missing or the entry
/// could not be written.
bool setAutostart( bool enable );

} // namespace wsn
