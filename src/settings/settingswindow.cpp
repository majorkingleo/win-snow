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
#include "settingswindow.h"

#include "logging.h"

#ifdef _WIN32
#include <windows.h>
#elif defined( WSN_HAVE_DBUS )
#include <dbus/dbus.h>
#endif

#include <cstdio>

FXDEFMAP( SettingsWindow ) SettingsWindowMap[] = {
    FXMAPFUNC( SEL_COMMAND, SettingsWindow::ID_APPLY,  SettingsWindow::onCmdApply ),
    FXMAPFUNC( SEL_COMMAND, SettingsWindow::ID_ACCEPT, SettingsWindow::onCmdAccept ),
    FXMAPFUNC( SEL_COMMAND, SettingsWindow::ID_CANCEL, SettingsWindow::onCmdCancel ),
    FXMAPFUNC( SEL_COMMAND, SettingsWindow::ID_REVERT, SettingsWindow::onCmdRevert ),
    FXMAPFUNC( SEL_UPDATE,  SettingsWindow::ID_APPLY,  SettingsWindow::onUpdApply ),
};

FXIMPLEMENT( SettingsWindow, FXDialogBox, SettingsWindowMap, ARRAYNUMBER( SettingsWindowMap ) )

namespace {

#ifdef _WIN32
/// Window message the engine listens for; identical in both processes because
/// `RegisterWindowMessage` is system wide.
UINT reloadConfigMessage()
{
    static const UINT id = RegisterWindowMessageW( L"WinSnow.ReloadConfig" );

    return id;
}
#endif

FXColor toFoxColor( std::uint32_t color )
{
    return static_cast<FXColor>( color & 0x00FFFFFFu );
}

std::uint32_t fromFoxColor( FXColor color )
{
    return static_cast<std::uint32_t>( color ) & 0x00FFFFFFu;
}

#ifdef _WIN32
constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValue[] = L"WinSnow";

/// Full path of the engine: wsnow.exe lives next to this executable, and the
/// autostart entry has to start the engine, not the settings window.
std::wstring engineExecutablePath()
{
    std::wstring path( MAX_PATH, L'\0' );

    for( ;; ) {
        const DWORD size = GetModuleFileNameW( nullptr, path.data(), static_cast<DWORD>( path.size() ) );

        if( size == 0 ) {
            return {};
        }

        if( size < path.size() ) {
            path.resize( size );
            break;
        }

        path.resize( path.size() * 2 );
    }

    const std::wstring::size_type slash = path.find_last_of( L"\\/" );

    if( slash == std::wstring::npos ) {
        return {};
    }

    path.resize( slash + 1 );
    path += L"wsnow.exe";

    return GetFileAttributesW( path.c_str() ) == INVALID_FILE_ATTRIBUTES ? std::wstring() : path;
}

bool autostartEnabled()
{
    HKEY key = nullptr;

    if( RegOpenKeyExW( HKEY_CURRENT_USER, kRunKey, 0, KEY_QUERY_VALUE, &key ) != ERROR_SUCCESS ) {
        return false;
    }

    DWORD type = 0;
    DWORD size = 0;
    const LONG result = RegQueryValueExW( key, kRunValue, nullptr, &type, nullptr, &size );

    RegCloseKey( key );

    return result == ERROR_SUCCESS && ( type == REG_SZ || type == REG_EXPAND_SZ );
}

bool setAutostart( bool enable )
{
    HKEY key = nullptr;

    if( RegCreateKeyExW( HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE,
                         nullptr, &key, nullptr ) != ERROR_SUCCESS ) {
        return false;
    }

    LONG result = ERROR_SUCCESS;

    if( enable ) {
        const std::wstring engine = engineExecutablePath();

        if( engine.empty() ) {
            RegCloseKey( key );
            return false;
        }

        // Quoted, so a path with spaces survives.
        const std::wstring command = L"\"" + engine + L"\"";

        result = RegSetValueExW( key, kRunValue, 0, REG_SZ,
                                 reinterpret_cast<const BYTE *>( command.c_str() ),
                                 static_cast<DWORD>( ( command.size() + 1 ) * sizeof( wchar_t ) ) );
    } else {
        result = RegDeleteValueW( key, kRunValue );

        if( result == ERROR_FILE_NOT_FOUND ) {
            result = ERROR_SUCCESS; // already gone
        }
    }

    RegCloseKey( key );

    return result == ERROR_SUCCESS;
}

/// Asks a running engine to re-read the file. Broadcasting reaches the hidden
/// control window of wsnow.exe; a system without a running engine simply
/// ignores the message.
void reloadRunningEngine()
{
    const UINT message = reloadConfigMessage();

    if( message != 0 ) {
        PostMessageW( HWND_BROADCAST, message, 0, 0 );
    }
}

#else

// Windows-only for now: the Unix build has no Run key and no engine message
// loop, so the checkbox is not offered and a saved file takes effect the next
// time the engine starts.
[[maybe_unused]] bool autostartEnabled()
{
    return false;
}

[[maybe_unused]] bool setAutostart( bool )
{
    return true;
}

/// Asks a running wsnow-wayland to re-read the file, through the same control
/// channel the Windows build reaches with a window message. Without a running
/// engine the file is still saved; it is picked up on the next start.
void reloadRunningEngine()
{
#ifdef WSN_HAVE_DBUS
    DBusError error;
    dbus_error_init( &error );

    DBusConnection * connection = dbus_bus_get( DBUS_BUS_SESSION, &error );

    if( connection == nullptr ) {
        wsn::logMessage( "settings: no session bus, the running engine is not reloaded" );
        dbus_error_free( &error );
        return;
    }

    DBusMessage * message = dbus_message_new_method_call( "org.winsnow.Control",
                                                         "/org/winsnow/Control",
                                                         "org.winsnow.Control", "Reload" );

    if( message == nullptr ) {
        return;
    }

    DBusMessage * reply = dbus_connection_send_with_reply_and_block( connection, message,
                                                                    1000, &error );

    if( reply != nullptr ) {
        dbus_message_unref( reply );
        wsn::logMessage( "settings: asked the running engine to reload" );
    } else {
        wsn::logMessage( "settings: no running engine answered, it reloads on the next start" );
        dbus_error_free( &error );
    }

    dbus_message_unref( message );
#endif
}

#endif

} // namespace

