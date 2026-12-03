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
#include "overlay.h"

#include <cstdio>

namespace wsn {

namespace {

const wchar_t * WINDOW_CLASS = L"WinSnowOverlay";

/// Registered once per process; the second call is a no-op.
bool registerWindowClass( HINSTANCE instance )
{
    static bool registered = false;

    if( registered ) {
        return true;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof( wc );
    wc.style = 0;
    wc.lpfnWndProc = Overlay::windowProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursor( nullptr, IDC_ARROW );
    wc.hbrBackground = nullptr;         // the DIB provides every pixel
    wc.lpszClassName = WINDOW_CLASS;

    if( RegisterClassExW( &wc ) == 0 ) {
        return false;
    }

    registered = true;
    return true;
}

/// The top level window that holds the desktop icons: Progman, or a WorkerW
/// on systems where the wallpaper host differs. Nothing above it but our
/// overlay is the "behind all windows" position.
HWND findDesktopHost()
{
    HWND host = nullptr;

    EnumWindows( []( HWND window, LPARAM param ) -> BOOL {
                     if( FindWindowExW( window, nullptr, L"SHELLDLL_DefView", nullptr ) != nullptr ) {
                         *reinterpret_cast<HWND *>( param ) = window;
                         return FALSE;
                     }

                     return TRUE;
                 },
                 reinterpret_cast<LPARAM>( &host ) );

    return host != nullptr ? host : GetShellWindow();
}

bool isOverlayWindow( HWND window )
{
    wchar_t name[32] = {};

    GetClassNameW( window, name, static_cast<int>( sizeof( name ) / sizeof( name[0] ) ) );

    return lstrcmpW( name, WINDOW_CLASS ) == 0;
}

} // namespace

Overlay::Overlay() = default;

Overlay::~Overlay()
{
    destroy();
}

const wchar_t * Overlay::windowClass()
{
    return WINDOW_CLASS;
}

bool Overlay::create( HINSTANCE instance, const RECT & bounds, const char * errorContext, bool behind )
{
    destroy();

    m_behind = behind;

    const int w = bounds.right - bounds.left;
    const int h = bounds.bottom - bounds.top;

    if( w <= 0 || h <= 0 ) {
        std::fprintf( stderr, "[winsnow] %s: empty rectangle\n", errorContext );
        return false;
    }

    if( !registerWindowClass( instance ) ) {
        std::fprintf( stderr, "[winsnow] %s: RegisterClassEx failed (%lu)\n",
                      errorContext, static_cast<unsigned long>( GetLastError() ) );
        return false;
    }

    // WS_EX_LAYERED      per-pixel alpha through UpdateLayeredWindow
    // WS_EX_TRANSPARENT  clicks and the mouse pass straight through
    // WS_EX_NOACTIVATE   never takes the focus, not even when clicked
    // WS_EX_TOOLWINDOW   no taskbar button, no Alt-Tab entry
    // WS_EX_TOPMOST      stays above normal windows (not in behind mode)
    DWORD exStyle = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW;

    if( !m_behind ) {
        exStyle |= WS_EX_TOPMOST;
    }

    m_window = CreateWindowExW( exStyle, WINDOW_CLASS, L"WinSnow",
                                WS_POPUP, bounds.left, bounds.top, w, h,
                                nullptr, nullptr, instance, nullptr );

    if( m_window == nullptr ) {
        std::fprintf( stderr, "[winsnow] %s: CreateWindowEx failed (%lu)\n",
                      errorContext, static_cast<unsigned long>( GetLastError() ) );
        return false;
    }

    m_dc = CreateCompatibleDC( nullptr );

    if( m_dc == nullptr ) {
        std::fprintf( stderr, "[winsnow] %s: CreateCompatibleDC failed (%lu)\n",
                      errorContext, static_cast<unsigned long>( GetLastError() ) );
        destroy();
        return false;
    }

    // A negative height makes the DIB top-down, so row 0 is the top row and the
    // renderer can write rows in order.
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof( BITMAPINFOHEADER );
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = -h;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    m_bitmap = CreateDIBSection( m_dc, &info, DIB_RGB_COLORS,
                                 reinterpret_cast<void **>( &m_pixels ), nullptr, 0 );

    if( m_bitmap == nullptr || m_pixels == nullptr ) {
        std::fprintf( stderr, "[winsnow] %s: CreateDIBSection failed (%lu)\n",
                      errorContext, static_cast<unsigned long>( GetLastError() ) );
        destroy();
        return false;
    }

    m_oldBitmap = static_cast<HBITMAP>( SelectObject( m_dc, m_bitmap ) );
    m_bounds = bounds;
    m_presented = false;

    // SW_SHOWNOACTIVATE: show without stealing the focus from the user's window.
    ShowWindow( m_window, SW_SHOWNOACTIVATE );

    applyZOrder();

    return true;
}

void Overlay::keepZOrder()
{
    if( m_behind ) {
        applyZOrder();
    }
}

void Overlay::applyZOrder()
{
    if( m_window == nullptr || !m_behind ) {
        return;
    }

    const UINT flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE;
    const HWND host = findDesktopHost();

    if( host == nullptr ) {
        SetWindowPos( m_window, HWND_BOTTOM, 0, 0, 0, 0, flags );
        return;
    }

    // Already right when only overlays (one per monitor) lie between the
    // desktop and this window; checking first keeps the 1 s refresh free of
    // window moves.
    for( HWND above = GetWindow( host, GW_HWNDPREV ); above != nullptr;
         above = GetWindow( above, GW_HWNDPREV ) ) {
        if( above == m_window ) {
            return;
        }

        if( !isOverlayWindow( above ) ) {
            break;
        }
    }

    // Go to the very bottom, then slide the desktop host just below this
    // window: the result is desktop, overlay, then every other window.
    SetWindowPos( m_window, HWND_BOTTOM, 0, 0, 0, 0, flags );
    SetWindowPos( host, m_window, 0, 0, 0, 0, flags );
}

void Overlay::destroy()
{
    if( m_dc != nullptr && m_oldBitmap != nullptr ) {
        SelectObject( m_dc, m_oldBitmap );
        m_oldBitmap = nullptr;
    }

    if( m_bitmap != nullptr ) {
        DeleteObject( m_bitmap );
        m_bitmap = nullptr;
    }

    if( m_dc != nullptr ) {
        DeleteDC( m_dc );
        m_dc = nullptr;
    }

    if( m_window != nullptr ) {
        DestroyWindow( m_window );
        m_window = nullptr;
    }

    m_pixels = nullptr;
    m_bounds = RECT{};
    m_presented = false;
}

bool Overlay::present()
{
    if( m_window == nullptr || m_dc == nullptr ) {
        return false;
    }

    POINT origin{ m_bounds.left, m_bounds.top };
    POINT source{ 0, 0 };
    SIZE size{ width(), height() };

    BLENDFUNCTION blend{};
    blend.BlendOp = AC_SRC_OVER;
    blend.BlendFlags = 0;
    blend.SourceConstantAlpha = 255;    // the alpha comes from the pixels
    blend.AlphaFormat = AC_SRC_ALPHA;   // pixels are premultiplied ARGB

    if( UpdateLayeredWindow( m_window, nullptr, &origin, &size, m_dc, &source, 0,
                             &blend, ULW_ALPHA ) == FALSE ) {
        if( !m_presented ) {
            std::fprintf( stderr, "[winsnow] UpdateLayeredWindow failed (%lu)\n",
                          static_cast<unsigned long>( GetLastError() ) );
        }
        return false;
    }

    m_presented = true;
    return true;
}

LRESULT CALLBACK Overlay::windowProc( HWND window, UINT message, WPARAM wparam, LPARAM lparam )
{
    switch( message ) {
        case WM_NCHITTEST:
            // Belt and braces: WS_EX_TRANSPARENT already makes the window
            // click-through, but a layered window is hit tested per pixel, so
            // answer HTTRANSPARENT here as well.
            return HTTRANSPARENT;

        case WM_ERASEBKGND:
            // The DIB is the only source of pixels.
            return 1;

        default:
            break;
    }

    return DefWindowProcW( window, message, wparam, lparam );
}

// ────────────────────────────────────────────────────────────────────────
// DPI awareness

void enablePerMonitorDpi()
{
    // Loaded dynamically: DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 needs a
    // recent SDK, and the fallbacks keep this working on Windows 7 and 8.
    using SetProcessDpiAwarenessContextFn = BOOL (WINAPI *)( HANDLE );
    using SetProcessDpiAwarenessFn = HRESULT (WINAPI *)( int );

    const HMODULE user32 = GetModuleHandleW( L"user32.dll" );

    if( user32 != nullptr ) {
        auto setContext = reinterpret_cast<SetProcessDpiAwarenessContextFn>(
            GetProcAddress( user32, "SetProcessDpiAwarenessContext" ) );

        if( setContext != nullptr ) {
            // -4 is DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
            if( setContext( reinterpret_cast<HANDLE>( static_cast<INT_PTR>( -4 ) ) ) != FALSE ) {
                return;
            }
        }
    }

    const HMODULE shcore = LoadLibraryW( L"shcore.dll" );

    if( shcore != nullptr ) {
        auto setAwareness = reinterpret_cast<SetProcessDpiAwarenessFn>(
            GetProcAddress( shcore, "SetProcessDpiAwareness" ) );

        if( setAwareness != nullptr ) {
            // 2 is PROCESS_PER_MONITOR_DPI_AWARE
            if( setAwareness( 2 ) == 0 ) {
                FreeLibrary( shcore );
                return;
            }
        }

        FreeLibrary( shcore );
    }

    SetProcessDPIAware();
}

} // namespace wsn
