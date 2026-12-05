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
#include "window_provider.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string_view>

namespace wsn {
namespace wayland {

namespace {

/// Splits one snapshot line into whitespace separated tokens.
std::vector<std::string_view> splitTokens( std::string_view line )
{
    std::vector<std::string_view> tokens;

    std::size_t i = 0;

    while( i < line.size() ) {
        while( i < line.size() && std::isspace( static_cast<unsigned char>( line[i] ) ) ) {
            ++i;
        }

        const std::size_t start = i;

        while( i < line.size() && !std::isspace( static_cast<unsigned char>( line[i] ) ) ) {
            ++i;
        }

        if( i > start ) {
            tokens.push_back( line.substr( start, i - start ) );
        }
    }

    return tokens;
}

bool parseInt( std::string_view text, long & value )
{
    if( text.empty() ) {
        return false;
    }

    char * end = nullptr;
    const long parsed = std::strtol( std::string( text ).c_str(), &end, 10 );

    if( end == nullptr || *end != '\0' ) {
        return false;
    }

    value = parsed;

    return true;
}

} // namespace

std::uintptr_t hashWindowId( const std::string & token )
{
    std::uintptr_t id = static_cast<std::uintptr_t>( std::hash<std::string>{}( token ) );

    // 0 means "the floor" in the pile model, so never hand out 0.
    if( id == 0 ) {
        id = 1;
    }

    return id;
}

bool parseWindowSnapshot( const std::string & text, std::vector<WindowRect> & out )
{
    const std::size_t begin = text.find( "BEGIN" );

    if( begin == std::string::npos ) {
        return false;
    }

    const std::size_t end = text.find( "END", begin );

    if( end == std::string::npos ) {
        return false;
    }

    out.clear();

    std::size_t position = begin + 5;   // past "BEGIN"

    while( position < end ) {
        std::size_t lineEnd = text.find( '\n', position );

        if( lineEnd == std::string::npos || lineEnd > end ) {
            lineEnd = end;
        }

        const std::string_view line( text.data() + position, lineEnd - position );
        position = lineEnd + 1;

        const std::vector<std::string_view> tokens = splitTokens( line );

        if( tokens.size() < 5 ) {
            continue;
        }

        long x = 0;
        long y = 0;
        long width = 0;
        long height = 0;

        if( !parseInt( tokens[1], x ) || !parseInt( tokens[2], y ) ||
            !parseInt( tokens[3], width ) || !parseInt( tokens[4], height ) ) {
            continue;
        }

        if( width <= 0 || height <= 0 ) {
            continue;
        }

        WindowRect rect;
        rect.id     = hashWindowId( std::string( tokens[0] ) );
        rect.left   = static_cast<int>( x );
        rect.top    = static_cast<int>( y );
        rect.right  = static_cast<int>( x + width );
        rect.bottom = static_cast<int>( y + height );

        out.push_back( rect );
    }

    return true;
}

std::unique_ptr<WindowProvider> createWindowProvider( const Config & config, bool * enabled )
{
    if( enabled != nullptr ) {
        *enabled = false;
    }

    // Lying snow only makes sense for snow; nothing to build otherwise.
    if( !config.lying_snow || config.type != ParticleType::Snow ) {
        return nullptr;
    }

    const std::string & choice = config.window_provider;

    if( choice == "none" ) {
        return nullptr;
    }

    if( choice == "sway" || choice == "hyprland" ) {
        // Phase 5 (docs/wayland-lying-snow.md) is not implemented yet.
        std::fprintf( stderr, "[wsnow] window provider '%s' is not implemented yet\n",
                      choice.c_str() );
        return nullptr;
    }

    auto adopt = [enabled]( std::unique_ptr<WindowProvider> provider ) {
        if( provider && enabled != nullptr ) {
            *enabled = true;
        }

        return provider;
    };

    if( choice == "dbus" ) {
        return adopt( createDbusProvider() );
    }

    if( choice == "fifo" ) {
        return adopt( createFifoProvider() );
    }

    // "auto": prefer the push transport the KWin script uses, fall back to a
    // FIFO that any producer can write.
    if( auto provider = createDbusProvider() ) {
        return adopt( std::move( provider ) );
    }

    return adopt( createFifoProvider() );
}

// Weak fallbacks so the transports can be compiled in or out independently.
// provider_dbus.cpp / provider_fifo.cpp provide the strong definitions.
#ifndef WSN_HAVE_DBUS
std::unique_ptr<WindowProvider> createDbusProvider()
{
    return nullptr;
}
#endif

} // namespace wayland
} // namespace wsn
