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
// wsnow-wayland: a Wayland backend for the platform independent WinSnow engine.
//
// This is the Linux/Wayland equivalent of the Windows Overlay/Animator pair.
// It reuses the same particle engines and software renderer, but presents the
// result with the same technique ZSnoW uses: one wlr-layer-shell background
// surface per output, wl_shm double buffering and frame callbacks for pacing.
// There is no X11 and no per-frame pixmap copying.

#ifndef _GNU_SOURCE
#define _GNU_SOURCE   // memfd_create
#endif

#include "config.h"
#include "control.h"
#include "engine.h"
#include "flake.h"
#include "rain.h"
#include "renderer.h"
#include "window_provider.h"

#include <wayland-client.h>
#include "xdg-shell-client-protocol.h"
#include "wlr-layer-shell-unstable-v1-client-protocol.h"

#include <poll.h>
#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <vector>

#ifndef WINSNOW_RESOURCE_DIR
#define WINSNOW_RESOURCE_DIR "."
#endif

namespace wsn {
namespace wayland {
namespace {

constexpr std::uint32_t MAX_FRAME_STEP_MS = 250;
constexpr int STATS_INTERVAL_SECONDS = 5;

struct App;

struct Output
{
    App * app = nullptr;
    std::uint32_t registryName = 0;
    std::uint32_t index = 0;
    std::string name;
    bool haveName = false;
    bool configured = false;
    bool started = false;

    struct wl_output * wlOutput = nullptr;
    struct wl_surface * surface = nullptr;
    struct wl_region * inputRegion = nullptr;
    struct zwlr_layer_surface_v1 * layerSurface = nullptr;
    struct wl_callback * frameCallback = nullptr;

    int width = 0;      ///< surface-local (logical) size from the configure event
    int height = 0;
    int pixelWidth = 0; ///< buffer size in device pixels, width * scale
    int pixelHeight = 0;
    int scale = 1;      ///< wl_output.scale / wl_surface buffer scale

    // Placement and DPI, used to translate global window rectangles into this
    // output's layer coordinates and to turn centimetres into pixels.
    int outX = 0;               ///< wl_output.geometry x (global, logical)
    int outY = 0;
    int physicalWidthMm = 0;
    int physicalHeightMm = 0;
    int modeWidth = 0;          ///< current mode width in device pixels
    int modeHeight = 0;

    void * memory = nullptr;
    std::size_t memorySize = 0;
    int stride = 0;
    struct wl_buffer * buffers[2] = {nullptr, nullptr};
    bool busy[2] = {false, false};
    int front = 0;

    Engine snow;
    RainEngine rain;

    std::uint32_t lastTime = 0;
    bool haveLastTime = false;
};

struct App
{
    struct wl_display * display = nullptr;
    struct wl_registry * registry = nullptr;
    struct wl_compositor * compositor = nullptr;
    struct wl_shm * shm = nullptr;
    struct zwlr_layer_shell_v1 * layerShell = nullptr;

    Config config;
    SpriteCache cache;

    /// Re-read on a D-Bus `Reload`: the same file the settings window writes,
    /// with the command line flags still applied on top of it.
    std::string     configPath;
    ConfigOverrides overrides;

    std::vector<std::unique_ptr<Output>> outputs;
    std::uint64_t frames = 0;
    bool running = true;

    /// Window rectangles for lying snow; null when the feature is off or no
    /// transport is available.
    std::unique_ptr<WindowProvider> provider;
    std::vector<WindowRect>         lastWindows;
    bool                            haveWindows{false};

    /// org.winsnow.Control, independent of the provider: a reload must be
    /// possible while lying snow is off, since that change may switch it on.
    std::unique_ptr<Control> control;

    // Frame statistics, logged from the render path (which is where frames
    // actually happen). The idle path in mainLoop only logs when nothing has
    // been rendered for a while.
    std::chrono::steady_clock::time_point statsSince = std::chrono::steady_clock::now();
    std::uint64_t statsFrames = 0;

    /// WSNOW_FRAME_STATS=1: also report how often the compositor is late, how
    /// late, and the worst wall clock time spent rendering. A gap between two
    /// frame callbacks is the compositor's, not ours; this makes it visible.
    bool                                  frameStats{false};
    std::chrono::steady_clock::time_point lastFrame{};
    bool                                  haveLastFrame{false};
    std::uint64_t                         gapCount{0};
    std::uint64_t                         gapFrames{0};
    double                                gapMax{0.0};
    double                                renderMax{0.0};
};

// ─────────────────────────────────────────────────────────────────────────
// Small helpers

std::string toLower( std::string text )
{
    for( char & c : text ) {
        c = static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) );
    }

