#!/usr/bin/env python3
"""P2 样式规范 E2E。

验证：
  1) 普通语法样式没有背景（对比 STYLE_DEFAULT，并用屏幕像素确认实际渲染）；
  2) 需要保留的交互高亮仍然生效（选区像素、当前行、同词、查找、括号）；
  3) Diagnostic 与 Diff 的背景按批准保留；
  4) 旧 ini 里的语法 back: 被忽略，但编辑器状态背景仍然生效；
  5) 方案编辑器：语法样式禁用 Back...，编辑器状态样式可用。

用法: python tests/run/e2e_style_backgrounds.py [--exe bin_new/notepad2md.exe]
"""
import argparse
import ctypes
import ctypes.wintypes as W
import os
import shutil
import subprocess
import sys
import tempfile
import time
from collections import Counter

u = ctypes.WinDLL("user32", use_last_error=True)
k = ctypes.WinDLL("kernel32", use_last_error=True)
g = ctypes.WinDLL("gdi32")

u.SendMessageW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM]
u.SendMessageW.restype = ctypes.c_ssize_t
u.PostMessageW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM]
u.ClientToScreen.argtypes = [W.HWND, ctypes.POINTER(W.POINT)]
u.GetDC.restype = W.HDC
u.ReleaseDC.argtypes = [W.HWND, W.HDC]
u.GetDlgItem.argtypes = [W.HWND, ctypes.c_int]
u.GetDlgItem.restype = W.HWND
u.IsWindowEnabled.argtypes = [W.HWND]
u.ShowWindow.argtypes = [W.HWND, ctypes.c_int]
u.SetForegroundWindow.argtypes = [W.HWND]
u.BringWindowToTop.argtypes = [W.HWND]
u.SetWindowPos.argtypes = [W.HWND, W.HWND, ctypes.c_int, ctypes.c_int,
                           ctypes.c_int, ctypes.c_int, W.UINT]
g.GetPixel.argtypes = [W.HDC, ctypes.c_int, ctypes.c_int]
g.GetPixel.restype = ctypes.c_uint32

WM_COMMAND, WM_CLOSE = 0x0111, 0x0010
IDCANCEL = 2

SCI_GETLENGTH = 2006
SCI_GETSTYLEAT = 2010
SCI_STYLEGETFORE = 2481
SCI_STYLEGETBACK = 2482
SCI_LINEFROMPOSITION = 2161
SCI_GETLINEENDPOSITION = 2136
SCI_SETSEL = 2160
SCI_GETCARETLINEVISIBLE = 2095
SCI_GETCARETLINEBACK = 2097
SCI_GETCARETLINEBACKALPHA = 2471
SCI_INDICGETSTYLE = 2081
SCI_INDICGETFORE = 2083
SCI_INDICATORVALUEAT = 2507
SCI_POINTXFROMPOSITION = 2164
SCI_POINTYFROMPOSITION = 2165
SCI_TEXTHEIGHT = 2279

IDM_EDIT_FIND = 40364
IDC_FINDTEXT = 100
IDC_FINDMARKALL = 1201
IDM_VIEW_SCHEMECONFIG = 40402
IDC_STYLELIST = 100
IDC_STYLEEDIT = 102
IDC_STYLEBACK = 104

TVM_GETNEXTITEM, TVM_SELECTITEM = 0x110A, 0x110B
TVGN_ROOT, TVGN_NEXT, TVGN_CHILD, TVGN_CARET = 0, 1, 4, 9

STYLE_DEFAULT = 32
STYLE_BRACELIGHT = 34
STYLE_BRACEBAD = 35
INDIC_ROUNDBOX = 7
INDIC_BOX = 6

# COLORREF helpers (0x00BBGGRR)
def rgb(r, gg, b):
    return r | (gg << 8) | (b << 16)

