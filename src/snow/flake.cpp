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
#include "flake.h"

#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace wsn {

namespace {

// ────────────────────────────────────────────────────────────────────────
// Preprocessor state while scanning the C source form of the XPM.

struct ConditionalState
{
    bool parent_active{true};
    bool branch_active{true};   // current branch is the active one
    bool taken{false};          // an earlier branch was already active
};

/// Returns the string literals of one line, honouring `#if 0` blocks.
///
/// The xsnow XPM files are C arrays; flake2.xpm carries a disabled 16x13
/// variant inside `#if 0 ... #else ... #endif`. Reading the literals of the
/// disabled branch would pick the wrong header, so conditionals are tracked.
void appendLiterals( const std::string & line,
                     std::vector<ConditionalState> & stack,
                     std::vector<std::string> & out )
{
    const std::string::size_type first = line.find_first_not_of( " \t\r" );

    if( first != std::string::npos && line[first] == '#' ) {
        std::istringstream directive( line.substr( first + 1 ) );
        std::string keyword;
        directive >> keyword;

        if( keyword == "if" ) {
            std::string condition;
            directive >> condition;

            ConditionalState state;
            state.parent_active = stack.empty() ? true : (stack.back().parent_active && stack.back().branch_active);
            state.branch_active = (condition != "0");
            state.taken = state.branch_active;

            stack.push_back( state );
            return;
        }

        if( keyword == "ifdef" || keyword == "ifndef" ) {
            ConditionalState state;
            state.parent_active = stack.empty() ? true : (stack.back().parent_active && stack.back().branch_active);
            state.branch_active = true;
            state.taken = true;

            stack.push_back( state );
            return;
        }

        if( keyword == "else" ) {
            if( !stack.empty() ) {
                ConditionalState & state = stack.back();
                state.branch_active = !state.taken;
                state.taken = true;
            }
            return;
        }

        if( keyword == "elif" ) {
            if( !stack.empty() ) {
                ConditionalState & state = stack.back();
                state.branch_active = !state.taken;
                state.taken = state.taken || state.branch_active;
            }
            return;
        }

        if( keyword == "endif" ) {
            if( !stack.empty() ) {
                stack.pop_back();
            }
            return;
        }

        return;
    }

    for( const ConditionalState & state : stack ) {
        if( !state.parent_active || !state.branch_active ) {
            return;
        }
    }

    std::string::size_type position = 0;

    while( (position = line.find( '"', position )) != std::string::npos ) {
        const std::string::size_type end = line.find( '"', position + 1 );

        if( end == std::string::npos ) {
            break;
        }

        out.push_back( line.substr( position + 1, end - position - 1 ) );
        position = end + 1;
    }
}

// ────────────────────────────────────────────────────────────────────────
// Colour names

std::uint32_t parseHex( const std::string & text )
{
    std::uint32_t value = 0;

    for( const char c : text ) {
        if( !std::isxdigit( static_cast<unsigned char>( c ) ) ) {
            return 0;
        }

        value <<= 4;
        value |= static_cast<std::uint32_t>( std::isdigit( static_cast<unsigned char>( c ) )
                                             ? c - '0'
                                             : std::tolower( static_cast<unsigned char>( c ) ) - 'a' + 10 );
    }

    return value;
}

bool equalsIgnoreCase( const std::string & a, const char * b )
{
    std::string::size_type i = 0;

    for( ; i < a.size(); ++i ) {
        if( b[i] == '\0' ) {
            return false;
        }

        if( std::tolower( static_cast<unsigned char>( a[i] ) ) != std::tolower( static_cast<unsigned char>( b[i] ) ) ) {
            return false;
        }
    }

    return b[i] == '\0';
}

/// Parses a colour specification from an XPM colour line.
/// Returns false for `None`/`Transparent` (the pixel is transparent).
bool parseXpmColor( const std::string & spec, std::uint32_t & argb )
{
    if( spec.empty() || equalsIgnoreCase( spec, "none" ) || equalsIgnoreCase( spec, "transparent" ) ) {
        argb = 0;
        return false;
    }

    if( spec[0] == '#' ) {
        const std::string digits = spec.substr( 1 );

        if( digits.size() == 3 ) {
            // #RGB -> #RRGGBB
            const std::uint32_t r = parseHex( digits.substr( 0, 1 ) );
            const std::uint32_t g = parseHex( digits.substr( 1, 1 ) );
            const std::uint32_t b = parseHex( digits.substr( 2, 1 ) );
            argb = 0xFF000000 | (r * 17 << 16) | (g * 17 << 8) | (b * 17);
            return true;
        }

        if( digits.size() == 6 ) {
            argb = 0xFF000000 | parseHex( digits );
            return true;
        }

        if( digits.size() == 12 ) {
            const std::uint32_t r = parseHex( digits.substr( 0, 4 ) ) >> 8;
            const std::uint32_t g = parseHex( digits.substr( 4, 4 ) ) >> 8;
            const std::uint32_t b = parseHex( digits.substr( 8, 4 ) ) >> 8;
            argb = 0xFF000000 | (r << 16) | (g << 8) | b;
            return true;
        }

        argb = 0xFF000000;
        return true;
    }

    static const std::map<std::string, std::uint32_t> named = {
        { "black",       0xFF000000 },
        { "white",       0xFFFFFFFF },
        { "red",         0xFFFF0000 },
        { "green",       0xFF00FF00 },
        { "blue",        0xFF0000FF },
        { "yellow",      0xFFFFFF00 },
        { "cyan",        0xFF00FFFF },
        { "magenta",     0xFFFF00FF },
        { "gray",        0xFF808080 },
        { "grey",        0xFF808080 },
        { "darkgray",    0xFF404040 },
        { "darkgrey",    0xFF404040 },
        { "lightgray",   0xFFC0C0C0 },
        { "lightgrey",   0xFFC0C0C0 },
        { "orange",      0xFFFFA500 },
        { "brown",       0xFFA52A2A },
    };

    std::string key = spec;
    for( char & c : key ) {
        c = static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) );
    }

    const auto it = named.find( key );

    // Unknown names are opaque black rather than a hard error: the sprite
    // cache replaces the colour anyway, only the alpha matters.
    argb = (it != named.end()) ? it->second : 0xFF000000;
    return true;
}

