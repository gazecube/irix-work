import gi; gi.require_version('Gtk','3.0')
from gi.repository import Gtk,Gdk
w=Gtk.Window(title='gtkdrop'); w.set_default_size(260,200); l=Gtk.Label(label='drop files here'); l.set_line_wrap(True); w.add(l)
w.drag_dest_set(Gtk.DestDefaults.ALL,[],Gdk.DragAction.COPY); w.drag_dest_add_uri_targets()
def got(_,c,x,y,data,info,t): u=data.get_uris(); print('GOT',x,y,u,flush=True); l.set_text('got:\n'+'\n'.join(u))
w.connect('drag-data-received',got); w.connect('drag-motion',lambda *a:(print('motion',flush=True),False)[1]); w.connect('drag-leave',lambda *a:print('leave',flush=True)); w.connect('destroy',Gtk.main_quit)
w.connect('button-press-event',lambda *a:print('CLICK',flush=True)); w.add_events(Gdk.EventMask.BUTTON_PRESS_MASK)
w.show_all(); w.move(900,100); Gtk.main()