COLOUR = {
    "white": rgb(255, 255, 255),
    "black": rgb(0, 0, 0),
    "yellow_bg": rgb(255, 255, 128),     # #FFFF80
    "yellow2_bg": rgb(255, 255, 192),    # #FFFFC0
    "bat_ident": rgb(0x00, 0x70, 0xC1),
    "fatal": rgb(0xB0, 0x00, 0x20),
    "sel_bg": rgb(0x0A, 0x24, 0x6A),
    "caret_line": rgb(0xFF, 0xFF, 0x00),
    "caret_line_custom": rgb(0x12, 0x34, 0x56),
}

RESULTS = []


def record(name, ok, detail=""):
    RESULTS.append((name, ok))
    print("  %s %s%s" % ("PASS" if ok else "FAIL", name,
                         "" if ok else "  <- " + str(detail)[:180]), flush=True)


def skip(name, detail=""):
    print("  SKIP %s%s" % (name, ("  <- " + str(detail)[:120]) if detail else ""), flush=True)


def close_colour(a, b, tol=3):
    if a is None or b is None:
        return False
    return all(abs(((a >> s) & 0xFF) - ((b >> s) & 0xFF)) <= tol for s in (0, 8, 16))


def sci(hwnd, msg, wp=0, lp=0):
    return u.SendMessageW(hwnd, msg, wp, lp)


def find_main(pid, to=60):
    box = []

    @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    def cb(h, _):
        p = W.DWORD()
        u.GetWindowThreadProcessId(h, ctypes.byref(p))
        if p.value == pid:
            n = ctypes.create_unicode_buffer(64)
            u.GetClassNameW(h, n, 64)
            if n.value == "notepad2md":
                box.append(h)
                return False
        return True

    end = time.time() + to
    while time.time() < end:
        box.clear()
        u.EnumWindows(cb, 0)
        if box:
            return box[0]
        time.sleep(0.1)
    return None


def find_edit(hw):
    box = []

    @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    def cb(c, _):
        n = ctypes.create_unicode_buffer(64)
        u.GetClassNameW(c, n, 64)
        if n.value == "Scintilla":
            box.append(c)
            return False
        return True

    u.EnumChildWindows(hw, cb, 0)
    return box[0] if box else None


def find_dialog(pid, to=3.0):
    box = []

    @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    def cb(h, _):
        p = W.DWORD()
        u.GetWindowThreadProcessId(h, ctypes.byref(p))
        if p.value == pid:
            n = ctypes.create_unicode_buffer(64)
            u.GetClassNameW(h, n, 64)
            if n.value == "#32770" and u.IsWindowVisible(h):
                box.append(h)
                return False
        return True

    end = time.time() + to
    while time.time() < end:
        box.clear()
        u.EnumWindows(cb, 0)
        if box:
            return box[0]
        time.sleep(0.1)
    return None


def set_text(hw, s):
    buf = ctypes.create_unicode_buffer(s)
    u.SendMessageW(hw, 0x000C, 0, ctypes.addressof(buf))   # WM_SETTEXT


def get_text(hw, n=256):
    buf = ctypes.create_unicode_buffer(n)
    u.SendMessageW(hw, 0x000D, n, ctypes.addressof(buf))   # WM_GETTEXT
    return buf.value


def ping(hw, to=60000):
    r = ctypes.c_size_t()
    u.SendMessageTimeoutW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM, W.UINT, W.UINT,
                                      ctypes.POINTER(ctypes.c_size_t)]
    u.SendMessageTimeoutW.restype = ctypes.c_size_t
    return bool(u.SendMessageTimeoutW(hw, 0, 0, 0, 0x2, to, ctypes.byref(r)))


INI = """[Settings]
SaveSettings=0
SaveRecentFiles=0
MatchBraces=1
ShowWordCount=0
ShowInvisibleChars=0
ShowOutline=0
HighlightCurrentLine=1
HiliteWord=1
[Settings2]
FileLoadWarningMB=0
SingleFileInstance=0
ReuseWindow=0
"""