/// Splits a colour definition line into its key and colour specification.
/// The form is `<key> c <colour>`, where `<key>` is exactly `charsPerPixel`
/// characters long and may contain spaces.
bool splitColorLine( const std::string & line, int charsPerPixel,
                     std::string & key, std::string & spec )
{
    if( static_cast<int>( line.size() ) < charsPerPixel ) {
        return false;
    }

    key = line.substr( 0, static_cast<std::size_t>( charsPerPixel ) );

    std::string::size_type position = static_cast<std::string::size_type>( charsPerPixel );

    while( position < line.size() && std::isspace( static_cast<unsigned char>( line[position] ) ) ) {
        ++position;
    }

    // The colour type selector: c (colour), g (grayscale) or m (mono).
    if( position >= line.size() ) {
        return false;
    }

    const char type = static_cast<char>( std::tolower( static_cast<unsigned char>( line[position] ) ) );

    if( type != 'c' && type != 'g' && type != 'm' ) {
        return false;
    }

    ++position;

    while( position < line.size() && std::isspace( static_cast<unsigned char>( line[position] ) ) ) {
        ++position;
    }

    spec = line.substr( position );
    return true;
}

} // namespace

// ────────────────────────────────────────────────────────────────────────
// XPM parsing

namespace {

/// Splits a blob into lines and collects the literals of the enabled
/// preprocessor branches.
void collectLiterals( const char * data, std::size_t size, std::vector<std::string> & out )
{
    std::vector<ConditionalState> stack;

    std::string line;

    for( std::size_t i = 0; i < size; ++i ) {
        const char c = data[i];

        if( c == '\n' ) {
            appendLiterals( line, stack, out );
            line.clear();
        } else if( c != '\r' ) {
            line += c;
        }
    }

    if( !line.empty() ) {
        appendLiterals( line, stack, out );
    }
}

/// Turns the collected literals into a premultiplied ARGB bitmap.
bool parseLiterals( const std::vector<std::string> & literals, const std::string & source,
                    int & width, int & height,
                    std::vector<std::uint32_t> & premul,
                    std::string * error )
{
    auto fail = [error]( const std::string & message ) {
        if( error ) {
            *error = message;
        }
        return false;
    };

    if( literals.empty() ) {
        return fail( source + " contains no XPM string literals" );
    }

    std::istringstream header( literals.front() );

    int columns = 0;
    int rows = 0;
    int colors = 0;
    int charsPerPixel = 0;

    if( !(header >> columns >> rows >> colors >> charsPerPixel) ) {
        return fail( source + ": bad XPM header '" + literals.front() + "'" );
    }

    if( columns <= 0 || rows <= 0 || colors <= 0 || charsPerPixel <= 0 ) {
        return fail( source + ": invalid XPM geometry" );
    }

    const std::size_t colorStart = 1;
    const std::size_t pixelStart = colorStart + static_cast<std::size_t>( colors );
    const std::size_t pixelEnd = pixelStart + static_cast<std::size_t>( rows );

    if( literals.size() < pixelEnd ) {
        return fail( source + ": truncated XPM, expected "
                     + std::to_string( pixelEnd ) + " literals, found "
                     + std::to_string( literals.size() ) );
    }

    std::map<std::string, std::uint32_t> palette;

    for( std::size_t i = colorStart; i < pixelStart; ++i ) {
        std::string key;
        std::string spec;

        if( !splitColorLine( literals[i], charsPerPixel, key, spec ) ) {
            return fail( source + ": bad colour line '" + literals[i] + "'" );
        }

        std::uint32_t argb = 0;
        parseXpmColor( spec, argb );
        palette[key] = argb;
    }

    width = columns;
    height = rows;
    premul.assign( static_cast<std::size_t>( columns ) * static_cast<std::size_t>( rows ), 0 );

    for( int y = 0; y < rows; ++y ) {
        const std::string & row = literals[pixelStart + static_cast<std::size_t>( y )];

        for( int x = 0; x < columns; ++x ) {
            const std::string::size_type offset = static_cast<std::string::size_type>( x ) * static_cast<std::string::size_type>( charsPerPixel );

            if( offset + static_cast<std::string::size_type>( charsPerPixel ) > row.size() ) {
                continue;   // short row: leave the pixel transparent
            }

            const auto it = palette.find( row.substr( offset, static_cast<std::size_t>( charsPerPixel ) ) );

            if( it == palette.end() ) {
                continue;
            }

            const std::uint32_t argb = it->second;
            const std::uint32_t alpha = argb >> 24;

            if( alpha == 0 ) {
                continue;
            }

            // Premultiply, so the value can be blended straight into the DIB.
            const std::uint32_t r = ((argb >> 16) & 0xFF) * alpha / 255;
            const std::uint32_t g = ((argb >> 8) & 0xFF) * alpha / 255;
            const std::uint32_t b = (argb & 0xFF) * alpha / 255;

            premul[static_cast<std::size_t>( y ) * static_cast<std::size_t>( columns ) + static_cast<std::size_t>( x )] =
                (alpha << 24) | (r << 16) | (g << 8) | b;
        }
    }

    return true;
}

} // namespace

