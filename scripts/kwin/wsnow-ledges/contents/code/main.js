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
//
// Only windows the user can see right now are sent: a window on another
// virtual desktop or activity, a minimized one, or a session with "show
// desktop" on has no snow on it. A new snapshot is pushed whenever that
// visibility can change, so leaving a desktop does not leave its piles behind.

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

// The snapshot has to be ordered topmost first: with the snow drawn on top of
// the windows, only the windows above a pile may hide it. workspace.windowList()
// is in no particular order, workspace.stackingOrder goes from the bottom up.
function stackedWindowList() {
    var order = null;

    try {
        order = workspace.stackingOrder;
    } catch (e) {
        order = null;
    }

    if (!order || !order.length) {
        return windowList();
    }

    var topmostFirst = [];

    for (var i = order.length - 1; i >= 0; --i) {
        topmostFirst.push(order[i]);
    }

    return topmostFirst;
}

// "Show desktop" hides every window without changing any geometry.
function showingDesktop() {
    try {
        return workspace.showingDesktop === true;
    } catch (e) {
        return false;
    }
}

function onCurrentDesktop(w) {
    try {
        if (w.onAllDesktops) {
            return true;
        }

        var desktops = w.desktops;

        // No list (older API): do not hide a window we cannot place.
        if (!desktops || !desktops.length) {
            return true;
        }

        return desktops.includes(workspace.currentDesktop);
    } catch (e) {
        return true;
    }
}

function onCurrentActivity(w) {
    try {
        var activities = w.activities;

        if (!activities || !activities.length) {
            return true;
        }

        return activities.includes(workspace.currentActivity);
    } catch (e) {
        return true;
    }
}

function visibleNow(w) {
    if (w.deleted || w.minimized || w.skipTaskbar) {
        return false;
    }

    return onCurrentDesktop(w) && onCurrentActivity(w);
}

function snapshot() {
    var out = "BEGIN\n";
    var list = stackedWindowList();
    var visible = !showingDesktop();

    for (var i = 0; i < list.length; ++i) {
        var w = list[i];

        try {
            if (!visible || !visibleNow(w)) {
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

// Every per-window property that changes whether the window is visible, or
// where its top edge is. A missing signal (other KWin version) only means that
// window is refreshed on the next global event instead.
var WINDOW_SIGNALS = [
    "frameGeometryChanged",
    "minimizedChanged",
    "desktopsChanged",
    "activitiesChanged",
    "skipTaskbarChanged",
    "closed"
];

function watch(w) {
    for (var i = 0; i < WINDOW_SIGNALS.length; ++i) {
        try {
            var signal = w[WINDOW_SIGNALS[i]];

            if (signal && typeof signal.connect === "function") {
                signal.connect(push);
            }
        } catch (e) {
        }
    }
}

function connect(signal, handler) {
    try {
        if (signal && typeof signal.connect === "function") {
            signal.connect(handler);
        }
    } catch (e) {
    }
}

function init() {
    var list = windowList();
    for (var i = 0; i < list.length; ++i) {
        watch(list[i]);
    }

    connect(workspace.windowAdded, function (w) { watch(w); push(); });
    connect(workspace.windowRemoved, push);
    connect(workspace.windowActivated, push);

    // Switching desktops or activities, adding, removing or renaming virtual
    // desktops and "show desktop" all change which windows are visible
    // without touching any geometry.
    connect(workspace.currentDesktopChanged, push);
    connect(workspace.currentActivityChanged, push);
    connect(workspace.desktopsChanged, push);
    connect(workspace.activitiesChanged, push);
    connect(workspace.showingDesktopChanged, push);

    push();

    print("wsnow-ledges: started, " + list.length + " window(s)");
}

init();
