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

#include <windows.h>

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

/// Window message the engine listens for; identical in both processes because
/// `RegisterWindowMessage` is system wide.
UINT reloadConfigMessage()
{
    static const UINT id = RegisterWindowMessageW( L"WinSnow.ReloadConfig" );

    return id;
}

FXColor toFoxColor( std::uint32_t color )
{
    return static_cast<FXColor>( color & 0x00FFFFFFu );
}

std::uint32_t fromFoxColor( FXColor color )
{
    return static_cast<std::uint32_t>( color ) & 0x00FFFFFFu;
}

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

    // Ask a running engine to re-read the file. Broadcasting reaches the
    // hidden control window of wsnow.exe; a system without a running engine
    // simply ignores the message.
    const UINT message = reloadConfigMessage();

    if( message != 0 ) {
        PostMessageW( HWND_BROADCAST, message, 0, 0 );
    }

    m_status->setText( FXString( "Saved to " ) + m_configPath.c_str() );
    wsn::logMessage( "settings saved to '%s'", m_configPath.c_str() );

    return true;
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