    return text;
}

bool isIgnored( const Config & config, const Output & output )
{
    const std::string indexText = std::to_string( output.index );
    const std::string name = toLower( output.name );

    for( const std::string & candidate : config.ignore_monitors ) {
        const std::string lower = toLower( candidate );

        if( lower == name || lower == indexText ) {
            return true;
        }
    }

    return false;
}

std::uint32_t randomSeed()
{
    static std::random_device device;

    const auto now = std::chrono::steady_clock::now().time_since_epoch().count();

    return static_cast<std::uint32_t>(
        now ^ (static_cast<long long>( device() ) << 17) ^ static_cast<long long>( ::getpid() ) );
}

// ─────────────────────────────────────────────────────────────────────────
// Forward declarations used by the listeners

void requestFrame( Output & output );
void renderFrame( Output & output, std::uint32_t time );
void createLayerSurface( Output & output );
void configureOutput( Output & output );
void destroyOutput( Output & output );

// ─────────────────────────────────────────────────────────────────────────
// wl_buffer release

void bufferRelease( void * data, struct wl_buffer * buffer )
{
    auto * output = static_cast<Output *>( data );

    if( buffer == output->buffers[0] ) {
        output->busy[0] = false;
    } else if( buffer == output->buffers[1] ) {
        output->busy[1] = false;
    }
}

const struct wl_buffer_listener bufferListener = { bufferRelease };

// ─────────────────────────────────────────────────────────────────────────
// wl_shm double buffering, mirroring ZSnoW's DoubleBuffer

bool createBuffers( Output & output, int width, int height )
{
    // Drop the old buffers first; createBuffers is called on (re)configure.
    for( struct wl_buffer * & buffer : output.buffers ) {
        if( buffer != nullptr ) {
            wl_buffer_destroy( buffer );
            buffer = nullptr;
        }
    }

    if( output.memory != nullptr ) {
        munmap( output.memory, output.memorySize );
        output.memory = nullptr;
    }

    output.memorySize = 0;
    output.stride = 0;
    output.busy[0] = output.busy[1] = false;
    output.front = 0;

    if( width <= 0 || height <= 0 ) {
        return false;
    }

    const int stride = width * 4;
    const std::size_t oneSize = static_cast<std::size_t>( stride ) * static_cast<std::size_t>( height );
    const std::size_t totalSize = oneSize * 2;

    const int fd = memfd_create( "wsnow", MFD_CLOEXEC );

    if( fd < 0 ) {
        std::fprintf( stderr, "[wsnow] memfd_create failed: %s\n", std::strerror( errno ) );
        return false;
    }

    if( ftruncate( fd, static_cast<off_t>( totalSize ) ) != 0 ) {
        std::fprintf( stderr, "[wsnow] ftruncate failed: %s\n", std::strerror( errno ) );
        close( fd );
        return false;
    }

    void * memory = mmap( nullptr, totalSize, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0 );

    if( memory == MAP_FAILED ) {
        std::fprintf( stderr, "[wsnow] mmap failed: %s\n", std::strerror( errno ) );
        close( fd );
        return false;
    }

    std::memset( memory, 0, totalSize );

    struct wl_shm_pool * pool = wl_shm_create_pool( output.app->shm, fd, static_cast<std::int32_t>( totalSize ) );
    close( fd );

    if( pool == nullptr ) {
        std::fprintf( stderr, "[wsnow] wl_shm_create_pool failed\n" );
        munmap( memory, totalSize );
        return false;
    }

    struct wl_buffer * first =
        wl_shm_pool_create_buffer( pool, 0, width, height, stride, WL_SHM_FORMAT_ARGB8888 );
    struct wl_buffer * second =
        wl_shm_pool_create_buffer( pool, static_cast<std::int32_t>( oneSize ),
                                   width, height, stride, WL_SHM_FORMAT_ARGB8888 );
    wl_shm_pool_destroy( pool );

    if( first == nullptr || second == nullptr ) {
        if( first != nullptr ) {
            wl_buffer_destroy( first );
        }

        if( second != nullptr ) {
            wl_buffer_destroy( second );
        }

        munmap( memory, totalSize );
        std::fprintf( stderr, "[wsnow] wl_shm_pool_create_buffer failed\n" );
        return false;
    }

    wl_buffer_add_listener( first, &bufferListener, &output );
    wl_buffer_add_listener( second, &bufferListener, &output );

    output.memory = memory;
    output.memorySize = totalSize;
    output.stride = stride;
    output.buffers[0] = first;
    output.buffers[1] = second;
    output.busy[0] = output.busy[1] = false;
    output.front = 0;

    return true;
}

// ─────────────────────────────────────────────────────────────────────────
// Frame pacing

void frameDone( void * data, struct wl_callback * callback, std::uint32_t time )
{
    auto * output = static_cast<Output *>( data );

    output->frameCallback = nullptr;
    wl_callback_destroy( callback );

    if( !output->app->running || !output->started ) {
        return;
    }

    renderFrame( *output, time );
}

const struct wl_callback_listener frameListener = { frameDone };

void requestFrame( Output & output )
{
    if( output.frameCallback != nullptr ) {
        return;
    }

    output.frameCallback = wl_surface_frame( output.surface );
    wl_callback_add_listener( output.frameCallback, &frameListener, &output );
}

void renderFrame( Output & output, std::uint32_t time )
{
    App & app = *output.app;

    const auto rendered = std::chrono::steady_clock::now();

    if( app.frameStats ) {
        if( app.haveLastFrame ) {
            const double gap = std::chrono::duration<double>( rendered - app.lastFrame ).count() * 1000.0;

            if( gap > 50.0 ) {
                ++app.gapCount;
                app.gapFrames += static_cast<std::uint64_t>( gap / 16.7 );

                if( gap > app.gapMax ) {
                    app.gapMax = gap;
                }
            }
        }

        app.lastFrame = rendered;
        app.haveLastFrame = true;
    }

    double dt = 0.0;

    if( output.haveLastTime ) {
        std::int32_t delta = static_cast<std::int32_t>( time - output.lastTime );

        if( delta < 0 ) {
            delta = 0;
        }

        if( delta > static_cast<std::int32_t>( MAX_FRAME_STEP_MS ) ) {
            delta = static_cast<std::int32_t>( MAX_FRAME_STEP_MS );
        }

        dt = static_cast<double>( delta ) / 1000.0;
    }

    output.lastTime = time;
    output.haveLastTime = true;

    // The back buffer is free: the compositor released it before sending the
    // frame callback for the front buffer.
    const int back = 1 - output.front;
    auto * pixels = reinterpret_cast<std::uint32_t *>(
        reinterpret_cast<std::uint8_t *>( output.memory )
        + static_cast<std::size_t>( back ) * static_cast<std::size_t>( output.stride ) * static_cast<std::size_t>( output.pixelHeight ) );

    // The engine runs in device pixels so a scale=2 output is as dense as a
    // scale=1 one, matching the Windows physical-pixel overlays.
    if( app.config.type == ParticleType::Rain ) {
        output.rain.update( dt, output.pixelWidth, output.pixelHeight );
        renderRain( output.rain, pixels, output.pixelWidth, output.pixelHeight, app.config.color );
    } else {
        output.snow.update( dt, output.pixelWidth, output.pixelHeight );
        render( output.snow, app.cache, pixels, output.pixelWidth, output.pixelHeight, app.config.color );
    }

    wl_surface_attach( output.surface, output.buffers[back], 0, 0 );
    output.busy[back] = true;
    output.front = back;

    // Damage is in surface-local (logical) coordinates; the buffer scale turns
    // it into the full device-pixel buffer.
    wl_surface_damage( output.surface, 0, 0, output.width, output.height );

    requestFrame( output );
    wl_surface_commit( output.surface );

    ++app.frames;

    if( app.frameStats ) {
        const double render = std::chrono::duration<double>(
                                  std::chrono::steady_clock::now() - rendered ).count() * 1000.0;

        if( render > app.renderMax ) {
            app.renderMax = render;
        }
    }

    // The animation is driven by frame callbacks, so this is the only place
    // that reliably sees every frame. Report the rate once every interval.
    const auto now = std::chrono::steady_clock::now();
    const double since = std::chrono::duration_cast<std::chrono::milliseconds>(
                             now - app.statsSince ).count() / 1000.0;

    if( since >= STATS_INTERVAL_SECONDS ) {
        if( since > 0.0 ) {
            std::fprintf( stderr, "[wsnow] %.0f fps (%llu frames)\n",
                          static_cast<double>( app.frames - app.statsFrames ) / since,
                          static_cast<unsigned long long>( app.frames ) );
        }

        if( app.frameStats ) {
            std::fprintf( stderr, "[wsnow] stutter: %llu gap(s) > 50 ms, worst %.1f ms, "
                                  "%llu frames lost, render worst %.2f ms\n",
                          static_cast<unsigned long long>( app.gapCount ), app.gapMax,
                          static_cast<unsigned long long>( app.gapFrames ), app.renderMax );
        }

        app.gapCount = 0;
        app.gapFrames = 0;
        app.gapMax = 0.0;
        app.renderMax = 0.0;

        app.statsSince = now;
        app.statsFrames = app.frames;
    }
}

// ─────────────────────────────────────────────────────────────────────────
// wlr_layer_shell

void layerConfigure( void * data, struct zwlr_layer_surface_v1 * layerSurface,
                     std::uint32_t serial, std::uint32_t width, std::uint32_t height )
{
    auto * output = static_cast<Output *>( data );

    zwlr_layer_surface_v1_ack_configure( layerSurface, serial );

    if( width == 0 || height == 0 ) {
        return;
    }

    const int scale = std::max( output->scale, 1 );
    const int pixelWidth = static_cast<int>( width ) * scale;
    const int pixelHeight = static_cast<int>( height ) * scale;

    if( output->width == static_cast<int>( width )
        && output->height == static_cast<int>( height )
        && output->memory != nullptr ) {
        return;
    }

    if( !createBuffers( *output, pixelWidth, pixelHeight ) ) {
        std::fprintf( stderr, "[wsnow] cannot create buffers for output %s\n", output->name.c_str() );
        return;
    }

    output->width = static_cast<int>( width );
    output->height = static_cast<int>( height );
    output->pixelWidth = pixelWidth;
    output->pixelHeight = pixelHeight;

    if( !output->started ) {
        output->started = true;

        // Attach one buffer first; the frame callback cycle starts from there.
        wl_surface_attach( output->surface, output->buffers[0], 0, 0 );
        output->busy[0] = true;
        output->front = 0;

        requestFrame( *output );
        wl_surface_commit( output->surface );
    }
}

void layerClosed( void * data, struct zwlr_layer_surface_v1 * )
{
    auto * output = static_cast<Output *>( data );

    std::fprintf( stderr, "[wsnow] output %s closed\n", output->name.c_str() );
    output->started = false;
}

const struct zwlr_layer_surface_v1_listener layerSurfaceListener = {
    layerConfigure,
    layerClosed
};

void createLayerSurface( Output & output )
{
    App & app = *output.app;

    output.surface = wl_compositor_create_surface( app.compositor );

    // Tell the compositor that the buffer is in device pixels, so a scale=2
    // output gets a crisp 2x buffer instead of an upscaled logical one.
    wl_surface_set_buffer_scale( output.surface, std::max( output.scale, 1 ) );

    // An empty input region makes the whole surface click-through.
    output.inputRegion = wl_compositor_create_region( app.compositor );
    wl_surface_set_input_region( output.surface, output.inputRegion );

    // BACKGROUND keeps the snow between the wallpaper and the windows (the
    // xsnow look); with --behind-windows off it is drawn on the OVERLAY layer
    // so it lies on top of everything, like the Windows topmost mode.
    const std::uint32_t layer = app.config.behind_windows
        ? ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND
        : ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY;

    output.layerSurface = zwlr_layer_shell_v1_get_layer_surface(
        app.layerShell, output.surface, output.wlOutput, layer, "wsnow" );

    zwlr_layer_surface_v1_add_listener( output.layerSurface, &layerSurfaceListener, &output );
    zwlr_layer_surface_v1_set_anchor( output.layerSurface,
                                      ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP
                                      | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM
                                      | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT
                                      | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT );
    zwlr_layer_surface_v1_set_size( output.layerSurface, 0, 0 );
    wl_surface_commit( output.surface );

    std::fprintf( stderr, "[wsnow] layer surface created for output %s (scale %d)\n",
                  output.name.empty() ? "(unnamed)" : output.name.c_str(),
                  std::max( output.scale, 1 ) );
}

// ─────────────────────────────────────────────────────────────────────────
// wl_output

void outputGeometry( void * data, struct wl_output *,
                     std::int32_t x, std::int32_t y,
                     std::int32_t physicalWidth, std::int32_t physicalHeight,
                     std::int32_t, const char *, const char *, std::int32_t )
{
    auto * output = static_cast<Output *>( data );

    output->outX = x;
    output->outY = y;
    output->physicalWidthMm = physicalWidth;
    output->physicalHeightMm = physicalHeight;
}

void outputMode( void * data, struct wl_output *, std::uint32_t flags,
                 std::int32_t width, std::int32_t height, std::int32_t )
{
    if( (flags & WL_OUTPUT_MODE_CURRENT) == 0 ) {
        return;
    }

    auto * output = static_cast<Output *>( data );

    output->modeWidth = width;
    output->modeHeight = height;
}

void outputDone( void * data, struct wl_output * )
{
    auto * output = static_cast<Output *>( data );

    if( output->configured ) {
        return;
    }

    output->configured = true;

    if( isIgnored( output->app->config, *output ) ) {
        std::fprintf( stderr, "[wsnow] ignoring output %s (index %u)\n",
                      output->name.empty() ? "(unnamed)" : output->name.c_str(), output->index );
        return;
    }

    createLayerSurface( *output );
}

void outputScale( void * data, struct wl_output *, std::int32_t factor )
{
    auto * output = static_cast<Output *>( data );

    // wl_output.scale arrives before the initial done event, so this is known
    // when the layer surface and its buffers are created.
    output->scale = (factor > 0) ? factor : 1;
}

void outputName( void * data, struct wl_output *, const char * name )
{
    auto * output = static_cast<Output *>( data );

    output->name = (name != nullptr) ? name : "";
    output->haveName = true;
}

void outputDescription( void *, struct wl_output *, const char * )
{
}

const struct wl_output_listener outputListener = {
    outputGeometry,
    outputMode,
    outputDone,
    outputScale,
    outputName,
    outputDescription
};

// ─────────────────────────────────────────────────────────────────────────
// Per-output engine setup and teardown

/// Device pixels per inch, from the current mode and the physical size. Falls
/// back to 96 when the compositor does not report a physical size.
double outputDpi( const Output & output )
{
    if( output.physicalWidthMm > 0 && output.modeWidth > 0 ) {
        return static_cast<double>( output.modeWidth ) * 25.4
             / static_cast<double>( output.physicalWidthMm );
    }

    return 96.0;
}

void configureOutput( Output & output )
{
    const Config & config = output.app->config;

    const bool lying = config.lying_snow && config.type == ParticleType::Snow;

    EngineParams snowParams;
    snowParams.maxParticles = config.particles;
    snowParams.speed = config.speed;
    snowParams.scale = config.scale;
    snowParams.patternCount = output.app->cache.count();
    snowParams.lyingSnow = lying;
    // centimetres -> inches -> device pixels, like the Windows build.
    snowParams.pileHeight = std::max( 1.0, config.snow_height_cm / 2.54 * outputDpi( output ) );
    output.snow.configure( snowParams );
    output.snow.setSeed( randomSeed() );

    RainParams rainParams;
    rainParams.maxParticles = config.particles * 2;
    rainParams.speed = config.speed;
    output.rain.configure( rainParams );
    output.rain.setSeed( randomSeed() );
}

/// Feeds a global window snapshot to every output's pile model, translating the
/// rectangles into that output's layer-local device pixels first.
void updateLedges( App & app, const std::vector<WindowRect> & globalWindows )
{
    if( !app.config.lying_snow || app.config.type != ParticleType::Snow ) {
        return;
    }

    for( auto & output : app.outputs ) {
        std::vector<WindowRect> local;
        local.reserve( globalWindows.size() );

        const int scale = std::max( output->scale, 1 );

        for( const WindowRect & window : globalWindows ) {
            WindowRect rect;
            rect.id = window.id;
            rect.left   = static_cast<int>( std::lround( ( window.left   - output->outX ) * scale ) );
            rect.top    = static_cast<int>( std::lround( ( window.top    - output->outY ) * scale ) );
            rect.right  = static_cast<int>( std::lround( ( window.right  - output->outX ) * scale ) );
            rect.bottom = static_cast<int>( std::lround( ( window.bottom - output->outY ) * scale ) );

            if( rect.right <= 0 || rect.bottom <= 0 ||
                rect.left >= output->pixelWidth || rect.top >= output->pixelHeight ) {
                continue;   // fully off this output
            }

            local.push_back( rect );
        }

        std::vector<Ledge> ledges = buildLedges( local, output->pixelWidth,
                                                 output->pixelHeight,
                                                 app.config.behind_windows );
        output->snow.piles().setLedges( ledges, &local );
    }
}

/// Pulls any new snapshot from the provider and feeds it to the outputs.
void drainProvider( App & app )
{
    if( !app.provider ) {
        return;
    }

    WindowSnapshot snapshot;

    if( app.provider->takeSnapshot( snapshot ) ) {
        app.lastWindows = std::move( snapshot.windows );
        app.haveWindows = true;
        updateLedges( app, app.lastWindows );
    }
}

/// Tears down the layer surface and its buffers, keeping the wl_output
/// binding. Used on unplug and when a reload changes the layer or the monitor
/// filter.
void destroySurface( Output & output )
{
    if( output.frameCallback != nullptr ) {
        wl_callback_destroy( output.frameCallback );
        output.frameCallback = nullptr;
    }

    for( struct wl_buffer * & buffer : output.buffers ) {
        if( buffer != nullptr ) {
            wl_buffer_destroy( buffer );
            buffer = nullptr;
        }
    }

    if( output.memory != nullptr ) {
        munmap( output.memory, output.memorySize );
        output.memory = nullptr;
    }

    if( output.layerSurface != nullptr ) {
        zwlr_layer_surface_v1_destroy( output.layerSurface );
        output.layerSurface = nullptr;
    }

    if( output.inputRegion != nullptr ) {
        wl_region_destroy( output.inputRegion );
        output.inputRegion = nullptr;
    }

    if( output.surface != nullptr ) {
        wl_surface_destroy( output.surface );
        output.surface = nullptr;
    }

    output.width = 0;
    output.height = 0;
    output.pixelWidth = 0;
    output.pixelHeight = 0;
    output.memorySize = 0;
    output.stride = 0;
    output.busy[0] = false;
    output.busy[1] = false;
    output.front = 0;
    output.haveLastTime = false;
    output.started = false;
}

/// Rebuilds every layer surface. The presentation layer is chosen when the
/// surface is created, so a change to `--behind-windows` or to the monitor
/// filter needs new ones rather than an update.
void rebuildSurfaces( App & app )
{
    for( auto & output : app.outputs ) {
        destroySurface( *output );

        if( isIgnored( app.config, *output ) ) {
            std::fprintf( stderr, "[wsnow] reload: ignoring output %s (index %u)\n",
                          output->name.empty() ? "(unnamed)" : output->name.c_str(),
                          output->index );
            continue;
        }

        // The output geometry was delivered long ago; only the surface is new.
        output->configured = true;
        createLayerSurface( *output );
    }
}

/// (Re)creates the window provider after a reload. The rectangles already known
/// are kept: the provider only sends a new snapshot when a window changes.
void recreateProvider( App & app )
{
    app.provider.reset();

    if( !app.config.lying_snow || app.config.type != ParticleType::Snow ) {
        std::fprintf( stderr, "[wsnow] reload: lying snow is off\n" );
        return;
    }

    bool enabled = false;
    app.provider = createWindowProvider( app.config, &enabled );

    if( app.provider ) {
        std::fprintf( stderr, "[wsnow] reload: window provider: %s\n", app.provider->name() );
    } else {
        std::fprintf( stderr, "[wsnow] reload: lying snow requested but no window provider is "
                              "available; snow falls without piles\n" );
    }

    if( app.provider && app.haveWindows ) {
        updateLedges( app, app.lastWindows );
    }
}

/// Re-reads the configuration file and applies it without a restart. Command
/// line flags still win over the file, exactly as at startup.
void reloadFromDisk( App & app )
{
    Config config;

    if( !loadConfig( config, app.configPath ) ) {
        std::fprintf( stderr, "[wsnow] reload: cannot read '%s', keeping the running configuration\n",
                      app.configPath.c_str() );
        return;
    }

    applyOverrides( config, app.overrides );

    const Config & old = app.config;

    const bool surfacesChange = config.behind_windows != old.behind_windows
                             || config.ignore_monitors != old.ignore_monitors;
    const bool providerChange = config.lying_snow != old.lying_snow
                             || config.type != old.type
                             || config.window_provider != old.window_provider;

    app.config = config;

    std::fprintf( stderr, "[wsnow] reload: type=%s particles=%d speed=%.2f scale=%d color=%06X "
                          "lying=%s height=%.1fcm behind=%s\n",
                  particleTypeName( config.type ), config.particles, config.speed, config.scale,
                  config.color, config.lying_snow ? "on" : "off", config.snow_height_cm,
                  config.behind_windows ? "on" : "off" );

    for( auto & output : app.outputs ) {
        configureOutput( *output );
    }

    if( surfacesChange ) {
        rebuildSurfaces( app );
    }

    if( providerChange ) {
        recreateProvider( app );
    }
}

void destroyOutput( Output & output )
{
    destroySurface( output );

    if( output.wlOutput != nullptr ) {
        wl_output_destroy( output.wlOutput );
        output.wlOutput = nullptr;
    }

    output.configured = false;
}

// ─────────────────────────────────────────────────────────────────────────
// wl_registry

void registryGlobal( void * data, struct wl_registry * registry, std::uint32_t name,
                     const char * interface, std::uint32_t version )
{
    auto * app = static_cast<App *>( data );

    if( std::strcmp( interface, wl_compositor_interface.name ) == 0 ) {
        app->compositor = static_cast<struct wl_compositor *>(
            wl_registry_bind( registry, name, &wl_compositor_interface, std::min<std::uint32_t>( version, 6 ) ) );
    } else if( std::strcmp( interface, wl_shm_interface.name ) == 0 ) {
        app->shm = static_cast<struct wl_shm *>(
            wl_registry_bind( registry, name, &wl_shm_interface, std::min<std::uint32_t>( version, 1 ) ) );
    } else if( std::strcmp( interface, zwlr_layer_shell_v1_interface.name ) == 0 ) {
        app->layerShell = static_cast<struct zwlr_layer_shell_v1 *>(
            wl_registry_bind( registry, name, &zwlr_layer_shell_v1_interface, std::min<std::uint32_t>( version, 4 ) ) );
    } else if( std::strcmp( interface, wl_output_interface.name ) == 0 ) {
        auto output = std::make_unique<Output>();
        output->app = app;
        output->registryName = name;
        output->index = static_cast<std::uint32_t>( app->outputs.size() );
        output->wlOutput = static_cast<struct wl_output *>(
            wl_registry_bind( registry, name, &wl_output_interface, std::min<std::uint32_t>( version, 4 ) ) );

        wl_output_add_listener( output->wlOutput, &outputListener, output.get() );

        // Configure now so an output that is plugged in while the animation
        // runs (or one found at startup) has the right engine settings.
        configureOutput( *output );

        app->outputs.push_back( std::move( output ) );
    }
}

void registryRemove( void * data, struct wl_registry *, std::uint32_t name )
{
    auto * app = static_cast<App *>( data );

    for( auto it = app->outputs.begin(); it != app->outputs.end(); ++it ) {
        if( ( *it )->registryName != name ) {
            continue;
        }

        destroyOutput( **it );
        app->outputs.erase( it );
        return;
    }
}

const struct wl_registry_listener registryListener = {
    registryGlobal,
    registryRemove
};

// ─────────────────────────────────────────────────────────────────────────
// Main loop (the Wayland equivalent of Animator + the message pump)

int mainLoop( App & app, int quitAfterMs )
{
    const int fd = wl_display_get_fd( app.display );
    const auto start = std::chrono::steady_clock::now();
    auto lastTick = start;
    auto lastStats = start;
    std::uint64_t lastFrames = 0;

    while( app.running ) {
        // Drain anything already queued before blocking.
        while( wl_display_prepare_read( app.display ) != 0 ) {
            if( wl_display_dispatch_pending( app.display ) < 0 ) {
                app.running = false;
                break;
            }
        }

        if( !app.running ) {
            break;
        }

        wl_display_flush( app.display );

        struct pollfd fds[3] = {};
        int count = 0;
        fds[count].fd = fd;
        fds[count].events = POLLIN;
        ++count;

        // Both are looked up every iteration: a reload can replace the
        // provider. The control channel shares libdbus' session connection
        // with the D-Bus provider, so the descriptor is usually the same one
        // and is polled once.
        const int providerFd = app.provider ? app.provider->pollFd() : -1;
        const int controlFd = ( app.control && app.control->pollFd() != providerFd )
                                  ? app.control->pollFd() : -1;

        if( providerFd >= 0 ) {
            fds[count].fd = providerFd;
            fds[count].events = POLLIN;
            ++count;
        }

        if( controlFd >= 0 ) {
            fds[count].fd = controlFd;
            fds[count].events = POLLIN;
            ++count;
        }

        int timeout = -1;

        if( quitAfterMs > 0 ) {
            const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                                     std::chrono::steady_clock::now() - start ).count();
            const long remaining = quitAfterMs - static_cast<long>( elapsed );

            if( remaining <= 0 ) {
                wl_display_cancel_read( app.display );
                break;
            }

            timeout = static_cast<int>( std::min<long>( remaining, 1000 ) );
        } else {
            timeout = STATS_INTERVAL_SECONDS * 1000;
        }

        const int pollResult = poll( fds, count, timeout );

        if( pollResult < 0 ) {
            if( errno == EINTR ) {
                wl_display_cancel_read( app.display );
                continue;
            }

            std::fprintf( stderr, "[wsnow] poll failed: %s\n", std::strerror( errno ) );
            wl_display_cancel_read( app.display );
            break;
        }

        // The Wayland socket. When it did not fire we still hold the read lock
        // and have to release it before the next prepare_read().
        if( (fds[0].revents & (POLLIN | POLLERR | POLLHUP)) != 0 ) {
            if( wl_display_read_events( app.display ) < 0 ) {
                app.running = false;
                break;
            }

            if( wl_display_dispatch_pending( app.display ) < 0 ) {
                app.running = false;
                break;
            }
        } else {
            wl_display_cancel_read( app.display );
        }

        // The window provider's own socket (FIFO, D-Bus; pull providers have
        // none and are driven by tick() below). It is pumped every iteration:
        // libdbus can already have read a message into its queue (during a
        // blocking call), so the socket alone is not a reliable trigger.
        if( app.provider ) {
            app.provider->onReadable();
        }

        if( app.control && controlFd >= 0 ) {
            app.control->onReadable();
        }

        if( pollResult == 0 && app.provider ) {
            const auto now = std::chrono::steady_clock::now();
            const double dt = std::chrono::duration<double>( now - lastTick ).count();
            lastTick = now;
            app.provider->tick( dt );
        }

        if( pollResult == 0 ) {
            // The sockets have been idle for the whole timeout. When the
            // animation is running this never happens (frame callbacks keep it
            // busy), so it means no frames are being delivered: report it once.
            const auto now = std::chrono::steady_clock::now();

            if( quitAfterMs <= 0
                && std::chrono::duration_cast<std::chrono::seconds>( now - lastStats ).count() >= STATS_INTERVAL_SECONDS ) {
                if( app.frames == lastFrames ) {
                    std::fprintf( stderr, "[wsnow] no frames for %d s, still waiting for the compositor\n",
                                  STATS_INTERVAL_SECONDS );
                }

                lastStats = now;
                lastFrames = app.frames;
            }
        }

        drainProvider( app );

        if( app.control && app.control->takeReloadRequest() ) {
            reloadFromDisk( app );
        }
    }

