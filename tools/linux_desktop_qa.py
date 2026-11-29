#!/usr/bin/env python3
"""Drive a real Linux X11 editor through XTEST; capture the actual desktop pixels.
Run under Xvfb with Openbox, not bare Xvfb. No generated UI/mockup.
Usage: python tools/linux_desktop_qa.py PATH_TO_Smoke OUTPUT_DIR
"""
import ctypes as C
import ctypes.util
import pathlib
import subprocess
import sys
import time
from PIL import ImageGrab

binary, directory = sys.argv[1:]
out = pathlib.Path(directory).resolve()
out.mkdir(parents=True, exist_ok=True)
coords = out / 'desktop-controls.txt'
coords.unlink(missing_ok=True)
x11 = C.CDLL(ctypes.util.find_library('X11'))
xt = C.CDLL(ctypes.util.find_library('Xtst'))
x11.XOpenDisplay.argtypes = [C.c_char_p]; x11.XOpenDisplay.restype = C.c_void_p
x11.XFlush.argtypes = [C.c_void_p]
x11.XCloseDisplay.argtypes = [C.c_void_p]
x11.XKeysymToKeycode.argtypes = [C.c_void_p,C.c_ulong]; x11.XKeysymToKeycode.restype = C.c_uint
xt.XTestFakeMotionEvent.argtypes = [C.c_void_p,C.c_int,C.c_int,C.c_int,C.c_ulong]
xt.XTestFakeButtonEvent.argtypes = [C.c_void_p,C.c_uint,C.c_int,C.c_ulong]
xt.XTestFakeKeyEvent.argtypes = [C.c_void_p,C.c_uint,C.c_int,C.c_ulong]
display = x11.XOpenDisplay(None)
if not display: raise RuntimeError('No X11 display')
def flush():
    x11.XFlush(display);time.sleep(.07)
def move(x,y):
    xt.XTestFakeMotionEvent(display,-1,x,y,0);flush()
def button(down):
    xt.XTestFakeButtonEvent(display,1,int(down),0);flush()
def click(x,y):
    move(x,y);button(True);button(False)
def key(sym):
    code=x11.XKeysymToKeycode(display,sym)
    for down in (1,0):xt.XTestFakeKeyEvent(display,code,down,0);flush()
def screen(name):
    ImageGrab.grab(xdisplay=None).save(out/name)
with (out/'desktop-interaction.log').open('w') as log:
    p=subprocess.Popen([binary,'--desktop-interaction','--output',str(out)],stdout=log,stderr=subprocess.STDOUT)
    try:
        until=time.monotonic()+5
        while not coords.exists() and time.monotonic()<until and p.poll() is None:time.sleep(.05)
        rects={}
        for line in coords.read_text().splitlines():
            name,*bounds=line.split();rects[name]=list(map(int,bounds))
        def center(name):
            x,y,w,h=rects[name];return x+w//2,y+h//2
        time.sleep(.4);screen('desktop-01-chorus.png')
        # The entire actual desktop editor must fit on the visible screen.
        x,y,w,h=rects['editor'];desktop=ImageGrab.grab(xdisplay=None)
        if not (x>=0 and y>=0 and x+w<=desktop.width and y+h<=desktop.height):
            raise RuntimeError(f'Editor outside virtual desktop: {rects["editor"]} vs {desktop.size}')
        click(*center('mode-1'));time.sleep(.4);screen('desktop-02-flanger.png')
        x,y,w,h=rects['fader-order'];move(x+w//2,y+h*3//4);button(True);move(x+w//2,y+h//4);button(False)
        time.sleep(.4);screen('desktop-03-fader.png')
        click(*center('settings'));time.sleep(.4);screen('desktop-04-menu.png')
        key(0xff1b) # Escape closes real popup
        code=p.wait(timeout=10)
        if code: raise RuntimeError(f'Native editor interaction returned {code}')
    finally:
        if p.poll() is None:p.terminate();p.wait(timeout=5)
        x11.XCloseDisplay(display)
print('Native X11 pointer, fader, popup, Escape QA passed')