SettingsWindow::SettingsWindow( FXApp * app, const std::string & configPath )
: FXDialogBox( app, "WinSnow Settings",
               DECOR_TITLE | DECOR_BORDER | DECOR_CLOSE | DECOR_RESIZE,
               0, 0, 0, 0, 0, 0, 0, 0 ),
  m_configPath( configPath )
{
    FXVerticalFrame * root = new FXVerticalFrame( this, LAYOUT_FILL_X | LAYOUT_FILL_Y,
                                                  0, 0, 0, 0, 0, 0, 0, 0 );

    new FXLabel( root, "WinSnow", nullptr, LAYOUT_LEFT | JUSTIFY_LEFT | LAYOUT_FILL_X );

    // Two columns: label and control.
    FXMatrix * matrix = new FXMatrix( root, 2, MATRIX_BY_COLUMNS | LAYOUT_FILL_X,
                                      0, 0, 0, 0, 0, 0, 0, 0,
                                      DEFAULT_SPACING, DEFAULT_SPACING );

    new FXLabel( matrix, "&Type", nullptr, LAYOUT_CENTER_Y | JUSTIFY_LEFT );

    m_type = new FXComboBox( matrix, 12, nullptr, 0, COMBOBOX_STATIC | LAYOUT_FILL_COLUMN | LAYOUT_FILL_X );
    m_type->appendItem( "Snow" );
    m_type->appendItem( "Rain" );
    m_type->setNumVisible( 2 );

    new FXLabel( matrix, "&Particles", nullptr, LAYOUT_CENTER_Y | JUSTIFY_LEFT );

    m_particles = new FXSpinner( matrix, 6, nullptr, 0, SPIN_NORMAL | LAYOUT_FILL_COLUMN | LAYOUT_FILL_X );
    m_particles->setRange( 1, 5000 );
    m_particles->setValue( 200 );

    new FXLabel( matrix, "S&peed", nullptr, LAYOUT_CENTER_Y | JUSTIFY_LEFT );

    m_speed = new FXRealSpinner( matrix, 6, nullptr, 0, REALSPIN_NORMAL | LAYOUT_FILL_COLUMN | LAYOUT_FILL_X );
    m_speed->setRange( 0.1, 10.0 );
    m_speed->setIncrement( 0.1 );
    m_speed->setGranularity( 0.1 );
    m_speed->setValue( 1.0 );

    new FXLabel( matrix, "Sca&le", nullptr, LAYOUT_CENTER_Y | JUSTIFY_LEFT );

    m_scale = new FXSpinner( matrix, 6, nullptr, 0, SPIN_NORMAL | LAYOUT_FILL_COLUMN | LAYOUT_FILL_X );
    m_scale->setRange( 1, 8 );
    m_scale->setValue( 1 );

    new FXLabel( matrix, "Snow &height (cm)", nullptr, LAYOUT_CENTER_Y | JUSTIFY_LEFT );

    m_height = new FXRealSpinner( matrix, 6, nullptr, 0, REALSPIN_NORMAL | LAYOUT_FILL_COLUMN | LAYOUT_FILL_X );
    m_height->setRange( 0.1, 30.0 );
    m_height->setIncrement( 0.5 );
    m_height->setGranularity( 0.1 );
    m_height->setValue( 3.0 );
    m_height->setTipText( "Highest pile of lying snow, in centimetres on screen." );
    new FXLabel( matrix, "&Colour", nullptr, LAYOUT_CENTER_Y | JUSTIFY_LEFT );

    m_color = new FXColorWell( matrix, FXRGB( 255, 255, 255 ), nullptr, 0,
                               COLORWELL_NORMAL | LAYOUT_FILL_COLUMN | LAYOUT_FILL_X | FRAME_SUNKEN );

    // The monitor list can be long, so it gets its own row.
    FXHorizontalFrame * monitors = new FXHorizontalFrame( root, LAYOUT_FILL_X,
                                                          0, 0, 0, 0, 0, 0, 0, 0,
                                                          DEFAULT_SPACING, DEFAULT_SPACING );

    new FXLabel( monitors, "&Ignore monitors", nullptr, LAYOUT_CENTER_Y | JUSTIFY_LEFT );

    m_ignore = new FXTextField( monitors, 30, nullptr, 0, TEXTFIELD_NORMAL | LAYOUT_FILL_X );
    m_ignore->setTipText( "Device names such as DISPLAY2, comma separated. Empty means every monitor." );

    m_behind = new FXCheckButton( root, "&Behind application windows", nullptr, 0,
                                  CHECKBUTTON_NORMAL | LAYOUT_LEFT );
    m_behind->setTipText( "Draw between the desktop and the windows instead of on top of everything." );

    m_lying = new FXCheckButton( root, "Snow &lies on windows and the taskbar", nullptr, 0,
                                 CHECKBUTTON_NORMAL | LAYOUT_LEFT );
    m_lying->setTipText( "Snow piles up on the top edge of windows and on the taskbar. Snow only." );

#ifdef _WIN32
    m_autostart = new FXCheckButton( root, "&Start WinSnow when Windows starts", nullptr, 0,
                                     CHECKBUTTON_NORMAL | LAYOUT_LEFT );

    if( engineExecutablePath().empty() ) {
        m_autostart->disable();
        m_autostart->setTipText( "wsnow.exe was not found next to this program." );
    }
#endif

    m_status = new FXLabel( root, "", nullptr, LAYOUT_FILL_X | JUSTIFY_LEFT );

    FXHorizontalFrame * buttons = new FXHorizontalFrame( root, LAYOUT_FILL_X | LAYOUT_SIDE_BOTTOM,
                                                         0, 0, 0, 0, 0, 0, 0, 0,
                                                         DEFAULT_SPACING, DEFAULT_SPACING );

    new FXButton( buttons, "&Apply", nullptr, this, ID_APPLY,
                  BUTTON_NORMAL | LAYOUT_RIGHT, 0, 0, 0, 0, 8, 8, 4, 4 );
    new FXButton( buttons, "&OK", nullptr, this, ID_ACCEPT,
                  BUTTON_NORMAL | BUTTON_DEFAULT | LAYOUT_RIGHT, 0, 0, 0, 0, 8, 8, 4, 4 );
    new FXButton( buttons, "&Cancel", nullptr, this, ID_CANCEL,
                  BUTTON_NORMAL | LAYOUT_RIGHT, 0, 0, 0, 0, 8, 8, 4, 4 );

    m_status->setText( FXString( "Configuration: " ) + m_configPath.c_str() );

    load();
}

