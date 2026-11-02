#!/usr/bin/env python3
"""状态栏统计 / 字符信息 / 查找计数 / 不可见字符 / 混合换行 — 端到端验收

纯逻辑由 test_texttools.c / test_codectools.c / test_encoding.c 覆盖，这里验接线。
状态栏文字跨进程读取：SB_GETTEXTW 的缓冲区用 VirtualAllocEx 分配在目标进程里。

用法:  python tests/run/e2e_statusinfo.py [--exe PATH]
"""

import argparse
import ctypes
import ctypes.wintypes as W
import os
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import e2e_textcmd as T  # noqa: E402  复用窗口 / 会话辅助

u = T.u
k = ctypes.WinDLL("kernel32", use_last_error=True)
k.OpenProcess.restype = W.HANDLE
k.VirtualAllocEx.argtypes = [W.HANDLE, ctypes.c_void_p, ctypes.c_size_t, W.DWORD, W.DWORD]
k.VirtualAllocEx.restype = ctypes.c_void_p
k.VirtualFreeEx.argtypes = [W.HANDLE, ctypes.c_void_p, ctypes.c_size_t, W.DWORD]
k.ReadProcessMemory.argtypes = [W.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t,
                                ctypes.POINTER(ctypes.c_size_t)]
u.GetDlgItem.restype = W.HWND

SB_GETTEXTW = 0x040D
SCI_SETSEL, SCI_GOTOPOS, SCI_SETTEXT = 2160, 2025, 2181
SCI_INDICATORVALUEAT = 2507
SCI_GETSELECTIONSTART, SCI_GETSELECTIONEND = 2143, 2145
BM_SETCHECK, BM_CLICK = 0x00F1, 0x00F5

IDC_STATUSBAR = 0xFB00
STATUS_EOLMODE, STATUS_TEXTCOUNT, STATUS_CHARINFO = 3, 6, 7
IDM_EDIT_FIND = 40364
IDC_FINDTEXT = 100
IDC_FINDCOUNT, IDC_FINDMARKALL, IDC_FINDCOUNTTEXT = 1200, 1201, 1202
IDM_EDIT_REMOVEINVISIBLE, IDM_EDIT_NEXTINVALIDUTF8 = 41039, 41040
IDM_EDIT_NBSPTOSPACE = 41041
SI_FIND_INDICATOR, SI_INVISIBLE_INDICATOR = 8, 9

record, check = T.record, T.check


class Remote:
    def __init__(self, pid):
        self.h = k.OpenProcess(0x0008 | 0x0010 | 0x0020 | 0x0400, False, pid)
        self.mem = k.VirtualAllocEx(self.h, None, 8192, 0x3000, 0x04)

    def read_w(self, n=4096):
        buf = ctypes.create_unicode_buffer(n)
        got = ctypes.c_size_t()
        k.ReadProcessMemory(self.h, self.mem, buf, n * 2, ctypes.byref(got))
        return buf.value

    def close(self):
        k.VirtualFreeEx(self.h, self.mem, 0, 0x8000)
        k.CloseHandle(self.h)


def status(d, part):
    sb = u.GetDlgItem(d.hw, IDC_STATUSBAR)
    r = Remote(d.pid)
    try:
        u.SendMessageW(sb, SB_GETTEXTW, part, r.mem)
        return r.read_w()
    finally:
        r.close()


def settle(t=0.6):
    time.sleep(t)


