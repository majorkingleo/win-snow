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

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace wsn {

/// One bitmap ready for blitting: premultiplied ARGB, row major,
/// `width * height` in `pixels`. A fully transparent pixel is 0.
struct Sprite
{
    int                        width{0};
    int                        height{0};
    std::vector<std::uint32_t> pixels;

    bool empty() const { return width <= 0 || height <= 0 || pixels.empty(); }
};

/// Parses XPM data that is already in memory (the resource form of the same
/// files) and returns it as a premultiplied ARGB bitmap.
bool loadXpmFromMemory( const char * data, std::size_t size,
                        int & width, int & height,
                        std::vector<std::uint32_t> & premul,
                        std::string * error = nullptr );

/// Reads an XPM file and returns it as a premultiplied ARGB bitmap.
///
/// The xsnow XPM files are C sources (`XPM_TYPE *snow0_xpm[] = { "3 3 2 1 ",
/// ... }`), so the string literals of the enabled preprocessor branches are
/// extracted. Both the plain `<name>.xpm` text form and the C source form work.
/// `error` is filled with a readable message when the file cannot be parsed.
bool loadXpmToARGB( const std::string & path,
                    int & width, int & height,
                    std::vector<std::uint32_t> & premul,
                    std::string * error = nullptr );

/// Loads the flake patterns and hands out tinted, scaled copies of them.
///
/// The patterns are parsed once; every `(id, scale, color)` combination is
/// rendered once and then reused for the whole run. Depth shading (`z`) is
/// deliberately *not* baked in here: it is one multiply per blitted pixel and
/// belongs to the renderer, so the cache stays small.
class SpriteCache
{
public:
    /// Loads `<directory>/flake0.xpm` ... flakeN.xpm, stopping at the first
    /// missing index. Returns false (and fills `error`) when flake0 is missing
    /// or any file fails to parse.
    bool load( const std::string & directory, std::string * error = nullptr );

    /// Builds a tinted, scaled sprite from a raw pattern. The Win32 build
    /// installs a GDI+ renderer so the edges are anti-aliased; without one the
    /// cache falls back to nearest neighbour scaling plus a tint.
    using SpriteRenderer = std::function<Sprite( const Sprite & pattern, int scale, std::uint32_t color )>;

    void setRenderer( SpriteRenderer renderer );

    /// Drops the rendered sprites but keeps the patterns; used when the colour
    /// changes so the cache does not grow with every setting the user tries.
    void clearRendered();

    /// True when a custom renderer is installed.
    bool hasRenderer() const { return static_cast<bool>( m_renderer ); }

    /// Tinted and scaled sprite; built on first request, then cached.
    const Sprite & get( int id, int scale, std::uint32_t color );

    /// Raw pattern as parsed from the XPM, without tint or scaling.
    const Sprite & pattern( int id ) const;

    /// Replaces the patterns with already parsed ones. Used by the Win32
    /// resource loader, which reads the same XPM files out of the executable.
    void setPatterns( std::vector<Sprite> patterns );

    /// Number of loaded patterns.
    int count() const { return static_cast<int>( m_patterns.size() ); }

    /// Number of rendered `(id, scale, color)` sprites.
    std::size_t cached() const { return m_cache.size(); }

    /// Sprite id for a pattern that fits a flake of depth `z`; every flake gets
    /// a stable id from the caller, this only clamps to the loaded range.
    int clampId( int id ) const;

private:
    struct Key
    {
        int           id;
        int           scale;
        std::uint32_t color;

        bool operator<( const Key & other ) const
        {
            if( id != other.id ) return id < other.id;
            if( scale != other.scale ) return scale < other.scale;
            return color < other.color;
        }
    };

    SpriteRenderer           m_renderer;
    std::vector<Sprite>      m_patterns;
    std::map<Key, Sprite>    m_cache;
    Sprite                   m_empty;
};

/// Scales a sprite by an integer factor with nearest neighbour sampling.
/// `scale` of 1 or less returns a copy.
Sprite scaleSprite( const Sprite & sprite, int scale );

/// Replaces the colour of a sprite with `color`, keeping its alpha.
/// `color` is 0x00RRGGBB; the result stays premultiplied.
Sprite tintSprite( const Sprite & sprite, std::uint32_t color );

} // namespace wsn