SettingsWindow::~SettingsWindow() = default;

void SettingsWindow::load()
{
    m_config = Config();

    if( !loadConfig( m_config, m_configPath ) ) {
        m_status->setText( FXString( "Cannot read " ) + m_configPath.c_str() + ", showing defaults" );
    }

    showConfig( m_config );
}

void SettingsWindow::showConfig( const Config & config )
{
    m_type->setCurrentItem( config.type == ParticleType::Rain ? 1 : 0 );
    m_particles->setValue( config.particles );
    m_speed->setValue( config.speed );
    m_scale->setValue( config.scale );
    m_color->setRGBA( toFoxColor( config.color ) );
    m_ignore->setText( joinMonitorList( config.ignore_monitors ).c_str() );
    m_behind->setCheck( config.behind_windows );
    m_lying->setCheck( config.lying_snow );
    m_height->setValue( config.snow_height_cm );
#ifdef _WIN32
    m_autostart->setCheck( autostartEnabled() );
#endif
}

Config SettingsWindow::collect() const
{
    Config config = m_config;

    config.type = (m_type->getCurrentItem() == 1) ? ParticleType::Rain : ParticleType::Snow;
    config.particles = m_particles->getValue();
    config.speed = m_speed->getValue();
    config.scale = m_scale->getValue();
    config.color = fromFoxColor( m_color->getRGBA() );
    config.ignore_monitors = parseMonitorList( m_ignore->getText().text() );
    config.behind_windows = m_behind->getCheck() != 0;
    config.lying_snow = m_lying->getCheck() != 0;
    config.snow_height_cm = m_height->getValue();

    return config;
}

