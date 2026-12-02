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
#include "flake_resources.h"

#include <string>
#include <vector>

namespace wsn {

namespace {

/// Reads one resource into a Sprite; false when the resource is missing or the
/// XPM cannot be parsed.
bool loadFlakeResource( HINSTANCE instance, int id, Sprite & sprite, std::string & error )
{
    const std::wstring name = L"FLAKE" + std::to_wstring( id );

    const HRSRC resource = FindResourceW( instance, name.c_str(), L"XPM" );

    if( resource == nullptr ) {
        return false;   // end of the series
    }

    const HGLOBAL handle = LoadResource( instance, resource );

    if( handle == nullptr ) {
        error = "LoadResource failed for " + std::string( name.begin(), name.end() );
        return false;
    }

    const DWORD size = SizeofResource( instance, resource );
    const void * data = LockResource( handle );

    if( data == nullptr || size == 0 ) {
        error = "empty resource " + std::string( name.begin(), name.end() );
        return false;
    }

    return loadXpmFromMemory( static_cast<const char *>( data ), size,
                              sprite.width, sprite.height, sprite.pixels, &error );
}

} // namespace

bool loadFlakesFromResources( HINSTANCE instance, SpriteCache & cache, std::string * error )
{
    std::vector<Sprite> patterns;

    for( int id = 0; ; ++id ) {
        Sprite sprite;
        std::string message;

        if( !loadFlakeResource( instance, id, sprite, message ) ) {
            if( !message.empty() ) {
                if( error ) {
                    *error = message;
                }
                return false;
            }

            break;      // no such resource: the series ends here
        }

        patterns.push_back( std::move( sprite ) );
    }

    if( patterns.empty() ) {
        if( error ) {
            *error = "no FLAKE resources embedded in the executable";
        }
        return false;
    }

    cache.setPatterns( std::move( patterns ) );
    return true;
}

} // namespace wsn
