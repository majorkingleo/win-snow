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
#include "sprite_gdiplus.h"

#include "logging.h"

#include <windows.h>

// gdiplus.h defines VOID and PROPID in a way that collides with windows.h;
// FOX uses the same workaround.
#define VOID void
#define PROPID ULONG
#include <gdiplus.h>
#undef PROPID
#undef VOID

#include <algorithm>
#include <cstring>

namespace wsn {

namespace {

/// A sprite larger than this is certainly a bug, not a snowflake.
constexpr int MAX_SPRITE_SIZE = 512;

/// Circles overlap slightly so adjacent pattern pixels join into one shape
/// instead of looking like loose dots.
constexpr float DIAMETER_FACTOR = 1.3f;

struct GdiPlusSession
{
    ULONG_PTR token{0};
    bool      started{false};

    GdiPlusSession()
    {
        Gdiplus::GdiplusStartupInput input;
        started = (Gdiplus::GdiplusStartup( &token, &input, nullptr ) == Gdiplus::Ok);
    }

    ~GdiPlusSession()
    {
        if( started ) {
            Gdiplus::GdiplusShutdown( token );
        }
    }
};

GdiPlusSession & session()
{
    static GdiPlusSession instance;

    return instance;
}

/// GDI+ is documented to work on premultiplied alpha, but the value it leaves
/// in a DIB section is not guaranteed by the ABI. A pixel whose colour exceeds
/// its alpha would be invalid for the compositor, so it is fixed up here.
void normalisePremultiplied( std::uint32_t * pixels, std::size_t count )
{
    for( std::size_t i = 0; i < count; ++i ) {
        const std::uint32_t pixel = pixels[i];
        const std::uint32_t alpha = (pixel >> 24) & 0xFFu;

        const std::uint32_t red   = (pixel >> 16) & 0xFFu;
        const std::uint32_t green = (pixel >>  8) & 0xFFu;
        const std::uint32_t blue  = (pixel      ) & 0xFFu;

        if( red <= alpha && green <= alpha && blue <= alpha ) {
            continue;
        }

        pixels[i] = (alpha << 24)
                  | ((red   * alpha / 255u) << 16)
                  | ((green * alpha / 255u) <<  8)
                  |  (blue  * alpha / 255u);
    }
}

} // namespace

bool initGdiPlus()
{
    const bool started = session().started;

    if( !started ) {
        logMessage( "GDI+ is unavailable, falling back to the plain sprite renderer" );
    }

    return started;
}

Sprite renderSpriteGdiPlus( const Sprite & pattern, int scale, std::uint32_t color )
{
    if( pattern.empty() || scale < 1 || !session().started ) {
        return {};
    }

    const int width = pattern.width * scale;
    const int height = pattern.height * scale;

    if( width <= 0 || height <= 0 || width > MAX_SPRITE_SIZE || height > MAX_SPRITE_SIZE ) {
        return {};
    }

    // A top-down 32 bpp DIB is the only buffer GDI+ writes premultiplied ARGB
    // into without an extra copy.
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof( BITMAPINFOHEADER );
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    HDC dc = CreateCompatibleDC( nullptr );

    if( dc == nullptr ) {
        return {};
    }

    void * bits = nullptr;
    HBITMAP bitmap = CreateDIBSection( dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0 );

    if( bitmap == nullptr || bits == nullptr ) {
        if( bitmap != nullptr ) {
            DeleteObject( bitmap );
        }
        DeleteDC( dc );
        return {};
    }

    HBITMAP previous = static_cast<HBITMAP>( SelectObject( dc, bitmap ) );

    std::memset( bits, 0, static_cast<std::size_t>( width ) * static_cast<std::size_t>( height ) * sizeof( std::uint32_t ) );

    {
        Gdiplus::Graphics graphics( dc );

        if( graphics.GetLastStatus() == Gdiplus::Ok ) {
            graphics.SetSmoothingMode( Gdiplus::SmoothingModeAntiAlias );
            graphics.SetPixelOffsetMode( Gdiplus::PixelOffsetModeHalf );
            graphics.SetCompositingMode( Gdiplus::CompositingModeSourceOver );
            graphics.Clear( Gdiplus::Color( 0, 0, 0, 0 ) );

            Gdiplus::SolidBrush brush( Gdiplus::Color( 255,
                                                       static_cast<BYTE>( (color >> 16) & 0xFF ),
                                                       static_cast<BYTE>( (color >>  8) & 0xFF ),
                                                       static_cast<BYTE>(  color        & 0xFF ) ) );

            const float diameter = static_cast<float>( scale ) * DIAMETER_FACTOR;
            const float radius = diameter * 0.5f;
            const float step = static_cast<float>( scale );

            for( int y = 0; y < pattern.height; ++y ) {
                for( int x = 0; x < pattern.width; ++x ) {
                    if( (pattern.pixels[static_cast<std::size_t>( y ) * static_cast<std::size_t>( pattern.width )
                                        + static_cast<std::size_t>( x )] >> 24) == 0 ) {
                        continue;
                    }

                    const float centreX = (static_cast<float>( x ) + 0.5f) * step;
                    const float centreY = (static_cast<float>( y ) + 0.5f) * step;

                    graphics.FillEllipse( &brush, centreX - radius, centreY - radius, diameter, diameter );
                }
            }
        }
    }

    Sprite sprite;
    sprite.width = width;
    sprite.height = height;

    const std::size_t count = static_cast<std::size_t>( width ) * static_cast<std::size_t>( height );
    const std::uint32_t * source = static_cast<const std::uint32_t *>( bits );

    sprite.pixels.assign( source, source + count );

    SelectObject( dc, previous );
    DeleteObject( bitmap );
    DeleteDC( dc );

    normalisePremultiplied( sprite.pixels.data(), sprite.pixels.size() );

    return sprite;
}

} // namespace wsn
