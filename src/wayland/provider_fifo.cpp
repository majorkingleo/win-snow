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
// FIFO window provider: any producer (a shell script, a sway/Hyprland bridge,
// a test) writes snapshots to "$XDG_RUNTIME_DIR/wsnow/ledges.fifo".
#include "window_provider.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace wsn {
namespace wayland {

namespace {

class FifoProvider final : public WindowProvider
{
public:
    explicit FifoProvider( int fd ) : m_fd( fd ) {}
    ~FifoProvider() override
    {
        if( m_fd >= 0 ) {
            ::close( m_fd );
        }
    }

    const char * name() const override { return "fifo"; }

    int pollFd() const override { return m_fd; }

    void onReadable() override
    {
        char buffer[4096];

        for( ;; ) {
            const ssize_t count = ::read( m_fd, buffer, sizeof( buffer ) );

            if( count > 0 ) {
                m_pending.append( buffer, static_cast<std::size_t>( count ) );
                continue;
            }

            if( count == 0 ) {
                break;      // not expected with O_RDWR, but stop politely
            }

            if( errno == EAGAIN || errno == EWOULDBLOCK ) {
                break;
            }

            if( errno == EINTR ) {
                continue;
            }

            break;
        }

        consumeBlocks();
    }

    bool takeSnapshot( WindowSnapshot & out ) override
    {
        if( m_snapshot.serial == m_taken ) {
            return false;
        }

        out = m_snapshot;
        m_taken = m_snapshot.serial;

        return true;
    }

private:
    void consumeBlocks()
    {
        std::size_t consumed = 0;

        for( ;; ) {
            const std::size_t begin = m_pending.find( "BEGIN", consumed );

            if( begin == std::string::npos ) {
                consumed = m_pending.size();
                break;
            }

            const std::size_t end = m_pending.find( "END", begin );

            if( end == std::string::npos ) {
                consumed = begin;   // keep the incomplete block for later
                break;
            }

            const std::string block = m_pending.substr( begin, end + 3 - begin );

            std::vector<WindowRect> windows;

            if( parseWindowSnapshot( block, windows ) ) {
                m_snapshot.windows = std::move( windows );
                ++m_snapshot.serial;
            }

            consumed = end + 3;
        }

        m_pending.erase( 0, consumed );
    }

    int                    m_fd;
    std::string            m_pending;
    WindowSnapshot         m_snapshot;
    std::uint64_t          m_taken{0};
};

} // namespace

std::unique_ptr<WindowProvider> createFifoProvider()
{
    const char * runtime = std::getenv( "XDG_RUNTIME_DIR" );

    if( runtime == nullptr || *runtime == '\0' ) {
        return nullptr;
    }

    const std::string directory = std::string( runtime ) + "/wsnow";

    if( ::mkdir( directory.c_str(), 0700 ) != 0 && errno != EEXIST ) {
        std::fprintf( stderr, "[wsnow] cannot create %s: %s\n",
                      directory.c_str(), std::strerror( errno ) );
        return nullptr;
    }

    const std::string path = directory + "/ledges.fifo";

    if( ::mkfifo( path.c_str(), 0600 ) != 0 && errno != EEXIST ) {
        std::fprintf( stderr, "[wsnow] cannot create %s: %s\n",
                      path.c_str(), std::strerror( errno ) );
        return nullptr;
    }

    // O_RDWR keeps a reader attached even while no producer has the pipe open,
    // so the fd never reports EOF between two snapshots.
    const int fd = ::open( path.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC );

    if( fd < 0 ) {
        std::fprintf( stderr, "[wsnow] cannot open %s: %s\n",
                      path.c_str(), std::strerror( errno ) );
        return nullptr;
    }

    std::fprintf( stderr, "[wsnow] window rectangles expected on %s\n", path.c_str() );

    return std::make_unique<FifoProvider>( fd );
}

} // namespace wayland
} // namespace wsn