bool loadXpmFromMemory( const char * data, std::size_t size,
                        int & width, int & height,
                        std::vector<std::uint32_t> & premul,
                        std::string * error )
{
    if( data == nullptr || size == 0 ) {
        if( error ) {
            *error = "empty XPM data";
        }
        return false;
    }

    std::vector<std::string> literals;
    collectLiterals( data, size, literals );

    return parseLiterals( literals, "<memory>", width, height, premul, error );
}

bool loadXpmToARGB( const std::string & path,
                    int & width, int & height,
                    std::vector<std::uint32_t> & premul,
                    std::string * error )
{
    std::ifstream file( path, std::ios::in | std::ios::binary );

    if( !file ) {
        if( error ) {
            *error = "cannot open '" + path + "'";
        }
        return false;
    }

    std::string text( (std::istreambuf_iterator<char>( file )), std::istreambuf_iterator<char>() );

    std::vector<std::string> literals;
    collectLiterals( text.data(), text.size(), literals );

    return parseLiterals( literals, "'" + path + "'", width, height, premul, error );
}

// ────────────────────────────────────────────────────────────────────────
// Sprite operations

Sprite scaleSprite( const Sprite & sprite, int scale )
{
    if( scale <= 1 || sprite.empty() ) {
        return sprite;
    }

    Sprite scaled;
    scaled.width = sprite.width * scale;
    scaled.height = sprite.height * scale;
    scaled.pixels.resize( static_cast<std::size_t>( scaled.width ) * static_cast<std::size_t>( scaled.height ), 0 );

    for( int y = 0; y < scaled.height; ++y ) {
        const int sourceY = y / scale;

        for( int x = 0; x < scaled.width; ++x ) {
            const int sourceX = x / scale;

            scaled.pixels[static_cast<std::size_t>( y ) * static_cast<std::size_t>( scaled.width ) + static_cast<std::size_t>( x )] =
                sprite.pixels[static_cast<std::size_t>( sourceY ) * static_cast<std::size_t>( sprite.width ) + static_cast<std::size_t>( sourceX )];
        }
    }

    return scaled;
}

