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
// D-Bus window provider: a KWin script (or any client on the session bus)
// pushes snapshots to org.winsnow.WindowProvider.Update(snapshot).
#include "window_provider.h"

#ifdef WSN_HAVE_DBUS

#include <dbus/dbus.h>

#include <cstdio>

namespace wsn {
namespace wayland {

namespace {

constexpr const char * SERVICE   = "org.winsnow.WindowProvider";
constexpr const char * PATH      = "/org/winsnow/WindowProvider";
constexpr const char * INTERFACE = "org.winsnow.WindowProvider";

constexpr const char * INTROSPECT_XML =
    "<!DOCTYPE node PUBLIC \"-//freedesktop//DTD D-BUS Object Introspection 1.0//EN\" "
    "\"http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd\">\n"
    "<node>\n"
    "  <interface name=\"org.winsnow.WindowProvider\">\n"
    "    <method name=\"Update\">\n"
    "      <arg name=\"snapshot\" type=\"s\" direction=\"in\"/>\n"
    "    </method>\n"
    "    <method name=\"Clear\"/>\n"
    "  </interface>\n"
    "</node>\n";

void sendReply( DBusConnection * connection, DBusMessage * message )
{
    if( dbus_message_get_no_reply( message ) == TRUE ) {
        return;
    }

    DBusMessage * reply = dbus_message_new_method_return( message );

    if( reply != nullptr ) {
        dbus_connection_send( connection, reply, nullptr );
        dbus_connection_flush( connection );
        dbus_message_unref( reply );
    }
}

void sendStringReply( DBusConnection * connection, DBusMessage * message, const char * text )
{
    if( dbus_message_get_no_reply( message ) == TRUE ) {
        return;
    }

    DBusMessage * reply = dbus_message_new_method_return( message );

    if( reply != nullptr ) {
        dbus_message_append_args( reply, DBUS_TYPE_STRING, &text, DBUS_TYPE_INVALID );
        dbus_connection_send( connection, reply, nullptr );
        dbus_connection_flush( connection );
        dbus_message_unref( reply );
    }
}

class DbusProvider final : public WindowProvider
{
public:
    DbusProvider() = default;

    ~DbusProvider() override
    {
        if( m_connection == nullptr ) {
            return;
        }

        if( m_registered ) {
            dbus_connection_unregister_object_path( m_connection, PATH );
            m_registered = false;
        }

        // The name has to go back to the bus: a provider is torn down and
        // rebuilt on every reload that touches lying snow or the transport,
        // and the next dbus_bus_request_name() would otherwise see this very
        // process as the current owner.
        if( m_ownsName ) {
            dbus_bus_release_name( m_connection, SERVICE, nullptr );
            m_ownsName = false;
        }

        // A shared session connection is owned by libdbus; do not close it.
        m_connection = nullptr;
    }

    bool init();

    const char * name() const override { return "dbus"; }

    int pollFd() const override
    {
        int fd = -1;

        if( m_connection != nullptr && dbus_connection_get_unix_fd( m_connection, &fd ) ) {
            return fd;
        }

        return -1;
    }

    void onReadable() override
    {
        if( m_connection == nullptr ) {
            return;
        }

        dbus_connection_read_write_dispatch( m_connection, 0 );

        // A message may already have been read into libdbus's incoming queue
        // by an earlier blocking call (dbus_bus_request_name, for example),
        // leaving the socket with nothing to poll. Dispatch unconditionally
        // until the queue is drained.
        while( dbus_connection_get_dispatch_status( m_connection ) == DBUS_DISPATCH_DATA_REMAINS ) {
            dbus_connection_dispatch( m_connection );
        }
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

    DBusHandlerResult handle( DBusConnection * connection, DBusMessage * message );

private:
    void applySnapshot( const char * text )
    {
        std::vector<WindowRect> windows;

        if( parseWindowSnapshot( text, windows ) ) {
            m_snapshot.windows = std::move( windows );
            ++m_snapshot.serial;
        }
    }

    void clear()
    {
        m_snapshot.windows.clear();
        ++m_snapshot.serial;
    }

    DBusConnection * m_connection{nullptr};
    bool             m_ownsName{false};
    bool             m_registered{false};
    WindowSnapshot   m_snapshot;
    std::uint64_t    m_taken{0};
};

DBusHandlerResult handleMessage( DBusConnection * connection, DBusMessage * message, void * data )
{
    return static_cast<DbusProvider *>( data )->handle( connection, message );
}

const DBusObjectPathVTable kVTable = {
    nullptr,            // unregister_function
    handleMessage,      // message_function
    nullptr,            // padding
    nullptr,
    nullptr,
    nullptr,
};

bool DbusProvider::init()
{
    DBusError error;
    dbus_error_init( &error );

    m_connection = dbus_bus_get( DBUS_BUS_SESSION, &error );

    if( m_connection == nullptr ) {
        std::fprintf( stderr, "[wsnow] dbus: cannot connect to the session bus: %s\n",
                      dbus_error_is_set( &error ) ? error.message : "unknown error" );
        dbus_error_free( &error );
        return false;
    }

    dbus_connection_set_exit_on_disconnect( m_connection, FALSE );

    const int reply = dbus_bus_request_name( m_connection, SERVICE,
                                             DBUS_NAME_FLAG_DO_NOT_QUEUE, &error );

    if( dbus_error_is_set( &error ) ) {
        std::fprintf( stderr, "[wsnow] dbus: request_name failed: %s\n", error.message );
        dbus_error_free( &error );
        return false;
    }

    if( reply != DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER ) {
        std::fprintf( stderr, "[wsnow] dbus: %s is already owned by another process\n", SERVICE );
        return false;
    }

    m_ownsName = true;

    if( !dbus_connection_register_object_path( m_connection, PATH, &kVTable, this ) ) {
        std::fprintf( stderr, "[wsnow] dbus: cannot register %s\n", PATH );
        return false;
    }

    m_registered = true;

    std::fprintf( stderr, "[wsnow] dbus: listening on %s\n", SERVICE );

    return true;
}

DBusHandlerResult DbusProvider::handle( DBusConnection * connection, DBusMessage * message )
{
    if( dbus_message_is_method_call( message, INTERFACE, "Update" ) ) {
        const char * text = nullptr;

        if( dbus_message_get_args( message, nullptr,
                                   DBUS_TYPE_STRING, &text, DBUS_TYPE_INVALID ) ) {
            applySnapshot( text );
        }

        sendReply( connection, message );
        return DBUS_HANDLER_RESULT_HANDLED;
    }

    if( dbus_message_is_method_call( message, INTERFACE, "Clear" ) ) {
        clear();
        sendReply( connection, message );
        return DBUS_HANDLER_RESULT_HANDLED;
    }

    // gdbus (and other generic clients) introspect the object before calling
    // it, so answer Introspectable/Peer as well.
    if( dbus_message_is_method_call( message, "org.freedesktop.DBus.Introspectable", "Introspect" ) ) {
        sendStringReply( connection, message, INTROSPECT_XML );
        return DBUS_HANDLER_RESULT_HANDLED;
    }

    if( dbus_message_is_method_call( message, "org.freedesktop.DBus.Peer", "Ping" ) ) {
        sendReply( connection, message );
        return DBUS_HANDLER_RESULT_HANDLED;
    }

    return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
}

} // namespace

std::unique_ptr<WindowProvider> createDbusProvider()
{
    auto provider = std::make_unique<DbusProvider>();

    if( !provider->init() ) {
        return nullptr;
    }

    return provider;
}

} // namespace wayland
} // namespace wsn

#endif // WSN_HAVE_DBUS
