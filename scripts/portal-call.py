#!/usr/bin/env python3
# One org.freedesktop.portal.FileChooser.OpenFile call as an app makes it: subscribe to the Request's Response,
# call, stay connected until the Response (or the timeout), print "response=<n> after=<s>s uris=[...]".
# --close-after S closes the Request after S seconds, so a dialog that opened goes away by itself.
# Usage: portal-call.py [--close-after S] [--timeout S] [--folder DIR]   (session bus from the environment)
import argparse, os, sys, time
import gi
gi.require_version("Gio", "2.0")
from gi.repository import Gio, GLib

ap = argparse.ArgumentParser()
ap.add_argument("--close-after", type=float, default=0)
ap.add_argument("--timeout", type=float, default=30)
ap.add_argument("--folder")
args = ap.parse_args()

bus = Gio.bus_get_sync(Gio.BusType.SESSION, None)
token = "hxcheck%d" % os.getpid()
sender = bus.get_unique_name()[1:].replace(".", "_")
handle = "/org/freedesktop/portal/desktop/request/%s/%s" % (sender, token)
loop = GLib.MainLoop()
out = {}

def on_response(_c, _s, _p, _i, _sig, params):
    code, results = params.unpack()
    out["code"] = code
    out["uris"] = results.get("uris", [])
    loop.quit()

bus.signal_subscribe("org.freedesktop.portal.Desktop", "org.freedesktop.portal.Request", "Response", handle,
                     None, Gio.DBusSignalFlags.NONE, on_response)
opts = {"handle_token": GLib.Variant("s", token)}
if args.folder:
    opts["current_folder"] = GLib.Variant("ay", os.fsencode(args.folder) + b"\0")
t0 = time.monotonic()
try:
    bus.call_sync("org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop", "org.freedesktop.portal.FileChooser",
                  "OpenFile", GLib.Variant("(ssa{sv})", ("", "hx check", opts)), GLib.VariantType("(o)"),
                  Gio.DBusCallFlags.NONE, 10000, None)
except GLib.Error as e:
    print("call failed: %s" % e.message)
    sys.exit(2)

def close():
    bus.call_sync("org.freedesktop.portal.Desktop", handle, "org.freedesktop.portal.Request", "Close", None, None,
                  Gio.DBusCallFlags.NONE, 5000, None)
    out.setdefault("closed", True)
    return False

if args.close_after > 0:
    GLib.timeout_add(int(args.close_after * 1000), close)
GLib.timeout_add(int(args.timeout * 1000), loop.quit)
loop.run()
dt = time.monotonic() - t0
if "code" in out:
    print("response=%d after=%.2fs uris=%s" % (out["code"], dt, out["uris"]))
    sys.exit(0)
print("no response after %.2fs%s" % (dt, " (closed)" if out.get("closed") else ""))
sys.exit(1)
