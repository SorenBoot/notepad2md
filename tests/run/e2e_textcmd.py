#!/usr/bin/env python3
"""文本 / 编解码命令（TextCmd.c）— 端到端验收脚本

纯逻辑由 tests/run/test_texttools.c / test_codectools.c 覆盖。这里验接线：
  1. 用真实 exe 打开 UTF-8（带 BOM）文件
  2. 用 SCI_SETSEL 设选区（或不选 = 整篇），发 WM_COMMAND
  3. 对话框命令（过滤行 / 修复乱码 / 计算摘要）直接操作对话框控件：
     WM_SETTEXT / WM_GETTEXT / BM_SETCHECK / WM_COMMAND 都会跨进程封送，
     不需要给程序加测试专用开关
  4. IDM_FILE_SAVE 落盘，读文件字节断言

用法:  python tests/run/e2e_textcmd.py [--exe PATH]
"""

import argparse
import ctypes
import ctypes.wintypes as W
import hashlib
import os
import subprocess
import sys
import tempfile
import time

# 测例名里有 emoji 之类的字符，往 GBK 控制台直接 print 会抛 UnicodeEncodeError
# 把整轮测试打断。控制台/重定向文件都只用来给人看，碰见编不出来的字符
# 退成 \U0001f600 这类转义就好。
if hasattr(sys.stdout, "reconfigure"):
    try:
        sys.stdout.reconfigure(errors="backslashreplace")
    except (ValueError, OSError):
        pass

u = ctypes.WinDLL("user32", use_last_error=True)
u.SendMessageW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM]
u.SendMessageW.restype = ctypes.c_ssize_t
u.PostMessageW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM]
u.GetDlgItem.argtypes = [W.HWND, ctypes.c_int]
u.GetDlgItem.restype = W.HWND

WM_COMMAND, WM_CLOSE, WM_SETTEXT, WM_GETTEXT = 0x0111, 0x0010, 0x000C, 0x000D
BM_SETCHECK = 0x00F1
SCI_GETLENGTH, SCI_SETSEL = 2006, 2160

# src/resource.h
IDOK, IDCANCEL, IDNO = 1, 2, 7
IDM_FILE_SAVE = 40004
IDM_EDIT_UNDO = 40300
IDM_EDIT_URLENCODE = 40356
IDM_EDIT_URLDECODE = 40357
IDM_EDIT_UNESCAPECCHARS = 40359
IDM_EDIT_CASE_SNAKE = 41002
IDM_EDIT_CASE_CONSTANT = 41004
IDM_EDIT_TOHALFWIDTH = 41006
IDM_EDIT_TOTRADITIONAL = 41008
IDM_EDIT_CJKSPACING = 41014
IDM_EDIT_BASE64ENC_UTF8 = 41018
IDM_EDIT_BASE64DEC = 41021
IDM_EDIT_MOJIBAKE = 41036
IDM_EDIT_DIGEST = 41037
IDM_EDIT_FILTERLINES = 41038
IDC_TC_FILTERTEXT = 1100
IDC_TC_FILTERREGEX = 1101
IDC_TC_FILTERCASE = 1102
IDC_TC_FILTERKEEP = 1103
IDC_TC_FILTERREMOVE = 1104
IDC_TC_MOJIPREVIEW = 1107
IDC_TC_MD5 = 1109
IDC_TC_SHA1 = 1110
IDC_TC_SHA256 = 1111

BOM = b"\xef\xbb\xbf"
RESULTS = []


def record(name, ok, detail=""):
    RESULTS.append((name, ok))
    print("  %s  %s%s" % ("PASS" if ok else "FAIL", name,
                          "" if ok else "\n        " + detail))


# ---------------------------------------------------------------- 窗口

def find_main(pid, to=30):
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
        time.sleep(0.2)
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


def find_dialog(pid, to=4.0, exclude=None):
    box = []

    @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    def cb(h, _):
        p = W.DWORD()
        u.GetWindowThreadProcessId(h, ctypes.byref(p))
        if p.value == pid and h != exclude:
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


def wait_gone(h, to=4.0):
    end = time.time() + to
    while time.time() < end and u.IsWindow(h):
        time.sleep(0.1)


