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
#include "app.h"

#include "flake_resources.h"
#include "logging.h"
#include "renderer.h"
#include "sprite_gdiplus.h"
#include "window_scan.h"

#include <shellapi.h>
#include <wtsapi32.h>

#include <filesystem>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <random>

namespace wsn {

namespace {

const wchar_t * CONTROL_CLASS = L"WinSnowControl";

// How often the window positions are read again; short enough that a pile
// follows a dragged window, long enough that the scan stays unnoticeable.
constexpr double WINDOW_SCAN_SECONDS = 0.1;

/// Identifier of the virtual desktop that is shown now, as Explorer keeps it in
/// the registry. Empty when there is none (a single desktop that was never
/// switched), which is a value of its own.
std::vector<unsigned char> currentDesktopId()
{
    std::vector<unsigned char> id( 64 );
    DWORD size = static_cast<DWORD>( id.size() );

    const LONG result = RegGetValueW( HKEY_CURRENT_USER,
                                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\VirtualDesktops",
                                      L"CurrentVirtualDesktop", RRF_RT_REG_BINARY, nullptr, id.data(), &size );

    if( result != ERROR_SUCCESS ) {
        return {};
    }

    id.resize( size );

    return id;
}

/// One entry of the monitor enumeration.
struct MonitorEntry
{
    std::string  name;          ///< "\\.\DISPLAY1"
    std::string  shortName;     ///< "DISPLAY1"
    RECT         work{};
    int          index{0};
    int          dpi{96};
};

std::string wideToUtf8( const wchar_t * text )
{
    if( text == nullptr || *text == L'\0' ) {
        return {};
    }

    const int length = WideCharToMultiByte( CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr );

    if( length <= 1 ) {
        return {};
    }

    std::string result( static_cast<std::size_t>( length - 1 ), '\0' );
    WideCharToMultiByte( CP_UTF8, 0, text, -1, result.data(), length, nullptr, nullptr );

    return result;
}

std::string toLower( std::string text )
{
    for( char & c : text ) {
        c = static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) );
    }

    return text;
}

/// "\\.\DISPLAY1" -> "DISPLAY1"
std::string shortMonitorName( const std::string & name )
{
    const std::string::size_type position = name.find_last_of( '\\' );

    if( position == std::string::npos ) {
        return name;
    }

    return name.substr( position + 1 );
}

/// Effective DPI of a monitor. shcore.dll is looked up at run time so the
/// engine does not depend on it being importable by the toolchain.
int monitorDpi( HMONITOR monitor )
{
    using GetDpiForMonitorFn = HRESULT ( WINAPI * )( HMONITOR, int, UINT *, UINT * );

    static const GetDpiForMonitorFn function = []() -> GetDpiForMonitorFn {
        const HMODULE module = LoadLibraryW( L"shcore.dll" );

        if( module == nullptr ) {
            return nullptr;
        }

        return reinterpret_cast<GetDpiForMonitorFn>(
            reinterpret_cast<void *>( GetProcAddress( module, "GetDpiForMonitor" ) ) );
    }();

    UINT dpiX = 0;
    UINT dpiY = 0;

    // 0 is MDT_EFFECTIVE_DPI.
    if( function != nullptr && SUCCEEDED( function( monitor, 0, &dpiX, &dpiY ) ) && dpiX > 0 ) {
        return static_cast<int>( dpiX );
    }

    return 96;
}

BOOL CALLBACK collectMonitor( HMONITOR monitor, HDC, LPRECT, LPARAM parameter )
{
    auto * entries = reinterpret_cast<std::vector<MonitorEntry> *>( parameter );

    MONITORINFOEXW info{};
    info.cbSize = sizeof( info );

    if( GetMonitorInfoW( monitor, &info ) == FALSE ) {
        return TRUE;
    }

    MonitorEntry entry;
    entry.name = wideToUtf8( info.szDevice );
    entry.shortName = shortMonitorName( entry.name );
    entry.work = info.rcWork;
    entry.index = static_cast<int>( entries->size() );
    entry.dpi = monitorDpi( monitor );

    entries->push_back( entry );

    return TRUE;
}

std::vector<MonitorEntry> enumerateMonitors()
{
    std::vector<MonitorEntry> entries;

    EnumDisplayMonitors( nullptr, nullptr, collectMonitor, reinterpret_cast<LPARAM>( &entries ) );

    return entries;
}