Sprite tintSprite( const Sprite & sprite, std::uint32_t color )
{
    Sprite tinted;
    tinted.width = sprite.width;
    tinted.height = sprite.height;
    tinted.pixels.assign( sprite.pixels.size(), 0 );

    const std::uint32_t red = (color >> 16) & 0xFF;
    const std::uint32_t green = (color >> 8) & 0xFF;
    const std::uint32_t blue = color & 0xFF;

    for( std::size_t i = 0; i < sprite.pixels.size(); ++i ) {
        const std::uint32_t alpha = sprite.pixels[i] >> 24;

        if( alpha == 0 ) {
            continue;
        }

        // Premultiplied result: colour times coverage.
        const std::uint32_t r = red * alpha / 255;
        const std::uint32_t g = green * alpha / 255;
        const std::uint32_t b = blue * alpha / 255;

        tinted.pixels[i] = (alpha << 24) | (r << 16) | (g << 8) | b;
    }

    return tinted;
}

// ────────────────────────────────────────────────────────────────────────
// SpriteCache

bool SpriteCache::load( const std::string & directory, std::string * error )
{
    namespace fs = std::filesystem;

    m_patterns.clear();
    m_cache.clear();

    for( int id = 0; ; ++id ) {
        const fs::path path = fs::path( directory ) / ( "flake" + std::to_string( id ) + ".xpm" );

        if( !fs::exists( path ) ) {
            break;
        }

        Sprite sprite;
        std::string message;

        if( !loadXpmToARGB( path.string(), sprite.width, sprite.height, sprite.pixels, &message ) ) {
            if( error ) {
                *error = message;
            }
            m_patterns.clear();
            return false;
        }

        m_patterns.push_back( std::move( sprite ) );
    }

    if( m_patterns.empty() ) {
        if( error ) {
            *error = "no flake patterns found in '" + directory + "'";
        }
        return false;
    }

    return true;
}

void SpriteCache::setRenderer( SpriteRenderer renderer )
{
    m_renderer = std::move( renderer );
    m_cache.clear();
}

void SpriteCache::clearRendered()
{
    m_cache.clear();
}

void SpriteCache::setPatterns( std::vector<Sprite> patterns )
{
    m_patterns = std::move( patterns );
    m_cache.clear();
}

const Sprite & SpriteCache::pattern( int id ) const
{
    if( id < 0 || id >= static_cast<int>( m_patterns.size() ) ) {
        return m_empty;
    }

    return m_patterns[static_cast<std::size_t>( id )];
}

int SpriteCache::clampId( int id ) const
{
    if( m_patterns.empty() ) {
        return 0;
    }

    const int last = static_cast<int>( m_patterns.size() ) - 1;

    if( id < 0 ) {
        return 0;
    }

    if( id > last ) {
        return last;
    }

    return id;
}

const Sprite & SpriteCache::get( int id, int scale, std::uint32_t color )
{
    const int safeId = clampId( id );
    const int safeScale = (scale < 1) ? 1 : scale;

    const Key key{ safeId, safeScale, color & 0x00FFFFFF };

    const auto it = m_cache.find( key );

    if( it != m_cache.end() ) {
        return it->second;
    }

    const Sprite & raw = m_patterns[static_cast<std::size_t>( safeId )];

    Sprite rendered = m_renderer ? m_renderer( raw, safeScale, key.color )
                                 : tintSprite( scaleSprite( raw, safeScale ), key.color );

    if( rendered.empty() ) {
        // A failing renderer must not leave a hole on screen.
        rendered = tintSprite( scaleSprite( raw, safeScale ), key.color );
    }

    const auto inserted = m_cache.emplace( key, std::move( rendered ) );
    return inserted.first->second;
}

} // namespace wsn
