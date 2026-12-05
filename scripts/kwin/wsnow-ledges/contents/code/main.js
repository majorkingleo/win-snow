// -copyright-
// # WinSnow: let it snow on your Windows desktop
// # Copyright (C) 2026 WinSnow contributors
// #
// # This program is free software: you can redistribute it and/or modify
// # it under the terms of the GNU General Public License as published by
// # the Free Software Foundation, either version 3 of the License, or
// # (at your option) any later version.
// #
// # This program is distributed in the hope that it will be useful,
// # but WITHOUT ANY WARRANTY; without even the implied warranty of
// # MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// # GNU General Public License for more details.
// #
// # You should have received a copy of the GNU General Public License
// # along with this program.  If not, see <http://www.gnu.org/licenses/>.
// -endcopyright-
//
// KWin script: pushes the frame geometry of every eligible window to the
// running wsnow-wayland over D-Bus, so snow can lie on the window tops.
//
// The snapshot format is documented in docs/wayland-lying-snow.md:
//
//   BEGIN
//   <id> <x> <y> <width> <height> <app_id>
//   ...
//   END
//
// Coordinates are KWin's global (logical) compositor coordinates.

var SERVICE = "org.winsnow.WindowProvider";
var PATH    = "/org/winsnow/WindowProvider";
var IFACE   = "org.winsnow.WindowProvider";

var MIN_WIDTH  = 24;
var MIN_HEIGHT = 16;

function windowList() {
    if (typeof workspace.windowList === "function") {
        return workspace.windowList();
    }

    return [];
}

function snapshot() {
    var out = "BEGIN\n";
    var list = windowList();

    for (var i = 0; i < list.length; ++i) {
        var w = list[i];

        try {
            if (w.deleted || w.minimized || w.skipTaskbar) {
                continue;
            }

            var g = w.frameGeometry;

            if (!g || g.width < MIN_WIDTH || g.height < MIN_HEIGHT) {
                continue;
            }

            var id = w.internalId || ("w" + i);
            var app = w.resourceClass || "-";

            out += id + " " +
                   Math.round(g.x) + " " + Math.round(g.y) + " " +
                   Math.round(g.width) + " " + Math.round(g.height) + " " +
                   app + "\n";
        } catch (e) {
            // A window can disappear between listing and reading it; skip it.
        }
    }

    out += "END\n";

    return out;
}

function push() {
    callDBus(SERVICE, PATH, IFACE, "Update", snapshot());
}

function watch(w) {
    try {
        w.frameGeometryChanged.connect(push);
    } catch (e) {
        // Older/newer API: ignoring the per-window signal just means this
        // window is refreshed on the next global event instead.
    }
}

function init() {
    var list = windowList();

    for (var i = 0; i < list.length; ++i) {
        watch(list[i]);
    }

    if (workspace.windowAdded) {
        workspace.windowAdded.connect(function (w) { watch(w); push(); });
    }

    if (workspace.windowRemoved) {
        workspace.windowRemoved.connect(push);
    }

    if (workspace.windowActivated) {
        workspace.windowActivated.connect(push);
    }

    push();

    print("wsnow-ledges: started, " + list.length + " window(s)");
}

init();