/// A monitor is skipped when `--ignore` names it, by device name, by short name
/// or by its zero based index.
bool isIgnored( const std::vector<std::string> & ignore,
                const std::string & name,
                const std::string & shortName,
                int index )
{
    const std::string lowerName = toLower( name );
    const std::string lowerShort = toLower( shortName );
    const std::string indexText = std::to_string( index );

    for( const std::string & candidate : ignore ) {
        const std::string lower = toLower( candidate );

        if( lower == lowerName || lower == lowerShort || lower == indexText ) {
            return true;
        }
    }

    return false;
}

std::uint32_t randomSeed()
{
    // A fixed seed would show the same snowfall on every start; mix the clock
    // with the process id instead.
    const auto now = std::chrono::steady_clock::now().time_since_epoch().count();

    std::random_device device;

    return static_cast<std::uint32_t>( now ^ (static_cast<long long>( device() ) << 17) ^ GetCurrentProcessId() );
}

LRESULT CALLBACK controlWindowProc( HWND window, UINT message, WPARAM wparam, LPARAM lparam )
{
    auto * app = reinterpret_cast<SnowApp *>( GetWindowLongPtrW( window, GWLP_USERDATA ) );

    if( app == nullptr ) {
        return DefWindowProcW( window, message, wparam, lparam );
    }

    if( message != 0 && message == reloadConfigMessage() ) {
        app->reloadConfig();
        return 0;
    }

    switch( message ) {
        case WM_WTSSESSION_CHANGE:
            // A locked or disconnected session cannot show anything, so the
            // loop is parked instead of rendering into an invisible window.
            if( wparam == WTS_SESSION_LOCK || wparam == WTS_SESSION_LOGOFF ) {
                logMessage( "session locked, pausing" );
                app->setPaused( true );
            } else if( wparam == WTS_SESSION_UNLOCK ) {
                logMessage( "session unlocked, resuming" );
                app->setPaused( false );
            }
            return 0;

        case WM_POWERBROADCAST:
            if( wparam == PBT_APMSUSPEND ) {
                app->setPaused( true );
            } else if( wparam == PBT_APMRESUMEAUTOMATIC || wparam == PBT_APMRESUMESUSPEND ) {
                app->setPaused( false );
            }
            return 0;

        case WM_ENDSESSION:
            app->setPaused( true );
            return 0;

        case WM_WINSNOW_TRAY:
            switch( static_cast<UINT>( lparam ) ) {
                case WM_RBUTTONUP:
                case WM_CONTEXTMENU:
                    app->showTrayMenu();
                    return 0;

                case WM_LBUTTONDBLCLK:
                    app->togglePause();
                    return 0;

                default:
                    return 0;
            }

        case WM_COMMAND:
            app->onTrayCommand( LOWORD( wparam ) );
            return 0;

        default:
            if( message != 0 && message == taskbarCreatedMessage() ) {
                logMessage( "explorer restarted, re-adding the tray icon" );
                app->refreshTrayIcon();
                return 0;
            }
            break;
    }

    return DefWindowProcW( window, message, wparam, lparam );
}

bool registerControlClass( HINSTANCE instance )
{
    static bool registered = false;

    if( registered ) {
        return true;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof( wc );
    wc.lpfnWndProc = controlWindowProc;
    wc.hInstance = instance;
    wc.lpszClassName = CONTROL_CLASS;

    if( RegisterClassExW( &wc ) == 0 ) {
        return false;
    }

    registered = true;
    return true;
}

} // namespace

SnowApp::SnowApp() = default;

SnowApp::~SnowApp()
{
    stop();
}

UINT reloadConfigMessage()
{
    static const UINT id = RegisterWindowMessageW( L"WinSnow.ReloadConfig" );

    return id;
}

const wchar_t * controlWindowTitle()
{
    return L"WinSnowControl";
}

bool SnowApp::start( HINSTANCE instance, const Config & config,
                     const std::string & configPath, const ConfigOverrides & overrides,
                     std::string * error )
{
    m_instance = instance;
    m_config = config;
    m_configPath = configPath;
    m_overrides = overrides;

    if( !loadFlakesFromResources( instance, m_cache, error ) ) {
        return false;
    }


    // Anti-aliased sprites are pre-rendered once per (pattern, scale, colour);
    // without GDI+ the cache falls back to its own nearest neighbour renderer.
    if( initGdiPlus() ) {
        m_cache.setRenderer( renderSpriteGdiPlus );
    }


    if( !createControlWindow( error ) ) {
        return false;
    }

    createTray();

    createLayers();

    m_animator = std::make_unique<Animator>( [this]( double dt ) { frame( dt ); } );
    m_animator->start( 60.0 );

    m_started = true;

    return true;
}