    return 0;
}

// ─────────────────────────────────────────────────────────────────────────

int run( int argc, char ** argv )
{
    ConfigOverrides overrides;

    if( !parseArgs( argc, argv, overrides ) ) {
        return 1;   // usage was printed, or the arguments were invalid
    }

    Config config;
    const std::string configPath = overrides.config_path ? *overrides.config_path : defaultConfigPath();

    if( !loadConfig( config, configPath ) ) {
        std::fprintf( stderr, "[wsnow] configuration '%s' could not be read, using defaults\n",
                      configPath.c_str() );
    }

    applyOverrides( config, overrides );

    App app;
    app.config = config;
    app.configPath = configPath;
    app.overrides = overrides;
    app.frameStats = std::getenv( "WSNOW_FRAME_STATS" ) != nullptr;

    const std::string pixmapDir = std::string( WINSNOW_RESOURCE_DIR ) + "/pixmaps";
    std::string error;

    if( !app.cache.load( pixmapDir, &error ) ) {
        std::fprintf( stderr, "[wsnow] cannot load flake patterns from %s: %s\n",
                      pixmapDir.c_str(), error.c_str() );
        return 1;
    }

    std::fprintf( stderr, "[wsnow] loaded %d flake patterns\n", app.cache.count() );

    app.display = wl_display_connect( nullptr );

    if( app.display == nullptr ) {
        std::fprintf( stderr, "[wsnow] cannot connect to the Wayland display\n" );
        return 1;
    }

    app.registry = wl_display_get_registry( app.display );
    wl_registry_add_listener( app.registry, &registryListener, &app );

    if( wl_display_roundtrip( app.display ) < 0 ) {
        std::fprintf( stderr, "[wsnow] Wayland roundtrip failed\n" );
        return 1;
    }

    if( app.compositor == nullptr || app.shm == nullptr ) {
        std::fprintf( stderr, "[wsnow] the compositor exposes no wl_compositor/wl_shm\n" );
        return 1;
    }

    if( app.layerShell == nullptr ) {
        std::fprintf( stderr, "[wsnow] the compositor does not support zwlr_layer_shell_v1 "
                              "(needed to draw behind the windows)\n" );
        return 1;
    }

    // Deliver the wl_output initial state (name, done, ...).
    if( wl_display_roundtrip( app.display ) < 0 ) {
        std::fprintf( stderr, "[wsnow] Wayland roundtrip failed\n" );
        return 1;
    }

    if( app.outputs.empty() ) {
        std::fprintf( stderr, "[wsnow] no outputs found\n" );
        return 1;
    }

    std::fprintf( stderr, "[wsnow] %zu output(s), type=%s particles=%d speed=%.2f scale=%d color=%06X, layer=%s\n",
                  app.outputs.size(), particleTypeName( config.type ), config.particles,
                  config.speed, config.scale, config.color,
                  config.behind_windows ? "background" : "overlay" );

    // Independent of the window provider: a reload may be what turns lying
    // snow (and with it the provider) on or off.
    app.control = createControl();

    if( config.lying_snow && config.type == ParticleType::Snow ) {
        bool enabled = false;
        app.provider = createWindowProvider( config, &enabled );

        if( app.provider ) {
            std::fprintf( stderr, "[wsnow] window provider: %s\n", app.provider->name() );
        } else {
            std::fprintf( stderr, "[wsnow] lying snow requested but no window provider is "
                                  "available; snow falls without piles\n" );
        }
    }

    const int quitAfterMs = overrides.quit_after_ms.value_or( -1 );
    const int rc = mainLoop( app, quitAfterMs );

    // Tear the layers down in reverse order so the surfaces go away cleanly.
    for( auto & output : app.outputs ) {
        destroyOutput( *output );
    }

    app.outputs.clear();

    if( app.layerShell != nullptr ) {
        zwlr_layer_shell_v1_destroy( app.layerShell );
        app.layerShell = nullptr;
    }

    if( app.shm != nullptr ) {
        wl_shm_destroy( app.shm );
        app.shm = nullptr;
    }

    if( app.compositor != nullptr ) {
        wl_compositor_destroy( app.compositor );
        app.compositor = nullptr;
    }

    if( app.registry != nullptr ) {
        wl_registry_destroy( app.registry );
        app.registry = nullptr;
    }

    if( app.display != nullptr ) {
        wl_display_disconnect( app.display );
        app.display = nullptr;
    }

    return rc;
}

} // namespace
} // namespace wayland
} // namespace wsn

int main( int argc, char ** argv )
{
    return wsn::wayland::run( argc, argv );
}