def get_text(h):
    buf = ctypes.create_unicode_buffer(4096)
    u.SendMessageW(h, WM_GETTEXT, 4096, ctypes.cast(buf, ctypes.c_void_p).value)
    return buf.value


def set_text(h, s):
    buf = ctypes.create_unicode_buffer(s)
    u.SendMessageW(h, WM_SETTEXT, 0, ctypes.cast(buf, ctypes.c_void_p).value)


def dialog_text(h):
    out = []

    @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    def cb(c, _):
        t = get_text(c)
        if t.strip():
            out.append(t)
        return True

    u.EnumChildWindows(h, cb, 0)
    return " | ".join(out)


def cmd(hw, n, wait=0.6):
    u.PostMessageW(hw, WM_COMMAND, n, 0)
    time.sleep(wait)


# ---------------------------------------------------------------- 会话

class Doc:
    """打开一个临时文件；with 结束时不保存直接关窗。"""

    def __init__(self, workdir, name, content):
        self.path = os.path.join(workdir, name)
        with open(self.path, "wb") as f:
            f.write(BOM + content.encode("utf-8"))
        self.size = len(BOM) + len(content.encode("utf-8"))

    def __enter__(self):
        self.proc = subprocess.Popen([EXE, self.path])
        self.hw = find_main(self.proc.pid)
        if not self.hw:
            self.proc.kill()
            raise RuntimeError("窗口没起来")
        self.edit = None
        for _ in range(60):
            time.sleep(0.25)
            self.edit = find_edit(self.hw)
            if self.edit and u.SendMessageW(self.edit, SCI_GETLENGTH, 0, 0) >= self.size - 3:
                break
        time.sleep(0.4)
        return self

    def __exit__(self, *a):
        try:
            u.PostMessageW(self.hw, WM_CLOSE, 0, 0)
            for _ in range(3):
                try:
                    self.proc.wait(timeout=2.5)
                    break
                except subprocess.TimeoutExpired:
                    d = find_dialog(self.proc.pid, 1.0)
                    if d:          # 「是否保存」：选「否」
                        u.PostMessageW(d, WM_COMMAND, IDNO, 0)
            else:
                self.proc.kill()
        except Exception:
            self.proc.kill()
        return False

    @property
    def pid(self):
        return self.proc.pid

    def select_all(self):
        n = u.SendMessageW(self.edit, SCI_GETLENGTH, 0, 0)
        u.SendMessageW(self.edit, SCI_SETSEL, 0, n)
        time.sleep(0.2)

    def no_selection(self):
        u.SendMessageW(self.edit, SCI_SETSEL, 0, 0)
        time.sleep(0.2)

    def run(self, n):
        cmd(self.hw, n)

    def saved(self):
        cmd(self.hw, IDM_FILE_SAVE, wait=1.0)
        with open(self.path, "rb") as f:
            b = f.read()
        if b.startswith(BOM):
            b = b[3:]
        return b.decode("utf-8", "replace")


def check(name, got, want):
    record(name, got == want, "got : %r\n        want: %r" % (got, want))


# ---------------------------------------------------------------- 用例

def simple(workdir, name, content, cmds, want, select=True):
    with Doc(workdir, "t.txt", content) as d:
        for c in cmds:
            if select:
                d.select_all()
            else:
                d.no_selection()
            d.run(c)
        check(name, d.saved(), want)


