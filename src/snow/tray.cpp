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
#include "tray.h"

#include "logging.h"

#include <shellapi.h>

#include <cstring>
#include <algorithm>

namespace wsn {

namespace {

constexpr UINT TRAY_ICON_ID = 1;

/// Creates a 32 bpp bottom-up DIB of `width` x `height`.
HBITMAP createDib( HDC dc, int width, int height, void ** bits )
{
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof( BITMAPINFOHEADER );
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = height;      // bottom-up: what icons expect
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    return CreateDIBSection( dc, &info, DIB_RGB_COLORS, bits, nullptr, 0 );
}

/// Creates a 1 bpp mask of `width` x `height`, all zero (fully opaque).
HBITMAP createMask( HDC dc, int width, int height )
{
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof( BITMAPINFOHEADER );
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 1;
    info.bmiHeader.biCompression = BI_RGB;

    void * bits = nullptr;
    HBITMAP bitmap = CreateDIBSection( dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0 );

    if( bitmap != nullptr && bits != nullptr ) {
        std::memset( bits, 0, static_cast<std::size_t>( (width + 31) / 32 * 4 ) * static_cast<std::size_t>( height ) );
    }

    return bitmap;
}

} // namespace

HICON createIconFromSprite( const Sprite & sprite, int size )
{
    if( sprite.empty() || size <= 0 ) {
        return nullptr;
    }

    HDC dc = CreateCompatibleDC( nullptr );

    if( dc == nullptr ) {
        return nullptr;
    }

    void * colourBits = nullptr;
    HBITMAP colour = createDib( dc, size, size, &colourBits );
    HBITMAP mask = createMask( dc, size, size );

    if( colour == nullptr || colourBits == nullptr || mask == nullptr ) {
        if( colour != nullptr ) { DeleteObject( colour ); }
        if( mask != nullptr )   { DeleteObject( mask ); }
        DeleteDC( dc );
        return nullptr;
    }

    auto * pixels = static_cast<std::uint32_t *>( colourBits );

    // Centre the sprite in the square icon.
    const int offsetX = (size - sprite.width) / 2;
    const int offsetY = (size - sprite.height) / 2;

    for( int y = 0; y < sprite.height; ++y ) {
        const int targetY = y + offsetY;

        if( targetY < 0 || targetY >= size ) {
            continue;
        }

        // The DIB is bottom-up, so row 0 of the bitmap is the last screen row.
        std::uint32_t * row = pixels + static_cast<std::size_t>( size - 1 - targetY ) * static_cast<std::size_t>( size );

        for( int x = 0; x < sprite.width; ++x ) {
            const int targetX = x + offsetX;

            if( targetX < 0 || targetX >= size ) {
                continue;
            }

            row[targetX] = sprite.pixels[static_cast<std::size_t>( y ) * static_cast<std::size_t>( sprite.width )
                                       + static_cast<std::size_t>( x )];
        }
    }

    ICONINFO info{};
    info.fIcon = TRUE;
    info.hbmMask = mask;
    info.hbmColor = colour;

    const HICON icon = CreateIconIndirect( &info );

    DeleteObject( colour );
    DeleteObject( mask );
    DeleteDC( dc );

    return icon;
}

UINT taskbarCreatedMessage()
{
    static const UINT id = RegisterWindowMessageW( L"TaskbarCreated" );

    return id;
}

TrayIcon::~TrayIcon()
{
    remove();
}

bool TrayIcon::add( HWND owner, UINT callbackMessage, HICON icon, const wchar_t * tooltip )
{
    m_data = NOTIFYICONDATAW{};
    m_data.cbSize = sizeof( m_data );
    m_data.hWnd = owner;
    m_data.uID = TRAY_ICON_ID;
    m_data.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    m_data.uCallbackMessage = callbackMessage;
    m_data.hIcon = icon;

    if( tooltip != nullptr ) {
        lstrcpynW( m_data.szTip, tooltip, static_cast<int>( std::size( m_data.szTip ) ) );
    }

    if( Shell_NotifyIconW( NIM_ADD, &m_data ) == FALSE ) {
        logMessage( "cannot add the tray icon (%lu)", static_cast<unsigned long>( GetLastError() ) );
        return false;
    }

    m_added = true;
    return true;
}

void TrayIcon::remove()
{
    if( !m_added ) {
        return;
    }

    Shell_NotifyIconW( NIM_DELETE, &m_data );
    m_added = false;
}

bool TrayIcon::reAdd()
{
    if( !m_added ) {
        return false;
    }

    // The shell forgets the icon when Explorer restarts; NIM_ADD puts it back.
    return Shell_NotifyIconW( NIM_ADD, &m_data ) != FALSE;
}

void TrayIcon::setTooltip( const wchar_t * tooltip )
{
    if( tooltip == nullptr ) {
        return;
    }

    lstrcpynW( m_data.szTip, tooltip, static_cast<int>( std::size( m_data.szTip ) ) );

    if( m_added ) {
        m_data.uFlags = NIF_TIP;
        Shell_NotifyIconW( NIM_MODIFY, &m_data );
        m_data.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    }
}

void TrayIcon::setIcon( HICON icon )
{
    m_data.hIcon = icon;

    if( m_added ) {
        m_data.uFlags = NIF_ICON;
        Shell_NotifyIconW( NIM_MODIFY, &m_data );
        m_data.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    }
}

} // namespace wsn
