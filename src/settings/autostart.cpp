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
// Start WinSnow at login: the HKCU Run value on Windows, a freedesktop
// autostart desktop entry elsewhere.
#include "autostart.h"

#ifdef _WIN32

#include <windows.h>

namespace wsn {

std::string autostartName()
{
    return "WinSnow";
}

const char * engineExecutableName()
{
    return "wsnow.exe";
}

std::string autostartLocation()
{
    return "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run";
}

namespace {

constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValue[] = L"WinSnow";

} // namespace

std::string engineExecutablePath()
{
    std::wstring path( MAX_PATH, L'\0' );

    for( ;; ) {
        const DWORD size = GetModuleFileNameW( nullptr, path.data(), static_cast<DWORD>( path.size() ) );

        if( size == 0 ) {
            return {};
        }

        if( size < path.size() ) {
            path.resize( size );
            break;
        }

        path.resize( path.size() * 2 );
    }

    const std::wstring::size_type slash = path.find_last_of( L"\\/" );

    if( slash == std::wstring::npos ) {
        return {};
    }

    path.resize( slash + 1 );
    path += L"wsnow.exe";

    if( GetFileAttributesW( path.c_str() ) == INVALID_FILE_ATTRIBUTES ) {
        return {};
    }

    const int size = WideCharToMultiByte( CP_UTF8, 0, path.c_str(), -1, nullptr, 0, nullptr, nullptr );

    if( size <= 1 ) {
        return {};
    }

    std::string utf8( static_cast<std::size_t>( size - 1 ), '\0' );

    WideCharToMultiByte( CP_UTF8, 0, path.c_str(), -1, utf8.data(), size, nullptr, nullptr );

    return utf8;
}

bool autostartEnabled()
{
    HKEY key = nullptr;

    if( RegOpenKeyExW( HKEY_CURRENT_USER, kRunKey, 0, KEY_QUERY_VALUE, &key ) != ERROR_SUCCESS ) {
        return false;
    }

    DWORD type = 0;
    const LONG result = RegQueryValueExW( key, kRunValue, nullptr, &type, nullptr, nullptr );

    RegCloseKey( key );

    return result == ERROR_SUCCESS && ( type == REG_SZ || type == REG_EXPAND_SZ );
}

bool setAutostart( bool enable )
{
    HKEY key = nullptr;

    if( RegCreateKeyExW( HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE,
                         nullptr, &key, nullptr ) != ERROR_SUCCESS ) {
        return false;
    }

    LONG result = ERROR_SUCCESS;

    if( enable ) {
        const std::string utf8 = engineExecutablePath();

        if( utf8.empty() ) {
            RegCloseKey( key );
            return false;
        }

        const int length = MultiByteToWideChar( CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0 );

        if( length <= 1 ) {
            RegCloseKey( key );
            return false;
        }

        std::wstring engine( static_cast<std::size_t>( length - 1 ), L'\0' );
        MultiByteToWideChar( CP_UTF8, 0, utf8.c_str(), -1, engine.data(), length );

        // Quoted, so a path with spaces survives.
        const std::wstring command = L"\"" + engine + L"\"";

        result = RegSetValueExW( key, kRunValue, 0, REG_SZ,
                                 reinterpret_cast<const BYTE *>( command.c_str() ),
                                 static_cast<DWORD>( ( command.size() + 1 ) * sizeof( wchar_t ) ) );
    } else {
        result = RegDeleteValueW( key, kRunValue );

        if( result == ERROR_FILE_NOT_FOUND ) {
            result = ERROR_SUCCESS; // already gone
        }
    }

    RegCloseKey( key );

    return result == ERROR_SUCCESS;
}

} // namespace wsn

#else // !_WIN32

#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>

namespace wsn {

std::string autostartName()
{
    return "WinSnow";
}

const char * engineExecutableName()
{
    return "wsnow-wayland";
}

std::string autostartLocation()
{
    const char * xdg = std::getenv( "XDG_CONFIG_HOME" );

    if( xdg != nullptr && *xdg != '\0' ) {
        return std::string( xdg ) + "/autostart/winsnow.desktop";
    }

    if( const char * home = std::getenv( "HOME" ); home != nullptr && *home != '\0' ) {
        return std::string( home ) + "/.config/autostart/winsnow.desktop";
    }

    return {};
}

namespace {

/// `$XDG_CONFIG_HOME/autostart`, `~/.config/autostart` by default; the
/// freedesktop autostart specification reads every `*.desktop` file there.
std::string autostartDirectory()
{
    const std::string file = autostartLocation();

    if( file.empty() ) {
        return {};
    }

    const std::string::size_type slash = file.find_last_of( '/' );

    return ( slash == std::string::npos ) ? std::string() : file.substr( 0, slash );
}

} // namespace

std::string engineExecutablePath()
{
    char self[4096];
    const ssize_t length = ::readlink( "/proc/self/exe", self, sizeof( self ) - 1 );

    if( length <= 0 ) {
        return {};
    }

    self[length] = '\0';

    std::string path( self );
    const std::string::size_type slash = path.find_last_of( '/' );

    if( slash == std::string::npos ) {
        return {};
    }

    path.resize( slash + 1 );
    path += engineExecutableName();

    return ::access( path.c_str(), X_OK ) == 0 ? path : std::string();
}

bool autostartEnabled()
{
    const std::string file = autostartLocation();

    return !file.empty() && ::access( file.c_str(), R_OK ) == 0;
}

bool setAutostart( bool enable )
{
    const std::string file = autostartLocation();

    if( file.empty() ) {
        return false;
    }

    if( !enable ) {
        if( ::unlink( file.c_str() ) == 0 ) {
            return true;
        }

        return errno == ENOENT;   // already gone
    }

    const std::string engine = engineExecutablePath();

    if( engine.empty() ) {
        return false;
    }

    const std::string directory = autostartDirectory();

    if( ::mkdir( directory.c_str(), 0755 ) != 0 && errno != EEXIST ) {
        return false;
    }

    std::FILE * stream = std::fopen( file.c_str(), "w" );

    if( stream == nullptr ) {
        return false;
    }

    // No arguments: everything else comes from the config file the engine
    // reads, so the entry stays valid when a setting changes.
    std::fprintf( stream,
                  "[Desktop Entry]\n"
                  "Type=Application\n"
                  "Name=WinSnow\n"
                  "Comment=Snow on the desktop\n"
                  "Exec=\"%s\"\n"
                  "Terminal=false\n"
                  "X-GNOME-Autostart-enabled=true\n",
                  engine.c_str() );

    return std::fclose( stream ) == 0;
}

} // namespace wsn

#endif // _WIN32
