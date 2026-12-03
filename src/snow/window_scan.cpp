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
#include "window_scan.h"

#include <windows.h>
#include <dwmapi.h>

#include <cwchar>

#ifndef DWMWA_EXTENDED_FRAME_BOUNDS
#define DWMWA_EXTENDED_FRAME_BOUNDS 9
#endif

#ifndef DWMWA_CLOAKED
#define DWMWA_CLOAKED 14
#endif

namespace wsn {

namespace {

// Windows smaller than this are helper windows, not something snow lies on.
constexpr int MIN_WIDTH = 24;
constexpr int MIN_HEIGHT = 16;

bool isSkippedClass( HWND window )
{
    static const wchar_t * const SKIPPED[] = {
        L"WinSnowOverlay",              // our own windows
        L"WinSnowControl",
        L"Progman",                     // the desktop
        L"WorkerW",
        L"Shell_TrayWnd",               // the taskbar is the floor, not a ledge
        L"Shell_SecondaryTrayWnd",
    };

    wchar_t name[64] = {};

    GetClassNameW( window, name, static_cast<int>( sizeof( name ) / sizeof( name[0] ) ) );

    for( const wchar_t * skipped : SKIPPED ) {
        if( std::wcscmp( name, skipped ) == 0 ) {
            return true;
        }
    }

    return false;
}

bool isCloaked( HWND window )
{
    DWORD cloaked = 0;

    return SUCCEEDED( DwmGetWindowAttribute( window, DWMWA_CLOAKED, &cloaked, sizeof( cloaked ) ) )
           && cloaked != 0;
}

/// The visible frame; GetWindowRect includes the invisible resize border of
/// Windows 10 and 11, which would put the snow a few pixels above the title bar.
bool visibleBounds( HWND window, RECT & bounds )
{
    if( SUCCEEDED( DwmGetWindowAttribute( window, DWMWA_EXTENDED_FRAME_BOUNDS,
                                          &bounds, sizeof( bounds ) ) ) ) {
        return true;
    }

    return GetWindowRect( window, &bounds ) != FALSE;
}

BOOL CALLBACK collectWindow( HWND window, LPARAM parameter )
{
    auto * windows = reinterpret_cast<std::vector<WindowRect> *>( parameter );

    if( !IsWindowVisible( window ) || IsIconic( window ) ) {
        return TRUE;
    }

    const LONG_PTR exStyle = GetWindowLongPtrW( window, GWL_EXSTYLE );
    const LONG_PTR style = GetWindowLongPtrW( window, GWL_STYLE );

    // Tool windows are palettes and helper windows; a click-through layered
    // window is somebody else's overlay.
    if( (exStyle & WS_EX_TOOLWINDOW) != 0 ) {
        return TRUE;
    }

    if( (exStyle & WS_EX_TRANSPARENT) != 0 && (exStyle & WS_EX_LAYERED) != 0 ) {
        return TRUE;
    }

    // Windows without a caption and without a title are almost always
    // invisible plumbing of the shell.
    if( (style & WS_CAPTION) != WS_CAPTION && GetWindowTextLengthW( window ) == 0 ) {
        return TRUE;
    }

    if( isSkippedClass( window ) || isCloaked( window ) ) {
        return TRUE;
    }

    RECT bounds{};

    if( !visibleBounds( window, bounds ) ) {
        return TRUE;
    }

    if( bounds.right - bounds.left < MIN_WIDTH || bounds.bottom - bounds.top < MIN_HEIGHT ) {
        return TRUE;
    }

    WindowRect rect;
    rect.id = reinterpret_cast<std::uintptr_t>( window );
    rect.left = bounds.left;
    rect.top = bounds.top;
    rect.right = bounds.right;
    rect.bottom = bounds.bottom;

    windows->push_back( rect );

    return TRUE;
}

} // namespace

std::vector<WindowRect> scanWindows()
{
    std::vector<WindowRect> windows;

    // EnumWindows walks the top level windows from the topmost down.
    EnumWindows( collectWindow, reinterpret_cast<LPARAM>( &windows ) );

    return windows;
}

} // namespace wsn
