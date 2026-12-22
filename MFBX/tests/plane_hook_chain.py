#!/usr/bin/env python3
"""Exercise real routing hooks against a Damage-style self-reinstalling wrapper."""
from pathlib import Path
import subprocess
import tempfile
s=(Path(__file__).resolve().parents[1]/'xserver/glamor/glamor_mfbx.c').read_text()
start=s.index('static void set_pixmap(');end=s.index('static void clip_notify(',start)
code=s[start:end]
preamble=r'''
#include <assert.h>
#include <stdio.h>
typedef int Bool;
#define InputOutput 1
#define RedirectDrawNone 0
typedef struct Pixmap { int layer; } *PixmapPtr;
typedef struct Screen *ScreenPtr;
typedef struct Window { struct { ScreenPtr pScreen; int class; } drawable; int redirectDraw; int layer; struct Window *parent; PixmapPtr actual; } *WindowPtr;
struct Screen { void (*SetWindowPixmap)(WindowPtr,PixmapPtr); Bool (*CreateWindow)(WindowPtr); };
typedef struct { PixmapPtr planes[4]; void (*set_pixmap)(WindowPtr,PixmapPtr); Bool (*create_window)(WindowPtr); } MfbxScreen;
static MfbxScreen state;
static MfbxScreen *mfbx(ScreenPtr s) { return &state; }
static int window_layer(WindowPtr w) { return w->layer; }
static void publish(WindowPtr w) {}
static int calls;
static void underlying(WindowPtr w,PixmapPtr p) { w->actual=p;calls++; }
static void wrapping_damage(WindowPtr w,PixmapPtr p) {
 ScreenPtr s=w->drawable.pScreen;
 s->SetWindowPixmap=underlying;s->SetWindowPixmap(w,p);
 s->SetWindowPixmap=wrapping_damage;
}
static Bool create_base(WindowPtr w) { return 1; }
static Bool wrapping_create(WindowPtr w) {
 ScreenPtr s=w->drawable.pScreen;Bool ok;
 s->CreateWindow=create_base;ok=s->CreateWindow(w);
 s->CreateWindow=wrapping_create;return ok;
}
'''
main=r'''
int main(void) {
 struct Screen screen={set_pixmap,create_window};
 struct Pixmap image={1},overlay={2},foreign={9};
 struct Window parent={{&screen,1},0,1,0,0};
 struct Window child={{&screen,1},0,2,&parent,0};
 state.planes[1]=&image;state.planes[2]=&overlay;
 state.set_pixmap=wrapping_damage;state.create_window=wrapping_create;
 for(int i=0;i<10;i++) {
  screen.SetWindowPixmap(&child,&image);
  assert(child.actual==&overlay);
  assert(screen.SetWindowPixmap==set_pixmap);
  assert(screen.CreateWindow(&child));
  assert(screen.CreateWindow==create_window);
  assert(child.actual==&overlay);
 }
 child.redirectDraw=1;
 screen.SetWindowPixmap(&child,&foreign);
 assert(child.actual==&foreign);
 assert(calls==21);
 puts("PASS: repeated Damage-style hook reinstalls retain plane routing; explicit redirection preserved");
}
'''
scratch=tempfile.TemporaryDirectory(prefix='mfbx-hook-chain-')
p=Path(scratch.name)/'check.c';p.write_text(preamble+code+main)
subprocess.run(['cc','-Wall','-Wextra','-Wno-unused-parameter',str(p),'-o',str(p.with_suffix(''))],check=True)
subprocess.run([str(p.with_suffix(''))],check=True)
