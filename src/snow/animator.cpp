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
#include "animator.h"

#include <windows.h>
#include <dwmapi.h>
#include <mmsystem.h>

#include <algorithm>

namespace wsn {

namespace {

/// Seconds elapsed since `start`.
double elapsedSince( const LARGE_INTEGER & start, LONGLONG frequency )
{
    LARGE_INTEGER now;
    QueryPerformanceCounter( &now );

    return static_cast<double>( now.QuadPart - start.QuadPart )
         / static_cast<double>( frequency );
}

/// Seconds since `previous`, and moves `previous` to now.
double lapSeconds( LARGE_INTEGER & previous, LONGLONG frequency )
{
    const double elapsed = elapsedSince( previous, frequency );

    QueryPerformanceCounter( &previous );

    return elapsed;
}

} // namespace

Animator::Animator( FrameCallback callback )
: m_callback( std::move( callback ) )
{
}

Animator::~Animator()
{
    stop();
}

void Animator::start( double targetFps )
{
    if( m_running.load() ) {
        return;
    }

    m_stop.store( false );
    m_running.store( true );

    m_thread = std::thread( [this, targetFps]() { run( targetFps ); } );
}

void Animator::setPaused( bool paused )
{
    m_paused.store( paused );
}

void Animator::stop()
{
    if( !m_thread.joinable() ) {
        return;
    }

    m_stop.store( true );

    if( m_thread.joinable() ) {
        m_thread.join();
    }

    m_running.store( false );
}

void Animator::run( double targetFps )
{
    // Raise the timer resolution so `Sleep` in the fallback path is usable.
    // The call is process wide and is undone when the loop stops.
    timeBeginPeriod( 1 );

    LARGE_INTEGER frequency;
    QueryPerformanceFrequency( &frequency );

    LARGE_INTEGER previous;
    QueryPerformanceCounter( &previous );

    const double minimumFrame = (targetFps > 0.0) ? (1.0 / targetFps) : 0.0;

    // DwmFlush fails on a desktop without a compositor; remember that and stop
    // asking every frame.
    bool compositorPacing = true;

    while( !m_stop.load() ) {
        double dt = lapSeconds( previous, frequency.QuadPart );

        // The very first frame, and any frame where the clock jumped, is
        // squashed so nothing teleports on screen.
        if( dt > 0.25 ) {
            dt = 0.25;
        }

        if( m_paused.load() ) {
            // Nothing to draw: sleep long enough to be invisible in a CPU
            // profile, and do not let the pause accumulate into the next dt.
            Sleep( 200 );
            QueryPerformanceCounter( &previous );
            continue;
        }

        if( m_callback ) {
            m_callback( dt );
        }

        const std::uint64_t frames = m_frames.load() + 1;
        m_frames.store( frames );

        if( compositorPacing ) {
            // Blocks until the compositor finished a frame: no busy wait and no
            // tearing, because the loop is slower than the refresh rate.
            if( DwmFlush() != S_OK ) {
                compositorPacing = false;
            }
        } else {
            // `previous` still marks the start of this frame, so the sleep is
            // part of the next frame's dt.
            const double remaining = minimumFrame - elapsedSince( previous, frequency.QuadPart );

            if( remaining > 0.0 ) {
                Sleep( static_cast<DWORD>( remaining * 1000.0 + 0.5 ) );
            }
        }
    }

    timeEndPeriod( 1 );

    m_running.store( false );
}

} // namespace wsn
