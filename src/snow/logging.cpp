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
#include "logging.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <cstdarg>
#include <cstdio>

namespace wsn {

void logMessage( const char * format, ... )
{
    char buffer[1024];

    va_list arguments;
    va_start( arguments, format );
    std::vsnprintf( buffer, sizeof( buffer ), format, arguments );
    va_end( arguments );

    std::fprintf( stderr, "[winsnow] %s\n", buffer );
    std::fflush( stderr );

#ifdef _WIN32
    OutputDebugStringA( "[winsnow] " );
    OutputDebugStringA( buffer );
    OutputDebugStringA( "\n" );
#endif
}

} // namespace wsn