void SnowApp::createTray()
{
    // The icon is rendered from the largest flake pattern, so the tray shows
    // the same snow that is falling.
    int largest = 0;

    for( int id = 1; id < m_cache.count(); ++id ) {
        if( m_cache.pattern( id ).width > m_cache.pattern( largest ).width ) {
            largest = id;
        }
    }

    const Sprite iconSprite = m_cache.get( largest, 4, m_config.color );

    m_trayIcon = createIconFromSprite( iconSprite, 32 );

    if( m_trayIcon == nullptr ) {
        logMessage( "cannot build the tray icon" );
        return;
    }

    if( !m_tray.add( m_control, WM_WINSNOW_TRAY, m_trayIcon, L"WinSnow" ) ) {
        return;
    }

    m_trayMenu = CreatePopupMenu();

    if( m_trayMenu == nullptr ) {
        logMessage( "cannot create the tray menu" );
        return;
    }

    AppendMenuW( m_trayMenu, MF_STRING, TRAY_PAUSE, m_animator && m_animator->paused() ? L"Resume" : L"Pause" );
    AppendMenuW( m_trayMenu, MF_STRING, TRAY_RELOAD, L"Reload configuration" );
    AppendMenuW( m_trayMenu, MF_STRING, TRAY_SETTINGS, L"Settings..." );
    AppendMenuW( m_trayMenu, MF_SEPARATOR, 0, nullptr );
    AppendMenuW( m_trayMenu, MF_STRING, TRAY_QUIT, L"Quit" );
}

void SnowApp::refreshTrayIcon()
{
    m_tray.reAdd();
}

void SnowApp::togglePause()
{
    const bool paused = !this->paused();

    setPaused( paused );

    logMessage( paused ? "paused" : "resumed" );

    if( m_trayMenu != nullptr ) {
        ModifyMenuW( m_trayMenu, TRAY_PAUSE, MF_BYCOMMAND | MF_STRING, TRAY_PAUSE,
                     paused ? L"Resume" : L"Pause" );
    }

    m_tray.setTooltip( paused ? L"WinSnow (paused)" : L"WinSnow" );
}

void SnowApp::showTrayMenu()
{
    if( m_trayMenu == nullptr || m_control == nullptr ) {
        return;
    }

    POINT cursor{};
    GetCursorPos( &cursor );

    // Without this the menu stays on screen when the user clicks elsewhere.
    SetForegroundWindow( m_control );

    TrackPopupMenu( m_trayMenu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, cursor.x, cursor.y,
                    0, m_control, nullptr );

    // Documented workaround for the "menu does not close" bug.
    PostMessageW( m_control, WM_NULL, 0, 0 );
}

void SnowApp::onTrayCommand( unsigned command )
{
    switch( command ) {
        case TRAY_PAUSE:
            togglePause();
            break;

        case TRAY_RELOAD:
            reloadConfig();
            break;

        case TRAY_SETTINGS:
            logMessage( "settings requested" );
            requestSettings();
            break;

        case TRAY_QUIT:
            logMessage( "quit requested from the tray" );
            PostQuitMessage( 0 );
            break;

        default:
            break;
    }
}

void SnowApp::stop()
{
    if( m_animator ) {
        m_animator->stop();
        m_animator.reset();
    }

    destroyLayers();

    m_tray.remove();

    if( m_trayMenu != nullptr ) {
        DestroyMenu( m_trayMenu );
        m_trayMenu = nullptr;
    }

    if( m_trayIcon != nullptr ) {
        DestroyIcon( m_trayIcon );
        m_trayIcon = nullptr;
    }

    if( m_control != nullptr ) {
        WTSUnRegisterSessionNotification( m_control );
        DestroyWindow( m_control );
        m_control = nullptr;
    }

    m_started = false;
}

bool SnowApp::createControlWindow( std::string * error )
{
    if( m_control != nullptr ) {
        return true;
    }

    if( !registerControlClass( m_instance ) ) {
        if( error ) {
            *error = "cannot register the control window class";
        }
        return false;
    }

    // A hidden *top level* window, not a message-only one: message-only windows
    // are excluded from broadcasts such as WM_DISPLAYCHANGE, and the settings
    // application has to find this window by name.
    m_control = CreateWindowExW( WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, CONTROL_CLASS,
                                 controlWindowTitle(), WS_POPUP,
                                 0, 0, 0, 0, nullptr, nullptr, m_instance, nullptr );

    if( m_control == nullptr ) {
        if( error ) {
            *error = "cannot create the control window";
        }
        return false;
    }

    // The window procedure uses this to reach the application.
    SetWindowLongPtrW( m_control, GWLP_USERDATA, reinterpret_cast<LONG_PTR>( this ) );

    // Ask for the session lock/unlock notifications; without them the app would
    // keep drawing into a locked session.
    if( WTSRegisterSessionNotification( m_control, NOTIFY_FOR_THIS_SESSION ) == FALSE ) {
        logMessage( "session notifications unavailable (%lu), lock detection is off",
                    static_cast<unsigned long>( GetLastError() ) );
    }

    return true;
}