LEGACY_EXTRA = """[Batch Files]
FileNameExtensions=bat; cmd
Identifier=fore:#003CE6; back:#FFF1A8
[Log]
FileNameExtensions=log; logfile
Level: Fatal=bold; fore:#FFFFFF; back:#B00020
[Default Text]
Current Line Background (Color)=back:#123456; alpha:50
"""


def prepare(tag, extra=""):
    d = tempfile.mkdtemp(prefix="n2p2_" + tag + "_")
    exe = os.path.join(d, "notepad2md.exe")
    shutil.copy2(EXE, exe)
    with open(os.path.join(d, "notepad2md.ini"), "w", encoding="utf-16") as f:
        f.write(INI + extra)
    return d, exe


class App:
    def __init__(self, exe, path):
        self.path = path
        self.p = subprocess.Popen([exe, path])
        self.pid = self.p.pid
        self.hw = find_main(self.pid)
        self.edit = find_edit(self.hw) if self.hw else None

    def loaded(self, min_len=None, to=60):
        if min_len is None:
            min_len = os.path.getsize(self.path)
        end = time.time() + to
        while time.time() < end:
            if self.edit is None and self.hw:
                self.edit = find_edit(self.hw)
            if self.edit and ping(self.hw, 2000):
                if sci(self.edit, SCI_GETLENGTH) >= min_len:
                    return True
            time.sleep(0.05)
        return False

    def close(self):
        if self.p.poll() is None and self.hw:
            u.PostMessageW(self.hw, WM_CLOSE, 0, 0)
            end = time.time() + 10
            while time.time() < end and self.p.poll() is None:
                d = find_dialog(self.pid, 0.3)
                if d:
                    u.PostMessageW(d, WM_COMMAND, 7, 0)   # IDNO
                time.sleep(0.2)
        if self.p.poll() is None:
            self.p.kill()
            self.p.wait(5)


def write_file(d, name, text, enc="utf-8"):
    p = os.path.join(d, name)
    with open(p, "wb") as f:
        f.write(text.encode(enc))
    return p


def style_of(app, marker, within=1, enc="utf-8"):
    raw = open(app.path, "rb").read()
    needle = marker if isinstance(marker, bytes) else marker.encode(enc)
    off = raw.index(needle) + within
    return sci(app.edit, SCI_GETSTYLEAT, off)


def check_syntax(app, name, marker, within=1, need_fore=True):
    sid = style_of(app, marker, within)
    dflt = STYLE_DEFAULT
    back = sci(app.edit, SCI_STYLEGETBACK, sid)
    fore = sci(app.edit, SCI_STYLEGETFORE, sid)
    dback = sci(app.edit, SCI_STYLEGETBACK, dflt)
    dfore = sci(app.edit, SCI_STYLEGETFORE, dflt)
    record("%s 无背景（样式 %d 继承默认背景）" % (name, sid), back == dback,
           "back=%#x default=%#x" % (back, dback))
    if need_fore:
        record("%s 前景仍在" % name, fore != dfore,
               "fore=%#x default=%#x" % (fore, dfore))
    return sid


def client_screen(edit, pos):
    x = sci(edit, SCI_POINTXFROMPOSITION, 0, pos)
    y = sci(edit, SCI_POINTYFROMPOSITION, 0, pos)
    pt = W.POINT(int(x), int(y))
    u.ClientToScreen(edit, ctypes.byref(pt))
    return pt.x, pt.y


def screen_mode(points):
    hdc = u.GetDC(None)
    cs = []
    try:
        for x, y in points:
            c = g.GetPixel(hdc, int(x), int(y))
            if c != 0xFFFFFFFF:
                cs.append(c)
    finally:
        u.ReleaseDC(None, hdc)
    if not cs:
        return None
    return Counter(cs).most_common(1)[0][0]


