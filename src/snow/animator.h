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

#include <atomic>
#include <cstdint>
#include <functional>
#include <thread>

namespace wsn {

/// Called once per frame with the seconds since the previous frame.
using FrameCallback = std::function<void( double dt )>;

/// Drives one animation loop on its own thread.
///
/// Pacing comes from `DwmFlush()`, which blocks until the compositor has
/// finished a frame, so the loop follows the monitor refresh rate without a
/// busy wait. When DWM is not available (a remote session, for example) the
/// loop falls back to sleeping for the rest of the frame budget.
///
/// The frame callback runs on the loop thread. It must not touch window
/// messages: rendering into the DIB and calling `UpdateLayeredWindow` with a
/// memory DC is thread safe, everything else belongs to the message thread.
class Animator
{
public:
    explicit Animator( FrameCallback callback );
    ~Animator();

    Animator( const Animator & ) = delete;
    Animator & operator=( const Animator & ) = delete;

    /// Starts the loop; `targetFps` is only used for the fallback pacing.
    void start( double targetFps = 60.0 );

    /// Asks the loop to stop and waits for the thread.
    void stop();

    bool running() const { return m_running.load(); }

    /// Stops calling the frame callback without ending the loop; used when the
    /// session is locked or the user paused the animation. The loop keeps
    /// waiting, so resuming does not need to restart the thread.
    void setPaused( bool paused );
    bool paused() const { return m_paused.load(); }

    std::uint64_t frames() const { return m_frames.load(); }

private:
    void run( double targetFps );

    FrameCallback            m_callback;
    std::thread              m_thread;
    std::atomic<bool>        m_stop{false};
    std::atomic<bool>        m_running{false};
    std::atomic<bool>        m_paused{false};
    std::atomic<std::uint64_t> m_frames{0};
};

} // namespace wsn