def run_all(workdir):
    print("[字数 / 选区数字]")
    with T.Doc(workdir, "wc.txt", "中文 hello world") as d:
        d.no_selection()
        settle()
        s = status(d, STATUS_TEXTCOUNT)
        record("整篇字数 中文 hello world = 4", s.startswith("4 "), "状态栏 %r" % s)
    with T.Doc(workdir, "num.txt", "1 2 3.5") as d:
        d.select_all()
        settle()
        s = status(d, STATUS_TEXTCOUNT)
        record("选区数字求和 6.5 / 个数 3", "6.5" in s and "3" in s, "状态栏 %r" % s)

    print("[光标字符信息]")
    with T.Doc(workdir, "ch.txt", "中😀") as d:
        u.SendMessageW(d.edit, SCI_GOTOPOS, 0, 0)
        settle(0.3)
        s1 = status(d, STATUS_CHARINFO)
        u.SendMessageW(d.edit, SCI_GOTOPOS, 3, 0)
        settle(0.3)
        s2 = status(d, STATUS_CHARINFO)
        record("中 → U+4E2D", "U+4E2D" in s1, "状态栏 %r" % s1)
        record("😀 → U+1F600", "U+1F600" in s2, "状态栏 %r" % s2)

    print("[查找计数 / 高亮全部]")
    with T.Doc(workdir, "find.txt", "foo bar foo baz foo") as d:
        u.SendMessageW(d.edit, SCI_SETSEL, 0, 0)
        u.PostMessageW(d.hw, T.WM_COMMAND, IDM_EDIT_FIND, 0)
        dlg = T.find_dialog(d.pid)
        if not dlg:
            record("查找对话框", False, "没弹出")
        else:
            combo = u.GetDlgItem(dlg, IDC_FINDTEXT)
            T.set_text(combo, "foo")
            u.SendMessageW(u.GetDlgItem(dlg, IDC_FINDMARKALL), BM_SETCHECK, 1, 0)
            u.PostMessageW(dlg, T.WM_COMMAND, IDC_FINDMARKALL, 0)
            settle(0.4)
            u.PostMessageW(dlg, T.WM_COMMAND, IDC_FINDCOUNT, 0)
            settle(0.4)
            txt = T.get_text(u.GetDlgItem(dlg, IDC_FINDCOUNTTEXT))
            record("计数 3 处", "3" in txt, "显示 %r" % txt)
            marks = [u.SendMessageW(d.edit, SCI_INDICATORVALUEAT, SI_FIND_INDICATOR, p)
                     for p in (0, 8, 16, 5)]
            check("高亮全部：3 处有标记，非匹配处无", marks, [1, 1, 1, 0])
            u.PostMessageW(dlg, T.WM_COMMAND, T.IDOK, 0)    # 查找下一个
            settle(0.4)
            txt = T.get_text(u.GetDlgItem(dlg, IDC_FINDCOUNTTEXT))
            record("查找下一个后显示 第 k / 3 处", "/" in txt and "3" in txt, "显示 %r" % txt)
            u.PostMessageW(dlg, T.WM_COMMAND, T.IDCANCEL, 0)
            T.wait_gone(dlg)
            settle(0.3)
            check("关闭对话框清除高亮",
                  u.SendMessageW(d.edit, SCI_INDICATORVALUEAT, SI_FIND_INDICATOR, 0), 0)

    print("[不可见字符]")
    with T.Doc(workdir, "zw.txt", "a\u200bb\u00a0c") as d:
        settle()
        check("U+200B 有标记", u.SendMessageW(d.edit, SCI_INDICATORVALUEAT,
                                               SI_INVISIBLE_INDICATOR, 1), 1)
        d.no_selection()
        T.cmd(d.hw, IDM_EDIT_REMOVEINVISIBLE)
        info = T.find_dialog(d.pid, 2.0)
        if info:
            u.PostMessageW(info, T.WM_COMMAND, T.IDOK, 0)
            T.wait_gone(info)
        check("清除不可见字符", d.saved(), "ab\u00a0c")
        T.cmd(d.hw, IDM_EDIT_NBSPTOSPACE)
        info = T.find_dialog(d.pid, 2.0)
        if info:
            u.PostMessageW(info, T.WM_COMMAND, T.IDOK, 0)
            T.wait_gone(info)
        check("NBSP 转普通空格", d.saved(), "ab c")

    print("[无效 UTF-8 字节]")
    path = os.path.join(workdir, "bad.txt")
    with open(path, "wb") as f:
        f.write(T.BOM + "中文".encode("utf-8") + b"\xff" + b"ok")
    d = T.Doc.__new__(T.Doc)
    d.path, d.size = path, 12
    with d:
        u.SendMessageW(d.edit, SCI_SETSEL, 0, 0)
        T.cmd(d.hw, IDM_EDIT_NEXTINVALIDUTF8)
        sel = (u.SendMessageW(d.edit, SCI_GETSELECTIONSTART, 0, 0),
               u.SendMessageW(d.edit, SCI_GETSELECTIONEND, 0, 0))
        check("选中无效字节 0xFF", sel, (6, 7))

    print("[混合换行]")
    path = os.path.join(workdir, "eol.txt")
    with open(path, "wb") as f:
        f.write(b"a\r\nb\r\nc\nd\r\n")
    d = T.Doc.__new__(T.Doc)
    d.path, d.size = path, 11
    with d:
        settle()
        s = status(d, STATUS_EOLMODE)
        record("混合换行在状态栏标出", "CR+LF" in s and s != "CR+LF", "状态栏 %r" % s)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", default="bin_new/notepad2md.exe")
    args = ap.parse_args()
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    T.EXE = args.exe if os.path.isabs(args.exe) else os.path.join(root, args.exe)
    if not os.path.exists(T.EXE):
        print("找不到 exe: " + T.EXE)
        return 2
    workdir = tempfile.mkdtemp(prefix="n2si_")
    run_all(workdir)
    nfail = sum(1 for _, ok in T.RESULTS if not ok)
    print("\n状态栏 E2E: 通过 %d, 失败 %d" % (len(T.RESULTS) - nfail, nfail))
    return 0 if nfail == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
