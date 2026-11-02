#!/usr/bin/env python3
"""P3 超大文件纯文本模式 E2E。

需要数 GB 磁盘与内存，刻意不放进 run_all.sh，单独运行：
    python tests/run/e2e_plaintext_mode.py
验证：1 GiB 提示与取消、>1 GiB 纯文本模式、无 Lexer、预览/大纲拒绝、
搜索/编辑/保存/重开、以及 Scintilla 2 GB 技术上限的安全失败。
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

u = ctypes.WinDLL("user32", use_last_error=True)
k = ctypes.WinDLL("kernel32", use_last_error=True)
psapi = ctypes.WinDLL("psapi")

u.SendMessageW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM]
u.SendMessageW.restype = ctypes.c_ssize_t
u.PostMessageW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM]
u.SendMessageTimeoutW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM, W.UINT, W.UINT,
                                  ctypes.POINTER(ctypes.c_size_t)]
u.SendMessageTimeoutW.restype = ctypes.c_size_t

WM_COMMAND, WM_CLOSE, WM_CHAR = 0x111, 0x10, 0x102
IDYES, IDNO, IDCANCEL, IDOK = 6, 7, 2, 1
SCLEX_NULL = 1
SCI_GETLENGTH = 2006
SCI_GETSTYLEAT = 2010
SCI_GETMODIFY = 2159
SCI_SETSEL = 2160
SCI_GETSELECTIONSTART = 2143
SCI_GETSELECTIONEND = 2145
SCI_GOTOPOS = 2025
SCI_LINEEND = 2314
SCI_GETLEXER = 4002
SCI_GETENDSTYLED = 2028
SCI_GETCURRENTPOS = 2008
IDM_FILE_SAVE = 40004
IDM_EDIT_FIND = 40364
IDM_VIEW_MDPREVIEW = 40445
IDM_VIEW_OUTLINE = 40448
IDC_FINDTEXT = 100
GIB = 1024 ** 3
MB = 1024 * 1024

RESULTS = []


def record(name, ok, detail=""):
    RESULTS.append((name, ok))
    print("  %s %s%s" % ("PASS" if ok else "FAIL", name,
                         "" if ok else "  <- " + str(detail)[:180]), flush=True)


def sci(hwnd, msg, wp=0, lp=0, to=60000):
    r = ctypes.c_size_t()
    if not u.SendMessageTimeoutW(hwnd, msg, wp, lp, 0x2, to, ctypes.byref(r)):
        return None
    return r.value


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
        time.sleep(0.05)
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


def find_dialog(pid, to=3.0, exclude=()):
    box = []

    @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    def cb(h, _):
        if h in exclude:
            return True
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


def dialog_text(h):
    out = []

    @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    def cb(c, _):
        n = u.GetWindowTextLengthW(c)
        if n:
            b = ctypes.create_unicode_buffer(n + 1)
            u.GetWindowTextW(c, b, n + 1)
            if b.value.strip():
                out.append(b.value.strip())
        return True

    u.EnumChildWindows(h, cb, 0)
    return " | ".join(out)


def set_text(hw, s):
    buf = ctypes.create_unicode_buffer(s)
    u.SendMessageW(hw, 0x000C, 0, ctypes.cast(buf, ctypes.c_void_p).value)


def ping(hw, to=60000):
    r = ctypes.c_size_t()
    return bool(u.SendMessageTimeoutW(hw, 0, 0, 0, 0x2, to, ctypes.byref(r)))


def get_text(hw, n=256):
    buf = ctypes.create_unicode_buffer(n)
    u.SendMessageW(hw, 0x000D, n, ctypes.cast(buf, ctypes.c_void_p).value)
    return buf.value


class PMC(ctypes.Structure):
    _fields_ = [("cb", W.DWORD), ("PageFaultCount", W.DWORD),
                ("PeakWorkingSetSize", ctypes.c_size_t), ("WorkingSetSize", ctypes.c_size_t),
                ("QuotaPeakPagedPoolUsage", ctypes.c_size_t), ("QuotaPagedPoolUsage", ctypes.c_size_t),
                ("QuotaPeakNonPagedPoolUsage", ctypes.c_size_t), ("QuotaNonPagedPoolUsage", ctypes.c_size_t),
                ("PagefileUsage", ctypes.c_size_t), ("PeakPagefileUsage", ctypes.c_size_t)]


psapi.GetProcessMemoryInfo.argtypes = [W.HANDLE, ctypes.POINTER(PMC), W.DWORD]


def peak_mb(pid):
    h = k.OpenProcess(0x1000 | 0x0010, False, pid)
    if not h:
        return None
    m = PMC()
    m.cb = ctypes.sizeof(m)
    ok = psapi.GetProcessMemoryInfo(h, ctypes.byref(m), m.cb)
    k.CloseHandle(h)
    return round(m.PeakPagefileUsage / MB) if ok else None


INI = """[Settings]
SaveSettings=0
SaveRecentFiles=0
MatchBraces=1
ShowWordCount=1
ShowInvisibleChars=0
ShowOutline=0
HighlightCurrentLine=0
[Settings2]
FileLoadWarningMB=0
SingleFileInstance=0
ReuseWindow=0
"""


def prepare():
    d = tempfile.mkdtemp(prefix="n2p3_")
    exe = os.path.join(d, "notepad2md.exe")
    shutil.copy2(EXE, exe)
    with open(os.path.join(d, "notepad2md.ini"), "w", encoding="utf-16") as f:
        f.write(INI)
    return d, exe


class App:
    def __init__(self, exe, path):
        self.p = subprocess.Popen([exe, path])
        self.pid = self.p.pid
        self.hw = None
        self.edit = None

    def alive(self):
        return self.p.poll() is None

    def wait(self, want=None, prompts=None, to=300):
        """Answer visible dialogs with `prompts` (IDYES/IDNO) and wait for want len."""
        end = time.time() + to
        while time.time() < end:
            if not self.alive():
                return False
            if self.hw is None:
                self.hw = find_main(self.pid, 0.5)
            d = find_dialog(self.pid, 0.1)
            if d:
                if prompts is not None:
                    prompts.append(dialog_text(d))
                    u.PostMessageW(d, WM_COMMAND, answer_for(d), 0)
                time.sleep(0.2)
                continue
            if self.hw and self.edit is None:
                self.edit = find_edit(self.hw)
            if self.edit and ping(self.hw, 1000):
                n = sci(self.edit, SCI_GETLENGTH)
                if want is None:
                    if n is not None:
                        return True
                elif n is not None and n >= want:
                    return True
            time.sleep(0.1)
        return False

    def close(self):
        if self.alive() and self.hw:
            u.PostMessageW(self.hw, WM_CLOSE, 0, 0)
            end = time.time() + 10
            while time.time() < end and self.alive():
                d = find_dialog(self.pid, 0.3)
                if d:
                    u.PostMessageW(d, WM_COMMAND, IDNO, 0)
                time.sleep(0.2)
        if self.alive():
            self.p.kill()
            self.p.wait(5)


ANSWER = {"yes": IDYES, "no": IDNO}


def answer_for(dlg):
    return ANSWER["__next__"]


def write_utf8(path, size, head=b"2024-01-01 10:00:00 INFO [w1] handled request 12345\n",
               md=False):
    unit = ("# Heading\n\ntext **bold** `code`\n\n" if md else
            "2024-01-01 10:00:00 INFO [w1] handled request 12345\n").encode()
    with open(path, "wb") as f:
        left = size
        chunk = unit * max(1, (65536 // len(unit)))
        while left > 0:
            f.write(chunk[:left])
            left -= min(left, len(chunk))


def write_utf16(path, size):
    unit = "2024-01-01 10:00:00 INFO [w1] handled request 12345\n".encode("utf-16-le")
    with open(path, "wb") as f:
        f.write(b"\xff\xfe")
        left = size - 2
        chunk = unit * max(1, (65536 // len(unit)))
        while left > 0:
            f.write(chunk[:left])
            left -= min(left, len(chunk))


def find_text(app, text, to=15):
    """Open Find, search from the top, answer wrap prompts, return True on a selection."""
    sci(app.edit, SCI_GOTOPOS, 0)
    u.PostMessageW(app.hw, WM_COMMAND, IDM_EDIT_FIND, 0)
    fd = find_dialog(app.pid, 5)
    if not fd:
        return False
    set_text(u.GetDlgItem(fd, IDC_FINDTEXT), text)
    u.PostMessageW(fd, WM_COMMAND, IDOK, 0)
    end = time.time() + to
    found = False
    while time.time() < end:
        dlg = find_dialog(app.pid, 0.1, exclude=(fd,))
        if dlg:
            u.PostMessageW(dlg, WM_COMMAND, IDOK, 0)   # accept wrap / close "not found"
            time.sleep(0.2)
            continue
        ss = sci(app.edit, SCI_GETSELECTIONSTART, to=3000)
        se = sci(app.edit, SCI_GETSELECTIONEND, to=3000)
        if ss is not None and se is not None and se > ss:
            found = True
            break
        time.sleep(0.2)
    u.PostMessageW(fd, WM_COMMAND, IDCANCEL, 0)
    time.sleep(0.3)
    return found


def close_all_dialogs(pid, to=3.0):
    end = time.time() + to
    while time.time() < end:
        d = find_dialog(pid, 0.1)
        if not d:
            return True
        u.PostMessageW(d, WM_COMMAND, IDOK, 0)
        time.sleep(0.15)
    return find_dialog(pid, 0.1) is None



def plain_case(exe, path, prompt_yes=True):
    """Open a >1GiB file, answer the plain-mode prompt, return (ok, app, prompts)."""
    prompts = []
    ANSWER["__next__"] = IDYES if prompt_yes else IDNO
    a = App(exe, path)
    ok = a.wait(want=None, prompts=prompts, to=420)
    return ok, a, prompts


def main():
    global EXE
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", default=os.path.join(
        os.path.dirname(__file__), "..", "..", "bin_new", "notepad2md.exe"))
    ap.add_argument("--keep", action="store_true")
    args = ap.parse_args()
    EXE = os.path.abspath(args.exe)
    if not os.path.exists(EXE):
        print("exe 不存在: " + EXE)
        return 2

    d, exe = prepare()
    big = 1 * GIB + 1
    try:
        # ---------- 1. >1 GiB prompt / cancel (sparse file, no read) ----------
        print("[>1 GiB 提示与取消]")
        p = os.path.join(d, "cancel.log")
        with open(p, "wb") as f:
            f.truncate(GIB + 4096)
        size0 = os.path.getsize(p)
        ANSWER["__next__"] = IDNO
        a = App(exe, p)
        prompts = []
        dlg = find_dialog(a.pid, 20)
        if dlg:
            prompts.append(dialog_text(dlg))
            u.PostMessageW(dlg, WM_COMMAND, IDNO, 0)
        time.sleep(0.8)
        if a.hw is None:
            a.hw = find_main(a.pid, 5)
        if a.edit is None and a.hw:
            a.edit = find_edit(a.hw)
        n = sci(a.edit, SCI_GETLENGTH, to=3000) if a.edit else -1
        title = get_text(a.hw, 256) if a.hw else ""
        record("弹出纯文本模式提示", any("纯文本" in x or "plain text" in x.lower() for x in prompts),
               prompts[:1])
        record("取消后不打开", n == 0 and os.path.getsize(p) == size0, "len=%r size=%d" % (n, size0))
        a.close()
        os.remove(p)

        # ---------- 2. normal mode at 1 GiB - 1 ----------
        print("[1 GiB - 1：普通模式]")
        p = os.path.join(d, "normal.log")
        write_utf8(p, GIB - 1)
        ANSWER["__next__"] = IDYES
        a = App(exe, p)
        t0 = time.time()
        ok = a.wait(want=GIB - 1, prompts=[], to=300)
        record("1 GiB - 1 正常打开", ok, "len=%r" % (sci(a.edit, SCI_GETLENGTH) if a.edit else None))
        if ok:
            lex = sci(a.edit, SCI_GETLEXER)
            es = sci(a.edit, SCI_GETENDSTYLED)
            record("普通模式仍启用 Lexer", lex not in (None, 0), "lexer=%r" % lex)
            record("P1 可视区着色（未全文着色）", es is not None and es < GIB - 1, "endStyled=%r" % es)
        a.close()
        os.remove(p)

        # ---------- 3. plain mode: 1 GiB + 1 Markdown ----------
        print("[1 GiB + 1：纯文本模式]")
        p = os.path.join(d, "big.md")
        write_utf8(p, big, md=True)
        prompts = []
        after_len = None
        ANSWER["__next__"] = IDYES
        a = App(exe, p)
        t0 = time.time()
        ok = a.wait(want=big, prompts=prompts, to=420)
        open_s = time.time() - t0
        record("打开前提示纯文本模式", any("纯文本" in x or "plain text" in x.lower() for x in prompts),
               prompts[:1])
        record("按确认后成功打开（%.1fs）" % open_s, ok,
               "len=%r" % (sci(a.edit, SCI_GETLENGTH) if a.edit else None))
        if ok:
            record("进入纯文本模式（SCLEX_NULL）", sci(a.edit, SCI_GETLEXER) == SCLEX_NULL,
                   "lexer=%r" % sci(a.edit, SCI_GETLEXER))
            mid = big // 2
            sci(a.edit, SCI_GOTOPOS, mid)
            sci(a.edit, SCI_LINEEND)
            time.sleep(0.2)
            pos = sci(a.edit, SCI_GETCURRENTPOS)
            st = sci(a.edit, SCI_GETSTYLEAT, pos + 1 if pos + 1 < big else 0)
            record("可见文本无语法样式", st == 0, "style=%r" % st)

            # typing latency: the first edit after a caret move pays a one-time
            # gap-buffer copy (Scintilla 2.24); steady state must stay fast.
            times = []
            for _ in range(20):
                t = time.perf_counter()
                u.SendMessageW(a.edit, WM_CHAR, ord("x"), 0)
                times.append((time.perf_counter() - t) * 1000)
            steady = sorted(times[3:])
            med = steady[len(steady) // 2]
            record("纯文本模式稳定打字中位数 < 20ms", med < 20,
                   "median=%.1f ms, first=%.0f ms, max=%.0f ms" %
                   (med, times[0], max(times)))
            record("搜索可用", find_text(a, "Heading", to=40), "")
            # preview / outline are refused
            u.PostMessageW(a.hw, WM_COMMAND, IDM_VIEW_MDPREVIEW, 0)
            dlg = find_dialog(a.pid, 3)
            msg = dialog_text(dlg) if dlg else ""
            record("Preview 被拒绝", dlg is not None and
                   ("纯文本" in msg or "plain text" in msg.lower()), msg[:80])
            if dlg:
                u.PostMessageW(dlg, WM_COMMAND, IDOK, 0)
                time.sleep(0.3)
            close_all_dialogs(a.pid)
            u.PostMessageW(a.hw, WM_COMMAND, IDM_VIEW_OUTLINE, 0)
            dlg = find_dialog(a.pid, 3)
            msg = dialog_text(dlg) if dlg else ""
            record("大纲被拒绝", dlg is not None and
                   ("纯文本" in msg or "plain text" in msg.lower()), msg[:80])
            if dlg:
                u.PostMessageW(dlg, WM_COMMAND, IDOK, 0)
                time.sleep(0.3)

            close_all_dialogs(a.pid)
            # edit at the end, save
            marker = b"P3MARK"
            sci(a.edit, SCI_GOTOPOS, sci(a.edit, SCI_GETLENGTH))
            u.SendMessageW(a.edit, WM_CHAR, ord("\n"), 0)
            for ch in marker:
                u.SendMessageW(a.edit, WM_CHAR, ch, 0)
            ping(a.hw, 30000)
            before_save_len = sci(a.edit, SCI_GETLENGTH)
            u.PostMessageW(a.hw, WM_COMMAND, IDM_FILE_SAVE, 0)
            end = time.time() + 180
            while time.time() < end:
                if sci(a.edit, SCI_GETMODIFY, to=180000) == 0:
                    break
                dlg = find_dialog(a.pid, 0.1)
                if dlg:
                    u.PostMessageW(dlg, WM_COMMAND, IDOK, 0)
                time.sleep(0.2)
            saved = sci(a.edit, SCI_GETMODIFY) == 0
            after_len = sci(a.edit, SCI_GETLENGTH)
            record("纯文本模式保存成功", saved, "size=%d" % os.path.getsize(p))
            record("保存后文件长度一致", after_len is not None and os.path.getsize(p) == after_len,
                   "before_save=%r file=%d after=%r" %
                   (before_save_len, os.path.getsize(p), after_len))
            peak = peak_mb(a.pid)
            print("        peak memory: %s MB, open %.1fs" % (peak, open_s))
        a.close()

        # ---------- 4. reopen the saved plain document and find the marker ----------
        print("[重开纯文本文件]")
        prompts = []
        ANSWER["__next__"] = IDYES
        a = App(exe, p)
        ok = a.wait(want=after_len, prompts=prompts, to=420)
        record("重开后长度一致", ok,
               "len=%r" % (sci(a.edit, SCI_GETLENGTH) if a.edit else None))
        if ok:
            record("重开后能搜到新插入的内容", find_text(a, "P3MARK", to=30), "")
        a.close()
        os.remove(p)

        # ---------- 5. 2 GiB UTF-8: technical limit, safe failure ----------
        print("[2 GiB UTF-8：Scintilla 技术上限]")
        p = os.path.join(d, "too_big.log")
        write_utf8(p, 2 * GIB)
        prompts = []
        ANSWER["__next__"] = IDYES
        a = App(exe, p)
        # The plain prompt is answered Yes, then the doc-limit error appears.
        end = time.time() + 180
        err = None
        while time.time() < end and a.alive():
            dlg = find_dialog(a.pid, 0.3)
            if dlg:
                t = dialog_text(dlg)
                if "2 GB" in t or "2GB" in t:
                    err = t
                    u.PostMessageW(dlg, WM_COMMAND, IDOK, 0)
                    break
                prompts.append(t)
                u.PostMessageW(dlg, WM_COMMAND, IDYES, 0)
                continue
            if a.hw is None:
                a.hw = find_main(a.pid, 0.5)
            if a.edit is None and a.hw:
                a.edit = find_edit(a.hw)
            time.sleep(0.1)
        time.sleep(0.5)
        n = sci(a.edit, SCI_GETLENGTH, to=3000) if a.edit else -1
        record("2 GiB UTF-8 明确拒绝（2 GB 技术上限）", err is not None, err[:100] if err else "")
        record("拒绝后编辑器为空", n == 0, "len=%r" % n)
        record("拒绝后原文件完整", os.path.getsize(p) == 2 * GIB, os.path.getsize(p))
        a.close()
        os.remove(p)

        # ---------- 6. 2 GiB UTF-16 source -> ~1 GiB doc, plain mode ----------
        print("[2 GiB UTF-16：超过 1 GiB 源文件仍可打开]")
        p = os.path.join(d, "big16.log")
        write_utf16(p, 2 * GIB)
        prompts = []
        ANSWER["__next__"] = IDYES
        a = App(exe, p)
        want = (2 * GIB - 2) // 2          # ASCII chars -> UTF-8 bytes
        ok = a.wait(want=want, prompts=prompts, to=420)
        record("2 GiB UTF-16 以纯文本模式打开", ok,
               "len=%r want=%d" % (sci(a.edit, SCI_GETLENGTH) if a.edit else None, want))
        if ok:
            record("2 GiB 源文件也强制 SCLEX_NULL", sci(a.edit, SCI_GETLEXER) == SCLEX_NULL,
                   "lexer=%r" % sci(a.edit, SCI_GETLEXER))
            print("        peak memory: %s MB" % peak_mb(a.pid))
        a.close()
        os.remove(p)
    finally:
        if not args.keep:
            shutil.rmtree(d, ignore_errors=True)

    nfail = sum(1 for _, ok in RESULTS if not ok)
    print("\nP3 纯文本模式 E2E: 通过 %d, 失败 %d" % (len(RESULTS) - nfail, nfail))
    return 0 if nfail == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