void SnowApp::setPaused( bool paused )
{
    if( m_animator ) {
        m_animator->setPaused( paused );
    }
}

bool SnowApp::paused() const
{
    return m_animator ? m_animator->paused() : false;
}

void SnowApp::requestSettings()
{
    namespace fs = std::filesystem;

    // The settings application lives next to this executable so the zipped
    // build directory stays self-contained.
    std::vector<wchar_t> module( MAX_PATH );
    DWORD length = GetModuleFileNameW( nullptr, module.data(), static_cast<DWORD>( module.size() ) );

    while( length == module.size() ) {
        module.resize( module.size() * 2 );
        length = GetModuleFileNameW( nullptr, module.data(), static_cast<DWORD>( module.size() ) );
    }

    if( length == 0 ) {
        logMessage( "cannot locate the application directory" );
        return;
    }

    const fs::path applicationPath( std::wstring( module.data(), length ) );
    const fs::path directory = applicationPath.parent_path();
    const fs::path settingsPath = directory / L"wsnow-settings.exe";

    std::error_code ignored;

    if( fs::exists( settingsPath, ignored ) ) {
        const std::wstring arguments = L"\"" + fs::path( m_configPath ).wstring() + L"\"";
        const std::wstring workingDirectory = directory.wstring();

        logMessage( "launching '%s'", settingsPath.string().c_str() );

        const HINSTANCE result = ShellExecuteW( nullptr, L"open", settingsPath.c_str(),
                                                arguments.c_str(), workingDirectory.c_str(),
                                                SW_SHOWNORMAL );

        if( reinterpret_cast<INT_PTR>( result ) > 32 ) {
            return;
        }

        logMessage( "cannot launch the settings application (%lld)",
                    static_cast<long long>( reinterpret_cast<INT_PTR>( result ) ) );
    } else {
        logMessage( "'%s' not found, opening the configuration instead",
                    settingsPath.string().c_str() );
    }

    // No settings application: let the user edit the INI file itself.
    if( !m_configPath.empty() && fs::exists( m_configPath, ignored ) ) {
        const HINSTANCE result = ShellExecuteW( nullptr, L"edit",
                                                fs::path( m_configPath ).wstring().c_str(),
                                                nullptr, nullptr, SW_SHOWNORMAL );

        if( reinterpret_cast<INT_PTR>( result ) > 32 ) {
            return;
        }
    }

    // Last resort: show where the file lives.
    ShellExecuteW( nullptr, L"open", directory.c_str(), nullptr, nullptr, SW_SHOWNORMAL );
}

void SnowApp::reloadConfig()
{
    if( m_configPath.empty() ) {
        logMessage( "reload requested but no configuration path is known" );
        return;
    }

    Config config;

    if( !loadConfig( config, m_configPath ) ) {
        logMessage( "reload failed: cannot read '%s'", m_configPath.c_str() );
        return;
    }

    applyOverrides( config, m_overrides );
    applyConfig( config );

    logMessage( "reloaded '%s': type=%s particles=%d speed=%.2f scale=%d color=%06X",
                m_configPath.c_str(), particleTypeName( config.type ), config.particles,
                config.speed, config.scale, config.color );
}

void SnowApp::createLayers()
{
    destroyLayers();

    for( const MonitorEntry & entry : enumerateMonitors() ) {
        if( isIgnored( m_config.ignore_monitors, entry.name, entry.shortName, entry.index ) ) {
            continue;
        }

        auto layer = std::make_unique<MonitorLayer>();

        if( !layer->overlay.create( m_instance, entry.work, entry.shortName.c_str(),
                                    m_config.behind_windows ) ) {
            continue;   // an unusable monitor must not stop the others
        }

        layer->name = entry.name;
        layer->shortName = entry.shortName;
        layer->dpi = entry.dpi;

        layer->snow.setSeed( randomSeed() );
        layer->rain.setSeed( randomSeed() );

        configureLayer( *layer );

        m_layers.push_back( std::move( layer ) );
    }
}

