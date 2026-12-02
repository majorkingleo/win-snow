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

namespace wsn {

/// Writes one line to stderr (visible in a console build) and to the debugger
/// (visible in DebugView or a debugger), prefixed with "[winsnow]".
///
/// The asynchronous file logger that ships with the copied serial2channel code
/// replaces this once the settings window needs a log file to show.
void logMessage( const char * format, ... );

} // namespace wsn