def bring_front(app):
    top = ctypes.c_void_p(0xFFFFFFFFFFFFFFFF)     # HWND_TOPMOST
    u.ShowWindow(app.hw, 5)
    u.SetWindowPos(app.hw, top, 0, 0, 0, 0, 0x0001 | 0x0002 | 0x0040)
    u.BringWindowToTop(app.hw)
    u.SetForegroundWindow(app.hw)
    time.sleep(0.5)


def back_to_normal(app):
    u.SetWindowPos(app.hw, ctypes.c_void_p(0xFFFFFFFFFFFFFFFE), 0, 0, 0, 0,
                   0x0001 | 0x0002)


def visual_eol(app, name, line, ref_line):
    """Row-fill check: the area right of the line end must be editor background."""
    e = app.edit
    bring_front(app)
    try:
        th = sci(e, SCI_TEXTHEIGHT, 0, line) or 16
        rx, ry = client_screen(e, sci(e, SCI_GETLINEENDPOSITION, line))
        pts = [(rx + dx, int(ry) + 2 + dy)
               for dx in range(20, 200, 10) for dy in range(0, int(th) - 4, 5)]
        rrx, rry = client_screen(e, sci(e, SCI_GETLINEENDPOSITION, ref_line))
        ref_pts = [(rrx + dx, int(rry) + 2 + dy)
                   for dx in range(20, 200, 10) for dy in range(0, int(th) - 4, 5)]
        got = screen_mode(pts)
        ref = screen_mode(ref_pts)
        if got is None or ref is None:
            skip(name + " 行尾像素校验", "无法截取")
        else:
            record(name + " 行尾不再填充背景", close_colour(got, ref),
                   "line=%#x ref=%#x" % (got, ref))
    finally:
        back_to_normal(app)