bool SettingsWindow::save()
{
    const Config config = collect();

    if( !saveConfig( config, m_configPath ) ) {
        m_status->setText( FXString( "Cannot write " ) + m_configPath.c_str() );
        return false;
    }

    m_config = config;

    if( !saveAutostart() ) {
        return false;
    }

    reloadRunningEngine();

    m_status->setText( FXString( "Saved to " ) + m_configPath.c_str() );
    wsn::logMessage( "settings saved to '%s'", m_configPath.c_str() );

    return true;
}

/// The Run entry is only touched on Apply/OK, so Cancel leaves it as it was.
/// Rewriting it while enabled keeps it pointing at the current wsnow.exe.
bool SettingsWindow::saveAutostart()
{
#ifdef _WIN32
    if( !m_autostart->isEnabled() ) {
        return true;
    }

    const bool wanted = m_autostart->getCheck() == TRUE;

    if( !setAutostart( wanted ) ) {
        m_status->setText( "Cannot update the Windows autostart entry" );
        wsn::logMessage( "settings: could not update the autostart entry" );

        return false;
    }

    wsn::logMessage( "settings: autostart %s", wanted ? "enabled" : "disabled" );

    return true;
#else
    return true;
#endif
}

long SettingsWindow::onCmdApply( FXObject *, FXSelector, void * )
{
    save();

    return 1;
}

long SettingsWindow::onUpdApply( FXObject * sender, FXSelector, void * )
{
    // Nothing to enable or disable yet; present so the button keeps its state.
    FXDialogBox::onUpdYes( sender, 0, nullptr );

    return 1;
}

long SettingsWindow::onCmdAccept( FXObject *, FXSelector, void * )
{
    if( save() ) {
        getApp()->exit( 0 );
    }

    return 1;
}

long SettingsWindow::onCmdCancel( FXObject *, FXSelector, void * )
{
    // Re-read from disk so an Apply in between is kept.
    load();
    getApp()->exit( 0 );

    return 1;
}

long SettingsWindow::onCmdRevert( FXObject *, FXSelector, void * )
{
    load();

    return 1;
}
