import gi,sys; gi.require_version('Gtk','3.0')
from gi.repository import Gtk,Gdk
from urllib.parse import quote
S='/home/nekron/opt/claude-work/n32/t/dnds/'
def mk(title,x,y,uris):
    w=Gtk.Window(title=title); w.set_default_size(160,120); b=Gtk.EventBox(); b.add(Gtk.Label(label=title)); w.add(b)
    b.drag_source_set(Gdk.ModifierType.BUTTON1_MASK,[],Gdk.DragAction.COPY); b.drag_source_add_uri_targets()
    b.connect('drag-data-get',lambda _,c,d,i,t:(d.set_uris(uris),print(title,'GET',flush=True)))
    b.connect('drag-end',lambda _,c:print(title,'END',flush=True)); b.connect('drag-failed',lambda _,c,r:(print(title,'FAILED',r.value_nick,flush=True),False)[1]); w.show_all(); w.move(x,y); return w
k=[mk('srcfile',900,80,['file://'+quote(S+'from gtk.txt')]),mk('srctwo',900,260,['file://'+quote(S+'from gtk.txt'),'file://'+quote(S+'second.c')]),mk('srcurl',900,440,['http://www.sgi.com/'])]; Gtk.main()
