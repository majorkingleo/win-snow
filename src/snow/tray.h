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

#include "flake.h"

#include <windows.h>
#include <shellapi.h>

namespace wsn {

/// Builds a window/tray icon from a flake sprite.
///
/// The icon is rendered at runtime instead of shipping a `.ico`, so the tray
/// icon always matches the snow that is being drawn. `size` is the square icon
/// size (16, 32 or 48); the sprite is centred and clipped. Returns nullptr on
/// failure. The caller owns the handle (`DestroyIcon`).
HICON createIconFromSprite( const Sprite & sprite, int size );

/// The notification area icon and its tooltip.
class TrayIcon
{
public:
    TrayIcon() = default;
    ~TrayIcon();

    TrayIcon( const TrayIcon & ) = delete;
    TrayIcon & operator=( const TrayIcon & ) = delete;

    /// Adds the icon. `callbackMessage` is posted to `owner` for mouse events,
    /// with the mouse message in `lparam`.
    bool add( HWND owner, UINT callbackMessage, HICON icon, const wchar_t * tooltip );

    /// Removes the icon; safe to call when it was never added.
    void remove();

    /// Re-adds the icon after Explorer restarted (`TaskbarCreated`).
    bool reAdd();

    void setTooltip( const wchar_t * tooltip );

    void setIcon( HICON icon );

    bool added() const { return m_added; }

private:
    NOTIFYICONDATAW m_data{};
    bool            m_added{false};
};

/// Message Explorer broadcasts when the taskbar is recreated, so the icon has
/// to be added again. Registered once per process; 0 when unavailable.
UINT taskbarCreatedMessage();

} // namespace wsn
