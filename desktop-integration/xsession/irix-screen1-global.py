#!/usr/bin/python3
"""Keep managed applications on X screen 1 on all 4Dwm desks."""
import ctypes
import os
import re
from pathlib import Path
import time
from Xlib import X, Xatom, display, error

lib = ctypes.CDLL('libX11.so.6')
lib.XOpenDisplay.argtypes = [ctypes.c_char_p]
lib.XOpenDisplay.restype = ctypes.c_void_p
lib.XWithdrawWindow.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int]
lib.XCloseDisplay.argtypes = [ctypes.c_void_p]


def active_screen_one():
    """Prefer the session display, then find a local screen managed by 4Dwm."""
    candidates = []
    for value in (os.environ.get('IRIX_SCREEN1_DISPLAY'), os.environ.get('DISPLAY')):
        if value:
            candidates.append(re.sub(r'\.\d+$', '', value) + '.1')
    for socket in sorted(Path('/tmp/.X11-unix').glob('X*')):
        if socket.name[1:].isdigit():
            candidates.append(':' + socket.name[1:] + '.1')
    for name in dict.fromkeys(candidates):
        connection = None
        try:
            connection = display.Display(name)
            if connection.get_default_screen() != 1:
                continue
            manager = connection.screen().root.get_full_property(
                connection.intern_atom('_SGI_DESKS_MANAGER'), X.AnyPropertyType)
            if manager and len(manager.value):
                return name
        except (error.DisplayConnectionError, error.ConnectionClosedError, error.BadWindow):
            pass
        finally:
            if connection:
                connection.close()
    return None


def main(display_name):
    print('Screen 1: using ' + display_name, flush=True)
    d = display.Display(display_name)
    if d.get_default_screen() != 1:
        raise RuntimeError('This policy is restricted to X screen 1')
    root = d.screen().root
    atom = lambda name: d.intern_atom(name)
    hints = atom('_SGI_DESKS_HINTS')
    always = atom('_SGI_DESKS_ALWAYS_GLOBAL')
    state = atom('WM_STATE')
    native = lib.XOpenDisplay(display_name.encode())
    if not native:
        raise RuntimeError('Cannot open screen 1 for window management')
    d.set_error_handler(lambda err, request: None if isinstance(err, error.BadWindow) else print(err, flush=True))

    def prop(w, a):
        return w.get_full_property(a, X.AnyPropertyType)

    def clients(w, depth=0):
        if depth > 3:
            return
        for child in w.query_tree().children:
            try:
                p = prop(child, state)
                if p and len(p.value) and int(p.value[0]) in (1, 3):
                    yield child
                else:
                    yield from clients(child, depth + 1)
            except error.BadWindow:
                continue

    def global_windows():
        ids = set()
        p = prop(root, atom('_SGI_DESKS_MANAGER'))
        if not p:
            return None
        manager = d.create_resource_object('window', int(p.value[0]))
        p = prop(manager, atom('_SGI_DESKS_ALL'))
        if not p:
            return None
        for rid in p.value:
            room = d.create_resource_object('window', int(rid))
            name = prop(room, atom('_SGI_DESKS_NAME'))
            if not name or name.value.rstrip(b'\0') != b'Global':
                continue
            entries = prop(room, atom('_SGI_DESKS_WINDOWS'))
            if entries:
                for a in entries.value:
                    entry = prop(room, int(a))
                    fields = entry.value.split(b'\0') if entry else []
                    if len(fields) >= 4 and fields[3] == b'Global':
                        ids.add(int(fields[0], 16))
        return ids

    try:
        while True:
            globals_ = global_windows()
            if globals_ is not None:
                for w in list(clients(root)):
                    try:
                        if w.id in globals_:
                            continue
                        old = prop(w, hints)
                        values = list(old.value) if old else []
                        if always not in values:
                            w.change_property(hints, Xatom.ATOM, 32, values + [always])
                        pos = root.translate_coords(w, 0, 0)
                        d.sync()
                        # 4Dwm reads ALWAYS_GLOBAL when it manages the client.
                        # Withdraw and remap only this screen-1 client; no WM
                        # restart or application restart is involved.
                        lib.XWithdrawWindow(native, w.id, 1)
                        # Closing flushes this short-lived Xlib connection.
                        lib.XCloseDisplay(native)
                        native = lib.XOpenDisplay(display_name.encode())
                        if not native:
                            raise RuntimeError('Lost screen-1 connection')
                        for _ in range(30):
                            p = prop(w, state)
                            if not p or not len(p.value) or int(p.value[0]) == 0:
                                break
                            time.sleep(.02)
                        w.map()
                        d.sync()
                        for _ in range(30):
                            if prop(w, state):
                                break
                            time.sleep(.02)
                        w.configure(x=pos.x, y=pos.y)
                        d.flush()
                        print('Screen 1: marked all desks:', hex(w.id), flush=True)
                    except error.BadWindow:
                        continue
            time.sleep(1)
    finally:
        if native:
            lib.XCloseDisplay(native)
        d.close()


if __name__ == '__main__':
    while True:
        selected = active_screen_one()
        if selected:
            try:
                main(selected)
            except (error.DisplayConnectionError, error.ConnectionClosedError):
                print('Screen 1: display disconnected; waiting for 4Dwm', flush=True)
        time.sleep(3)