def run_all(workdir):
    print("[URL]")
    with Doc(workdir, "url.txt", "中文 a&b") as d:
        d.select_all()
        d.run(IDM_EDIT_URLENCODE)
        check("URL 编码 中文 a&b", d.saved(), "%E4%B8%AD%E6%96%87%20a%26b")
        d.select_all()
        d.run(IDM_EDIT_URLDECODE)
        check("URL 解码还原", d.saved(), "中文 a&b")

    print("[Base64]")
    with Doc(workdir, "b64.txt", "hello 中文") as d:
        d.select_all()
        d.run(IDM_EDIT_BASE64ENC_UTF8)
        check("Base64 编码 (UTF-8)", d.saved(), "aGVsbG8g5Lit5paH")
        d.select_all()
        d.run(IDM_EDIT_BASE64DEC)
        check("Base64 解码还原", d.saved(), "hello 中文")

    print("[文本]")
    simple(workdir, "snake_case", "fooBarBaz getHTTPResponse", [IDM_EDIT_CASE_SNAKE],
           "foo_bar_baz get_http_response")
    simple(workdir, "中英文加空格（无选区 = 整篇）", "中文abc中文\n第二行2行\n",
           [IDM_EDIT_CJKSPACING], "中文 abc 中文\n第二行 2 行\n", select=False)
    simple(workdir, "全角转半角", "ＡＢＣ１２３！", [IDM_EDIT_TOHALFWIDTH], "ABC123!")
    simple(workdir, "简体转繁体", "简体中文", [IDM_EDIT_TOTRADITIONAL], "簡體中文")
    simple(workdir, "C 反转义 \\x41\\u4E2D", "\\x41\\u4E2D", [IDM_EDIT_UNESCAPECCHARS], "A中")

    # 只改选区：前后文本不动，新文本保持选中（再执行一次可以接着转）
    with Doc(workdir, "sel.txt", "x fooBar y") as d:
        u.SendMessageW(d.edit, SCI_SETSEL, 2, 8)
        time.sleep(0.2)
        d.run(IDM_EDIT_CASE_SNAKE)
        check("只改选区，前后文本不动", d.saved(), "x foo_bar y")
        d.run(IDM_EDIT_CASE_CONSTANT)   # 不重设选区：结果应仍被选中
        check("结果保持选中（可连续转换）", d.saved(), "x FOO_BAR y")

    print("[撤销]")
    raw = "中文abc\n"
    with Doc(workdir, "undo.txt", raw) as d:
        d.no_selection()
        d.run(IDM_EDIT_CJKSPACING)
        changed = d.saved()
        d.run(IDM_EDIT_UNDO)
        check("整篇替换后撤销一步恢复原文", (changed != raw, d.saved()), (True, raw))
    with Doc(workdir, "undo2.txt", "中文 a&b") as d:
        d.select_all()
        d.run(IDM_EDIT_URLENCODE)
        d.run(IDM_EDIT_UNDO)
        check("选区替换后撤销一步恢复原文", d.saved(), "中文 a&b")

    print("[过滤行]")
    lines = "apple\nbanana\napricot\ncherry\n"

    def filter_doc(pattern, remove, regex, matchcase=False, select=None):
        with Doc(workdir, "f.txt", lines) as d:
            if select:
                u.SendMessageW(d.edit, SCI_SETSEL, select[0], select[1])
                time.sleep(0.2)
            else:
                d.no_selection()
            u.PostMessageW(d.hw, WM_COMMAND, IDM_EDIT_FILTERLINES, 0)
            dlg = find_dialog(d.pid)
            if not dlg:
                return None, "没弹出过滤对话框"
            set_text(u.GetDlgItem(dlg, IDC_TC_FILTERTEXT), pattern)
            u.SendMessageW(u.GetDlgItem(dlg, IDC_TC_FILTERREGEX), BM_SETCHECK, int(regex), 0)
            u.SendMessageW(u.GetDlgItem(dlg, IDC_TC_FILTERCASE), BM_SETCHECK, int(matchcase), 0)
            u.SendMessageW(u.GetDlgItem(dlg, IDC_TC_FILTERKEEP), BM_SETCHECK, int(not remove), 0)
            u.SendMessageW(u.GetDlgItem(dlg, IDC_TC_FILTERREMOVE), BM_SETCHECK, int(remove), 0)
            u.PostMessageW(dlg, WM_COMMAND, IDOK, 0)
            wait_gone(dlg)
            info = find_dialog(d.pid, 3.0, exclude=dlg)
            msg = dialog_text(info) if info else ""
            if info:
                u.PostMessageW(info, WM_COMMAND, IDOK, 0)
                wait_gone(info)
            got = d.saved()
            d.run(IDM_EDIT_UNDO)
            undone = d.saved()
            return (got, msg, undone), None

    r, err = filter_doc("ap", remove=False, regex=False)
    if err:
        record("过滤行 保留", False, err)
    else:
        check("过滤行 保留含 ap 的行", r[0], "apple\napricot\n")
        record("过滤行 提示删除 2 行", "2" in r[1], "提示是 %r" % r[1])
        check("过滤行 撤销一步恢复", r[2], lines)

    r, err = filter_doc("^b", remove=True, regex=True)
    if err:
        record("过滤行 删除(正则)", False, err)
    else:
        check("过滤行 删除匹配 ^b 的行（正则）", r[0], "apple\napricot\ncherry\n")

    r, err = filter_doc("A", remove=True, regex=False, matchcase=True)
    if not err:
        check("过滤行 区分大小写（无匹配，不改）", r[0], lines)

    # 选区只覆盖第 2~3 行（banana / apricot）：只在这两行里过滤
    r, err = filter_doc("ap", remove=True, regex=False, select=(8, 15))
    if not err:
        check("过滤行 只作用于选区覆盖的行", r[0], "apple\nbanana\ncherry\n")

    print("[修复乱码]")
    moji = "编码测试".encode("utf-8").decode("gbk")    # UTF-8 字节被当成 GBK 读
    with Doc(workdir, "moji.txt", moji + "\n") as d:
        d.no_selection()
        u.PostMessageW(d.hw, WM_COMMAND, IDM_EDIT_MOJIBAKE, 0)
        dlg = find_dialog(d.pid)
        if not dlg:
            record("修复乱码 对话框", False, "没弹出")
        else:
            time.sleep(0.3)
            prev = get_text(u.GetDlgItem(dlg, IDC_TC_MOJIPREVIEW))
            record("修复乱码 自动猜出 GBK→UTF-8 并预览", prev.startswith("编码测试"),
                   "预览是 %r" % prev)
            u.PostMessageW(dlg, WM_COMMAND, IDOK, 0)
            wait_gone(dlg)
            check("修复乱码 确定后写回整篇", d.saved(), "编码测试\n")

    with Doc(workdir, "moji2.txt", moji) as d:
        d.no_selection()
        u.PostMessageW(d.hw, WM_COMMAND, IDM_EDIT_MOJIBAKE, 0)
        dlg = find_dialog(d.pid)
        if dlg:
            u.PostMessageW(dlg, WM_COMMAND, IDCANCEL, 0)
            wait_gone(dlg)
        check("修复乱码 取消不改文档", d.saved(), moji)

    print("[摘要]")
    with Doc(workdir, "dig.txt", "abc中") as d:
        d.no_selection()
        u.PostMessageW(d.hw, WM_COMMAND, IDM_EDIT_DIGEST, 0)
        dlg = find_dialog(d.pid)
        if not dlg:
            record("摘要 对话框", False, "没弹出")
        else:
            time.sleep(0.3)
            data = "abc中".encode("utf-8")      # 文档按 UTF-8 保存
            got = (get_text(u.GetDlgItem(dlg, IDC_TC_MD5)),
                   get_text(u.GetDlgItem(dlg, IDC_TC_SHA1)),
                   get_text(u.GetDlgItem(dlg, IDC_TC_SHA256)))
            want = (hashlib.md5(data).hexdigest(), hashlib.sha1(data).hexdigest(),
                    hashlib.sha256(data).hexdigest())
            check("摘要 MD5/SHA1/SHA256（整篇，按保存字节）", got, want)
            u.PostMessageW(dlg, WM_COMMAND, IDCANCEL, 0)
            wait_gone(dlg)
            record("摘要 关闭按钮", not u.IsWindow(dlg))


def main():
    global EXE
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", default="bin_new/notepad2md.exe")
    args = ap.parse_args()
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    EXE = args.exe if os.path.isabs(args.exe) else os.path.join(root, args.exe)
    if not os.path.exists(EXE):
        print("找不到 exe: " + EXE)
        return 2

    print("文本 / 编解码命令 E2E（%s）" % os.path.basename(EXE))
    workdir = tempfile.mkdtemp(prefix="n2tc_")
    run_all(workdir)

    nfail = sum(1 for _, ok in RESULTS if not ok)
    print("\n文本命令 E2E: 通过 %d, 失败 %d（工作目录 %s）"
          % (len(RESULTS) - nfail, nfail, workdir))
    return 0 if nfail == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