def visual_check(app, name, start, end):
    """屏幕像素：词元区域的主色必须等于编辑器背景；选中后必须变化。"""
    e = app.edit
    bring_front(app)

    x1, y1 = client_screen(e, start)
    x2, _ = client_screen(e, end)
    line = sci(e, SCI_LINEFROMPOSITION, start)
    th = sci(e, SCI_TEXTHEIGHT, 0, line) or 16
    if x2 <= x1:
        x2 = x1 + 20

    pts = [(x, y) for x in range(int(x1) + 2, int(x2) - 1, 3)
           for y in range(int(y1) + 2, int(y1) + int(th) - 2, 3)]
    line_end = sci(e, SCI_GETLINEENDPOSITION, line)
    rx, _ = client_screen(e, line_end)
    ref_pts = [(rx + 20 + dx, int(y1) + 2 + dy)
               for dx in range(0, 90, 5) for dy in range(0, int(th) - 4, 5)]

    tok = screen_mode(pts)
    ref = screen_mode(ref_pts)
    if tok is None or ref is None:
        skip(name + " 像素校验", "无法截取屏幕像素")
        return
    record(name + " 像素：词元底色=编辑器底色", close_colour(tok, ref),
           "token=%#x ref=%#x" % (tok, ref))

    sci(e, SCI_SETSEL, start, end)
    sci(e, 2380, 1, 0)          # SCI_SETFOCUS: paint the selection
    time.sleep(0.3)
    sel = screen_mode(pts)
    sci(e, 2380, 0, 0)
    sci(e, SCI_SETSEL, start, start)
    if sel is None:
        skip(name + " 选区像素校验", "无法截取")
    else:
        record(name + " 像素：选区仍有背景（对照）", not close_colour(sel, ref),
               "sel=%#x ref=%#x" % (sel, ref))
    back_to_normal(app)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", default=os.path.join(
        os.path.dirname(__file__), "..", "..", "bin_new", "notepad2md.exe"))
    args = ap.parse_args()
    global EXE
    EXE = os.path.abspath(args.exe)
    if not os.path.exists(EXE):
        print("exe 不存在: " + EXE)
        return 2

    try:
        u.SetProcessDPIAware()
    except Exception:
        pass

    d, exe = prepare("main")
    files = {
        "bat": write_file(d, "t.bat",
                          "@echo off\r\nset NAME=Jack\r\nif \"%NAME%\"==\"Jack\" goto :other\r\necho %PATH%\r\n:test\r\necho %TEMP% %~dp0 %%a\r\n"),
        "md": write_file(d, "t.md",
                         "# Heading\n\nSome text here\n\n```c\nint x;\n```\n\nInline `code` here\n"),
        "log": write_file(d, "t.log",
                          "2024-01-01 10:00:00 FATAL boom\n2024-01-01 10:00:01 INFO ok\n"),
        "html": write_file(d, "t.html", "<div><foo>x</foo></div>\n"),
        "css": write_file(d, "t.css", "@media screen { p { colr: red; } }\n"),
        "diff": write_file(d, "t.diff", "--- a\n+++ b\n@@ -1 +1 @@\n-old\n+new\n"),
        "sql": write_file(d, "t.sql", "SELECT 'abc' FROM t;\n"),
        "ps": write_file(d, "t.ps1", "Get-ChildItem -Path .\n"),
        "yaml": write_file(d, "t.yaml", "key: |\n  block body\n"),
        "sh": write_file(d, "t.sh", "cat <<EOF\nbody line\nEOF\n"),
        "js": write_file(d, "t.js", "var r = /abc/;\n"),
        "pl": write_file(d, "t.pl", "=pod\nhello\n=cut\n\nmy $r = /abc/;\n"),
        "mak": write_file(d, "Makefile", "all: dep\n"),
    }

    print("[语法样式：无背景]")
    bat = App(exe, files["bat"])
    try:
        bat.loaded()
        bat.path = files["bat"]
        sid_ident = check_syntax(bat, "BAT Identifier(%PATH%)", b"%PATH%")
        check_syntax(bat, "BAT Identifier(%~dp0)", b"%~dp0")
        check_syntax(bat, "BAT Identifier(%%a)", b"%%a")
        sid_label = check_syntax(bat, "BAT Label(:test)", b":test")
        record("BAT Identifier 前景 = #0070C1",
               sci(bat.edit, SCI_STYLEGETFORE, sid_ident) == COLOUR["bat_ident"],
               "%#x" % sci(bat.edit, SCI_STYLEGETFORE, sid_ident))
        record("BAT Label 前景 = #C80000",
               sci(bat.edit, SCI_STYLEGETFORE, sid_label) == rgb(0xC8, 0, 0),
               "%#x" % sci(bat.edit, SCI_STYLEGETFORE, sid_label))

        start = open(files["bat"], "rb").read().index(b"%PATH%")
        visual_check(bat, "BAT %PATH%", start, start + 6)
        raw = open(files["bat"], "rb").read()
        label_line = raw[:raw.index(b":test")].count(b"\n")
        visual_eol(bat, "BAT Label 整行", label_line, 0)

        # 编辑器状态：当前行
        record("当前行背景仍生效",
               sci(bat.edit, SCI_GETCARETLINEVISIBLE) == 1 and
               sci(bat.edit, SCI_GETCARETLINEBACK) == COLOUR["caret_line"],
               "vis=%s back=%#x" % (sci(bat.edit, SCI_GETCARETLINEVISIBLE),
                                    sci(bat.edit, SCI_GETCARETLINEBACK)))
        record("当前行 alpha=50", sci(bat.edit, SCI_GETCARETLINEBACKALPHA) == 50,
               sci(bat.edit, SCI_GETCARETLINEBACKALPHA))
        # 括号样式（编辑器状态）
        record("括号匹配样式保留（前景）",
               sci(bat.edit, SCI_STYLEGETFORE, STYLE_BRACELIGHT) == rgb(255, 0, 0) and
               sci(bat.edit, SCI_STYLEGETFORE, STYLE_BRACEBAD) == rgb(0, 0, 128),
               "light=%#x bad=%#x" % (sci(bat.edit, SCI_STYLEGETFORE, STYLE_BRACELIGHT),
                                      sci(bat.edit, SCI_STYLEGETFORE, STYLE_BRACEBAD)))
        record("括号样式无显式背景",
               sci(bat.edit, SCI_STYLEGETBACK, STYLE_BRACELIGHT) ==
               sci(bat.edit, SCI_STYLEGETBACK, STYLE_DEFAULT),
               "%#x" % sci(bat.edit, SCI_STYLEGETBACK, STYLE_BRACELIGHT))
        # 同词 indicator
        pos = open(files["bat"], "rb").read().index(b"echo")
        sci(bat.edit, SCI_SETSEL, pos, pos + 4)
        time.sleep(0.4)
        record("同词 indicator 仍是圆框高亮",
               sci(bat.edit, SCI_INDICGETSTYLE, 2) == INDIC_ROUNDBOX and
               sci(bat.edit, SCI_INDICGETFORE, 2) == rgb(255, 200, 0),
               "style=%s fore=%#x" % (sci(bat.edit, SCI_INDICGETSTYLE, 2),
                                      sci(bat.edit, SCI_INDICGETFORE, 2)))
        record("同词 indicator 已填充", sci(bat.edit, SCI_INDICATORVALUEAT, 2, pos) != 0,
               sci(bat.edit, SCI_INDICATORVALUEAT, 2, pos))
    finally:
        bat.close()

    for key, marker, within, need_fore in (
            ("md", b"# Heading", 2, True),
            ("md", b"int x;", 1, True),
            ("md", b"`code`", 2, True),
            ("log", b"FATAL", 1, True),
            ("js", b"/abc/", 2, True),
            ("pl", b"/abc/", 2, True),
            ("pl", b"hello", 1, True),
            ("sql", b"'abc'", 2, True),
            ("ps", b"Get-ChildItem", 3, True),
            ("yaml", b"block body", 2, True),
            ("sh", b"body line", 2, False),
            ("mak", b"all", 1, False),
            ("css", b"@media", 2, False)):
        a = App(exe, files[key])
        try:
            a.loaded()
            a.path = files[key]
            name = "%s %s" % (key, marker.decode())
            check_syntax(a, name, marker, within, need_fore)
            raw = open(files[key], "rb").read()
            if key == "log":
                sid = style_of(a, b"FATAL", 1)
                record("Log Fatal 前景 = #B00020（不是白色）",
                       sci(a.edit, SCI_STYLEGETFORE, sid) == COLOUR["fatal"],
                       "%#x" % sci(a.edit, SCI_STYLEGETFORE, sid))
            if key == "md" and marker == b"# Heading":
                s0 = raw.index(b"# Heading")
                visual_check(a, "Markdown Header1", s0 + 2, s0 + 9)
            if key == "md" and marker == b"int x;":
                s0 = raw.index(b"int x;")
                visual_check(a, "Markdown 代码块", s0, s0 + 6)
            if key == "sh":
                # the lexer does not emit HERE_Q for this sample, check the table
                dback = sci(a.edit, SCI_STYLEGETBACK, STYLE_DEFAULT)
                record("sh here-doc 样式无背景（13）",
                       sci(a.edit, SCI_STYLEGETBACK, 13) == dback,
                       "%#x" % sci(a.edit, SCI_STYLEGETBACK, 13))
                record("sh here-doc 前景仍在（13）",
                       sci(a.edit, SCI_STYLEGETFORE, 13) == rgb(0x4B, 0x4B, 0x4B),
                       "%#x" % sci(a.edit, SCI_STYLEGETFORE, 13))
            if key == "pl" and marker == b"hello":
                visual_eol(a, "Perl POD 整行", raw[:raw.index(b"hello")].count(b"\n"), 3)
        finally:
            a.close()

    print("[Diagnostic / Diff：背景保留]")
    diag = {
        "html": [(2, COLOUR["yellow_bg"], "HTML Unknown Tag"),
                 (4, COLOUR["yellow_bg"], "HTML Unknown Attribute")],
        "css": [(4, COLOUR["yellow_bg"], "CSS Unknown Pseudo-class"),
                (7, COLOUR["yellow_bg"], "CSS Unknown Property")],
        "pl": [(1, COLOUR["yellow_bg"], "Perl Error")],
        "yaml": [(8, COLOUR["yellow2_bg"], "YAML Error")],
        "sh": [(1, COLOUR["yellow2_bg"], "Shell Error")],
    }
    for key, items in diag.items():
        a = App(exe, files[key])
        try:
            a.loaded()
            a.path = files[key]
            dback = sci(a.edit, SCI_STYLEGETBACK, STYLE_DEFAULT)
            for sid, want, label in items:
                got = sci(a.edit, SCI_STYLEGETBACK, sid)
                record("%s 背景保留" % label, got == want and got != dback,
                       "back=%#x want=%#x" % (got, want))
        finally:
            a.close()

    a = App(exe, files["diff"])
    try:
        a.loaded()
        a.path = files["diff"]
        dback = sci(a.edit, SCI_STYLEGETBACK, STYLE_DEFAULT)
        for sid, label in ((3, "Diff Header"), (5, "Diff Deleted"), (6, "Diff Added"),
                           (7, "Diff Changed")):
            back = sci(a.edit, SCI_STYLEGETBACK, sid)
            record("%s 背景保留" % label, back != dback, "%#x" % back)
    finally:
        a.close()

    print("[查找 indicator]")
    a = App(exe, files["bat"])
    try:
        a.loaded()
        a.path = files["bat"]
        u.PostMessageW(a.hw, WM_COMMAND, IDM_EDIT_FIND, 0)
        dlg = find_dialog(a.pid, 3)
        if not dlg:
            record("查找对话框", False, "没有弹出")
        else:
            set_text(u.GetDlgItem(dlg, IDC_FINDTEXT), "echo")
            u.SendMessageW(u.GetDlgItem(dlg, IDC_FINDMARKALL), 0x00F1, 1, 0)   # BM_SETCHECK
            u.PostMessageW(dlg, WM_COMMAND, IDC_FINDMARKALL, 0)
            time.sleep(0.8)
            record("查找 indicator 仍是圆框高亮",
                   sci(a.edit, SCI_INDICGETSTYLE, 8) == INDIC_ROUNDBOX and
                   sci(a.edit, SCI_INDICGETFORE, 8) == rgb(0, 160, 255),
                   "style=%s fore=%#x" % (sci(a.edit, SCI_INDICGETSTYLE, 8),
                                          sci(a.edit, SCI_INDICGETFORE, 8)))
            pos = open(files["bat"], "rb").read().index(b"echo")
            record("查找结果仍有高亮", sci(a.edit, SCI_INDICATORVALUEAT, 8, pos) != 0,
                   sci(a.edit, SCI_INDICATORVALUEAT, 8, pos))
            u.PostMessageW(dlg, WM_COMMAND, IDCANCEL, 0)
            time.sleep(0.3)
    finally:
        a.close()

    print("[方案编辑器 Back 按钮]")
    a = App(exe, files["bat"])
    try:
        a.loaded()
        u.PostMessageW(a.hw, WM_COMMAND, IDM_VIEW_SCHEMECONFIG, 0)
        dlg = find_dialog(a.pid, 5)
        if not dlg:
            record("方案编辑器打开", False, "没有弹出")
        else:
            tree = u.GetDlgItem(dlg, IDC_STYLELIST)

            def nth_in(first, n):
                item = first
                for _ in range(n):
                    item = sci(tree, TVM_GETNEXTITEM, TVGN_NEXT, item)
                    if not item:
                        break
                return item

            root0 = sci(tree, TVM_GETNEXTITEM, TVGN_ROOT, 0)
            sel_style = nth_in(sci(tree, TVM_GETNEXTITEM, TVGN_CHILD, root0), 6)
            sci(tree, TVM_SELECTITEM, TVGN_CARET, sel_style)
            time.sleep(0.4)
            record("Editor State（Selected Text）Back 可用",
                   bool(u.IsWindowEnabled(u.GetDlgItem(dlg, IDC_STYLEBACK))) and
                   "back:" in get_text(u.GetDlgItem(dlg, IDC_STYLEEDIT)),
                   "text=%r" % get_text(u.GetDlgItem(dlg, IDC_STYLEEDIT))[:60])

            bat_root = nth_in(root0, 20)
            ident = nth_in(sci(tree, TVM_GETNEXTITEM, TVGN_CHILD, bat_root), 3)
            sci(tree, TVM_SELECTITEM, TVGN_CARET, ident)
            time.sleep(0.4)
            record("Syntax（BAT Identifier）Back 禁用",
                   not u.IsWindowEnabled(u.GetDlgItem(dlg, IDC_STYLEBACK)),
                   get_text(u.GetDlgItem(dlg, IDC_STYLEEDIT))[:80])
            record("语法样式编辑框不含 back:",
                   "back:" not in get_text(u.GetDlgItem(dlg, IDC_STYLEEDIT)),
                   get_text(u.GetDlgItem(dlg, IDC_STYLEEDIT))[:80])
            u.PostMessageW(dlg, WM_COMMAND, IDCANCEL, 0)
            time.sleep(0.4)
    finally:
        a.close()

    print("[旧 ini 兼容 / 迁移]")
    dl, exel = prepare("legacy", LEGACY_EXTRA)
    try:
        p = write_file(dl, "old.bat", "@echo off\r\necho %PATH%\r\n")
        a = App(exel, p)
        try:
            a.loaded()
            a.path = p
            sid = style_of(a, b"%PATH%", 1)
            record("旧 ini：BAT 背景被忽略",
                   sci(a.edit, SCI_STYLEGETBACK, sid) ==
                   sci(a.edit, SCI_STYLEGETBACK, STYLE_DEFAULT),
                   "%#x" % sci(a.edit, SCI_STYLEGETBACK, sid))
            record("旧 ini：BAT 前景保留用户缓存值",
                   sci(a.edit, SCI_STYLEGETFORE, sid) == rgb(0x00, 0x3C, 0xE6),
                   "%#x" % sci(a.edit, SCI_STYLEGETFORE, sid))
        finally:
            a.close()

        p = write_file(dl, "old.log", "2024-01-01 10:00:00 FATAL boom\n")
        a = App(exel, p)
        try:
            a.loaded()
            a.path = p
            sid = style_of(a, b"FATAL", 1)
            record("旧 ini：Fatal 背景被忽略并迁移前景",
                   sci(a.edit, SCI_STYLEGETBACK, sid) ==
                   sci(a.edit, SCI_STYLEGETBACK, STYLE_DEFAULT) and
                   sci(a.edit, SCI_STYLEGETFORE, sid) == COLOUR["fatal"],
                   "back=%#x fore=%#x" % (sci(a.edit, SCI_STYLEGETBACK, sid),
                                          sci(a.edit, SCI_STYLEGETFORE, sid)))
        finally:
            a.close()

        p = write_file(dl, "old.txt", "hello\n")
        a = App(exel, p)
        try:
            a.loaded()
            a.path = p
            record("旧 ini：当前行自定义背景仍生效",
                   sci(a.edit, SCI_GETCARETLINEBACK) == COLOUR["caret_line_custom"],
                   "%#x" % sci(a.edit, SCI_GETCARETLINEBACK))
        finally:
            a.close()
    finally:
        shutil.rmtree(dl, ignore_errors=True)

    shutil.rmtree(d, ignore_errors=True)

    nfail = sum(1 for _, ok in RESULTS if not ok)
    print("\nP2 样式规范 E2E: 通过 %d, 失败 %d" % (len(RESULTS) - nfail, nfail))
    return 0 if nfail == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