void SnowApp::destroyLayers()
{
    m_layers.clear();
}

void SnowApp::keepZOrder()
{
    for( auto & layer : m_layers ) {
        layer->overlay.keepZOrder();
    }
}

void SnowApp::refreshMonitors()
{
    if( m_animator ) {
        m_animator->stop();
    }

    createLayers();

    if( m_animator ) {
        m_animator->start( 60.0 );
    }
}

void SnowApp::configureLayer( MonitorLayer & layer )
{
    EngineParams snowParams;
    snowParams.maxParticles = m_config.particles;
    snowParams.speed = m_config.speed;
    snowParams.scale = m_config.scale;
    snowParams.patternCount = m_cache.count();
    snowParams.lyingSnow = m_config.lying_snow && m_config.type == ParticleType::Snow;
    snowParams.pileHeight = m_config.snow_height_cm / 2.54 * static_cast<double>( layer.dpi );

    layer.snow.configure( snowParams );

    RainParams rainParams;
    rainParams.maxParticles = m_config.particles * 2;    // rain reads better when denser
    rainParams.speed = m_config.speed;

    layer.rain.configure( rainParams );
}

void SnowApp::applyConfig( const Config & config )
{
    const bool typeChanged = (config.type != m_config.type);
    const bool monitorsChanged = (config.ignore_monitors != m_config.ignore_monitors);
    const bool colorChanged = (config.color != m_config.color);
    const bool behindChanged = (config.behind_windows != m_config.behind_windows);

    m_config = config;

    if( colorChanged ) {
        // The old colour's sprites will never be asked for again.
        m_cache.clearRendered();
    }

    if( monitorsChanged || behindChanged ) {
        refreshMonitors();
        return;
    }

    // The loop thread reads the engines and the config, so park it first.
    if( m_animator ) {
        m_animator->stop();
    }

    for( auto & layer : m_layers ) {
        configureLayer( *layer );

        if( typeChanged ) {
            // Switching between snow and rain starts a fresh screen of the new
            // kind instead of leaving the old particles frozen in place.
            layer->snow.reset();
            layer->rain.reset();
        }
    }

    if( m_animator ) {
        m_animator->start( 60.0 );
    }
}

std::uint64_t SnowApp::frames() const
{
    return m_animator ? m_animator->frames() : 0;
}

int SnowApp::firstWidth() const
{
    return m_layers.empty() ? 0 : m_layers.front()->overlay.width();
}

int SnowApp::firstHeight() const
{
    return m_layers.empty() ? 0 : m_layers.front()->overlay.height();
}

void SnowApp::updateLedges( double dt )
{
    m_scanElapsed += dt;

    if( m_scanElapsed < WINDOW_SCAN_SECONDS ) {
        return;
    }

    m_scanElapsed = 0.0;

    // Another virtual desktop shows other windows, so the snow that lay on the
    // windows and on the floor of this one has to go.
    const std::vector<unsigned char> desktop = currentDesktopId();

    if( m_desktopKnown && desktop != m_desktopId ) {
        for( auto & layer : m_layers ) {
            layer->snow.piles().dropAll();
        }
    }

    m_desktopId = desktop;
    m_desktopKnown = true;
    const std::vector<WindowRect> windows = scanWindows();
    std::vector<WindowRect> local;

    for( auto & layer : m_layers ) {
        const RECT & bounds = layer->overlay.bounds();

        local.clear();

        for( WindowRect rect : windows ) {
            rect.left -= bounds.left;
            rect.right -= bounds.left;
            rect.top -= bounds.top;
            rect.bottom -= bounds.top;
            local.push_back( rect );
        }

        layer->snow.piles().setLedges( buildLedges( local, layer->overlay.width(),
                                                    layer->overlay.height(),
                                                    m_config.behind_windows ),
                                       &local );
    }
}

void SnowApp::frame( double dt )
{
    if( m_config.type == ParticleType::Snow && m_config.lying_snow ) {
        updateLedges( dt );
    }

    for( auto & layer : m_layers ) {
        const int width = layer->overlay.width();
        const int height = layer->overlay.height();

        if( width <= 0 || height <= 0 ) {
            continue;
        }

        if( m_config.type == ParticleType::Rain ) {
            layer->rain.update( dt, width, height );
            renderRain( layer->rain, layer->overlay.pixels(), width, height, m_config.color );
        } else {
            layer->snow.update( dt, width, height );
            render( layer->snow, m_cache, layer->overlay.pixels(), width, height, m_config.color );
        }

        layer->overlay.present();
    }
}

} // namespace wsn
