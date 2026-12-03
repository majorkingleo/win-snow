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

#include <windows.h>

#include <cstdint>

namespace wsn {

/// A click-through, per-pixel-alpha window covering one monitor.
///
/// The window is layered (`WS_EX_LAYERED`) and has no frame, no taskbar entry
/// and never takes the focus. The content lives in a 32 bpp top-down DIB whose
/// pixels are premultiplied ARGB; `present()` hands that DIB to the compositor
/// with `UpdateLayeredWindow`.
///
/// FOX cannot do this: it only offers whole-window opacity (`LWA_ALPHA`) and
/// has no per-pixel alpha or click-through API, which is why the overlay talks
/// to Win32 directly.
class Overlay
{
public:
    Overlay();
    ~Overlay();

    Overlay( const Overlay & ) = delete;
    Overlay & operator=( const Overlay & ) = delete;

    /// Creates the window covering `bounds` (physical pixels) and the DIB that
    /// backs it. Returns false and fills `error` on failure.
    ///
    /// With `behind` the window sits directly above the desktop, below every
    /// application window; otherwise it is topmost.
    bool create( HINSTANCE instance, const RECT & bounds, const char * errorContext,
                 bool behind = false );

    /// Puts the window back into place when something moved it. Cheap when the
    /// order is already right; only does work in behind mode. Call it from the
    /// thread that owns the window.
    void keepZOrder();

    void destroy();

    bool valid() const { return m_window != nullptr; }

    HWND window() const { return m_window; }

    const RECT & bounds() const { return m_bounds; }

    int width() const { return m_bounds.right - m_bounds.left; }
    int height() const { return m_bounds.bottom - m_bounds.top; }

    /// Premultiplied ARGB pixels, `width() * height()` of them.
    std::uint32_t * pixels() { return m_pixels; }

    /// Pushes the current DIB content to the screen.
    bool present();

    /// Distinguishes overlay windows in the message loop.
    static const wchar_t * windowClass();

    /// The window procedure; public because the class registration in the
    /// implementation file needs it.
    static LRESULT CALLBACK windowProc( HWND window, UINT message, WPARAM wparam, LPARAM lparam );

private:
    void applyZOrder();

    HWND            m_window{nullptr};
    HDC             m_dc{nullptr};
    HBITMAP         m_bitmap{nullptr};
    HBITMAP         m_oldBitmap{nullptr};
    std::uint32_t * m_pixels{nullptr};
    RECT            m_bounds{};
    bool            m_presented{false};
    bool            m_behind{false};
};

/// Opts the process into per-monitor DPI awareness so the overlay rectangle and
/// the DIB are in physical pixels. Falls back gracefully on older systems.
void enablePerMonitorDpi();

} // namespace wsn
