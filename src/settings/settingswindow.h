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

#include "config.h"

#include "fx.h"

#include <string>

/// The settings window.
///
/// FOX is used *only* here: the engine needs a per-pixel alpha, click-through
/// window that FOX cannot provide (plain Win32 on Windows, a layer-shell
/// surface on Wayland). This window edits the same INI file the engine reads
/// and asks a running engine to reload it.
class SettingsWindow : public FXDialogBox
{
    FXDECLARE(SettingsWindow)

public:
    SettingsWindow( FXApp * app, const std::string & configPath );
    ~SettingsWindow() override;

    long onCmdApply( FXObject * sender, FXSelector selector, void * data );
    long onCmdAccept( FXObject * sender, FXSelector selector, void * data );
    long onCmdCancel( FXObject * sender, FXSelector selector, void * data );
    long onCmdRevert( FXObject * sender, FXSelector selector, void * data );
    long onUpdApply( FXObject * sender, FXSelector selector, void * data );

    enum
    {
        ID_APPLY = FXDialogBox::ID_LAST,
        ID_REVERT,
        ID_LAST
    };

protected:
    /// Required by FXDECLARE/FXIMPLEMENT, never used.
    SettingsWindow() {}

private:
    void load();
    void showConfig( const Config & config );
    Config collect() const;
    bool save();
    bool saveAutostart();

    std::string        m_configPath;
    Config        m_config;

    FXComboBox *       m_type{nullptr};
    FXSpinner *        m_particles{nullptr};
    FXRealSpinner *    m_speed{nullptr};
    FXSpinner *        m_scale{nullptr};
    FXColorWell *      m_color{nullptr};
    FXTextField *      m_ignore{nullptr};
    FXCheckButton *    m_behind{nullptr};
    FXCheckButton *    m_lying{nullptr};
    FXRealSpinner *    m_height{nullptr};
    FXCheckButton *    m_autostart{nullptr};
    FXLabel *          m_status{nullptr};
};
