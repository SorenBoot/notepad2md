#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""增量着色 E2E（真实 GUI）

旧行为：每次按键都从光标处重新着色到文件尾，百 MB 文档每敲一个字就卡住。
新行为：长度 >= Settings/LargeFileColouriseMB（默认 5MB）的文档，在打开、
        编辑、滚动时只着色可见窗口（外加半屏余量）；小于阈值仍全文着色。

用例：
  1MB  -> 打开后 endStyled == length（全文着色保留）
  100MB -> 打开后 endStyled < 10% length（打开不再全文 lex）
  100MB -> 顶部 / 50% / 99% 的可见行确实有彩色样式
  100MB -> 敲字平均延迟 < 50 ms，且敲完仍未全文着色
  LargeFileColouriseMB=0 -> 1MB 也走增量着色（ini 键生效）

用法:  python tests/run/e2e_colourise.py [--exe PATH]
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

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

u = ctypes.WinDLL("user32", use_last_error=True)

WM_NULL, WM_CLOSE, WM_COMMAND, WM_CHAR = 0x0000, 0x0010, 0x0111, 0x0102
SMTO_ABORTIFHUNG = 0x0002
IDYES, IDNO = 6, 7

SCI_GETLENGTH = 2006
SCI_GETSTYLEAT = 2010
SCI_GOTOPOS = 2025
SCI_GETENDSTYLED = 2028
SCI_GETFIRSTVISIBLELINE = 2152
SCI_POSITIONFROMLINE = 2167
SCI_LINEEND = 2314
SCI_LINESONSCREEN = 2370
SCI_COLOURISE = 4003

u.SendMessageTimeoutW.restype = ctypes.c_ssize_t
u.SendMessageTimeoutW.argtypes = [
    W.HWND, W.UINT, W.WPARAM, W.LPARAM,
    W.UINT, W.UINT, ctypes.POINTER(ctypes.c_size_t),
]

RESULTS = []


def record(name, ok, detail=""):
    RESULTS.append((name, ok))
    print("  %s %s%s" % ("PASS" if ok else "FAIL", name,
                         "" if ok else "  <- " + detail))


# ---------------------------------------------------------------------------
# Win32 / Scintilla 小工具
# ---------------------------------------------------------------------------

def sci(hw, msg, wp=0, lp=0, timeout=2000):
    """带超时的 SendMessage；UI 线程卡住时返回 None 而不是把测试挂死。"""
    res = ctypes.c_size_t(0)
    ok = u.SendMessageTimeoutW(hw, msg, wp, lp, SMTO_ABORTIFHUNG,
                               timeout, ctypes.byref(res))
    if not ok:
        return None
    return res.value


def ping(hw, timeout=3000):
    """空消息往返一次，确认窗口线程还能处理消息。"""
    return sci(hw, WM_NULL, timeout=timeout) is not None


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


def find_dialog(pid, to=3):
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
        time.sleep(0.15)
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
                out.append(b.value)
        return True

    u.EnumChildWindows(h, cb, 0)
    return " | ".join(out)


def dismiss_dialogs(pid, limit=4):
    """加载/操作期间若冒出对话框（断言、错误提示等），记下并关掉。"""
    seen = []
    for _ in range(limit):
        d = find_dialog(pid, 0.1)
        if not d:
            break
        txt = dialog_text(d)
        seen.append(txt)
        print("  WARN 出现对话框: %s" % ((txt[:120] or "(无文本)")))
        u.PostMessageW(d, WM_COMMAND, IDNO, 0)
        time.sleep(0.2)
        if u.IsWindow(d):
            u.PostMessageW(d, WM_CLOSE, 0, 0)
            time.sleep(0.2)
    return seen


# ---------------------------------------------------------------------------
# 隔离环境：exe + notepad2md.ini（UTF-16）
# ---------------------------------------------------------------------------

def write_ini(directory, large_mb):
    text = (
        "[Settings]\r\n"
        "SaveSettings=0\r\n"
        "SaveRecentFiles=0\r\n"
        "MatchBraces=1\r\n"
        "ShowWordCount=0\r\n"
        "ShowInvisibleChars=0\r\n"
        "ShowOutline=0\r\n"
        "LargeFileColouriseMB=%d\r\n"
        "[Settings2]\r\n"
        "FileLoadWarningMB=0\r\n"
        "SingleFileInstance=0\r\n"
        "ReuseWindow=0\r\n"
    ) % large_mb
    path = os.path.join(directory, "notepad2md.ini")
    with open(path, "w", encoding="utf-16", newline="") as f:
        f.write(text)
    return path


# ---------------------------------------------------------------------------
# 测试数据：按块写，不在内存里拼整份 100MB
# ---------------------------------------------------------------------------

LEVELS = ("INFO", "WARN", "ERROR", "DEBUG")


def make_log(path, mb):
    target = mb * 1024 * 1024
    block = bytearray()
    i = 0
    while len(block) < 256 * 1024:
        block += ("2024-01-01 10:00:%02d %s [worker-%d] handled request in %d ms\n"
                  % (i % 60, LEVELS[i % len(LEVELS)], i % 8, i % 900)).encode("ascii")
        i += 1
    written = 0
    with open(path, "wb") as f:
        while written < target:
            n = min(len(block), target - written)
            f.write(block[:n])
            written += n
    return written


# ---------------------------------------------------------------------------
# 进程生命周期
# ---------------------------------------------------------------------------

def launch(exe, path):
    pr = subprocess.Popen([exe, path])
    hw = find_main(pr.pid, 60)
    return pr, hw


def wait_loaded(pr, hw, size, timeout=120.0):
    """等 SCI_GETLENGTH == 文件大小，且窗口仍能应答 SMTO_ABORTIFHUNG。"""
    t0 = time.time()
    if hw is None:
        return None, 0.0, []
    e = find_edit(hw)
    dialogs = []
    while time.time() - t0 < timeout:
        if pr.poll() is not None:
            return None, time.time() - t0, dialogs
        dialogs.extend(dismiss_dialogs(pr.pid))
        if e is None:
            e = find_edit(hw)
        if e:
            n = sci(e, SCI_GETLENGTH, timeout=1500)
            if n == size and ping(e, 1500):
                return e, time.time() - t0, dialogs
        time.sleep(0.25)
    return None, time.time() - t0, dialogs


def close_app(pr, hw):
    if pr is None:
        return
    if pr.poll() is not None:
        return
    if hw:
        u.PostMessageW(hw, WM_CLOSE, 0, 0)
    end = time.time() + 10
    while time.time() < end:
        d = find_dialog(pr.pid, 0.15)
        if d:
            print("  关闭时对保存提示回答“否”: %s"
                  % (dialog_text(d)[:80] or "(无文本)"))
            u.PostMessageW(d, WM_COMMAND, IDNO, 0)
            time.sleep(0.25)
            continue
        if pr.poll() is not None:
            return
        time.sleep(0.2)
    if pr.poll() is None:
        print("  WARN 10 秒未退出，强制结束进程")
        pr.kill()
    try:
        pr.wait(3)
    except subprocess.TimeoutExpired:
        pr.kill()


def wait_endstyled(e, want, timeout=15.0):
    """轮询到 endStyled >= want（或超时），返回最后读到的值。"""
    if e is None:
        return None
    val = sci(e, SCI_GETENDSTYLED)
    if val is None:
        val = 0
    t0 = time.time()
    while val < want and time.time() - t0 < timeout:
        time.sleep(0.1)
        v = sci(e, SCI_GETENDSTYLED)
        if v is not None:
            val = v
    return val


# ---------------------------------------------------------------------------
# 断言辅助
# ---------------------------------------------------------------------------

def visible_line_styles(e, span=60):
    """取首可视行往下几行的位置，读出 span 个字节的样式。"""
    first = sci(e, SCI_GETFIRSTVISIBLELINE)
    lines = sci(e, SCI_LINESONSCREEN)
    if first is None or lines is None:
        return None, []
    skip = 3 if lines > 6 else max(1, lines // 2)
    pos = sci(e, SCI_POSITIONFROMLINE, first + skip)
    if pos is None or pos >= (1 << 31):
        return None, []
    styles = [sci(e, SCI_GETSTYLEAT, pos + k) for k in range(span)]
    return pos, styles


def check_visible_colour(e, label):
    pos, styles = visible_line_styles(e)
    ok = pos is not None and any(s for s in styles if s)
    if not ok:
        # 再给一次空闲往返，排除“刚好还没重绘”的偶发情况
        time.sleep(0.5)
        ping(e)
        pos, styles = visible_line_styles(e)
        ok = pos is not None and any(s for s in styles if s)
    nonzero = sum(1 for s in styles if s)
    record("%s 可见行有彩色样式（非 0 样式 %d/%d）" % (label, nonzero, len(styles)),
           ok, "pos=%s 样式=%r" % (pos, styles[:20]))


# ---------------------------------------------------------------------------
# 三组场景
# ---------------------------------------------------------------------------

def run_small_full_styling(exe, small, size):
    """用例 a：低于阈值 -> 打开后全文着色。"""
    pr = hw = None
    try:
        pr, hw = launch(exe, small)
        e, load_s, dialogs = wait_loaded(pr, hw, size)
        end = wait_endstyled(e, size, 15.0)
        record("1MB 文件打开后全文着色（endStyled=%s/%d, 加载 %.1fs）"
               % (end, size, load_s),
               e is not None and not dialogs and end == size,
               "endStyled=%s，弹窗 %r" % (end, dialogs))
    finally:
        close_app(pr, hw)


def run_big_incremental(exe, big, size):
    """用例 b~e：100MB 文件只着色可见窗口。"""
    pr = hw = None
    try:
        pr, hw = launch(exe, big)
        e, load_s, dialogs = wait_loaded(pr, hw, size)
        if e is None:
            why = "窗口未出现或文档未加载（加载 %.1fs），弹窗 %r" % (load_s, dialogs)
            record("100MB 打开后只着色可见窗口", False, why)
            record("100MB 顶部 可见行有彩色样式", False, why)
            record("100MB 跳转到 50% 后 可见行有彩色样式", False, why)
            record("100MB 跳转到 99% 后 可见行有彩色样式", False, why)
            record("100MB 输入延迟（< 50 ms/字）", False, why)
            record("100MB 输入后仍未全文着色", False, why)
            return

        # 给首帧一点时间，再读 endStyled —— 若有“打开即全文着色”的回归，这里能抓到
        time.sleep(0.5)
        ping(e)
        end = sci(e, SCI_GETENDSTYLED)
        if end is None:
            end = 0
        record("100MB 打开后只着色可见窗口（endStyled=%d, %.2f%%, 加载 %.1fs）"
               % (end, 100.0 * end / size, load_s),
               not dialogs and end < size // 10,
               "endStyled=%d >= 10%% (%d)，弹窗 %r" % (end, size // 10, dialogs))

        # 用例 c：顶部
        check_visible_colour(e, "100MB 顶部")

        # 用例 c：50% / 99%
        for frac, label in ((0.5, "100MB 跳转到 50% 后"),
                            (0.99, "100MB 跳转到 99% 后")):
            sci(e, SCI_GOTOPOS, int(size * frac))
            time.sleep(1.0)
            ping(e)
            check_visible_colour(e, label)

        # 用例 d：中部逐字输入，测每次按键 + 一次空闲往返的耗时
        sci(e, SCI_GOTOPOS, size // 2)
        time.sleep(1.0)
        ping(e)
        sci(e, SCI_LINEEND)
        time.sleep(0.2)

        durations = []
        for _ in range(20):
            t = time.perf_counter()
            sci(e, WM_CHAR, ord("x"), 1, timeout=5000)
            ping(e, timeout=5000)
            durations.append(time.perf_counter() - t)
        avg_ms = sum(durations) / len(durations) * 1000.0
        ok = avg_ms < 50.0
        if not ok and avg_ms < 80.0:
            print("  WARN 输入延迟偏高（%.1f ms/字），可能是虚拟机较慢；"
                  "判定阈值仍为 50 ms" % avg_ms)
        record("100MB 输入延迟（平均 %.1f ms/字，< 50）" % avg_ms, ok,
               "最慢 %.1f ms；各次=%r"
               % (max(durations) * 1000.0,
                  [round(d * 1000, 1) for d in durations]))

        # 用例 e：敲完仍不能是全文已着色
        end2 = sci(e, SCI_GETENDSTYLED)
        if end2 is None:
            end2 = 0
        record("100MB 输入后仍未全文着色（endStyled=%d/%d）" % (end2, size),
               end2 < size, "endStyled=%d == length" % end2)
    finally:
        close_app(pr, hw)


def run_zero_threshold(exe, ini_dir, small, size):
    """用例 f：LargeFileColouriseMB=0 -> 1MB 也走增量着色。"""
    write_ini(ini_dir, 0)   # 重启前改写，验证 ini 键确实生效
    pr = hw = None
    try:
        pr, hw = launch(exe, small)
        e, load_s, dialogs = wait_loaded(pr, hw, size)
        if e is not None:
            time.sleep(0.5)
            ping(e)
        end = sci(e, SCI_GETENDSTYLED) if e is not None else None
        if end is None:
            end = 0
        record("LargeFileColouriseMB=0 时 1MB 也走增量着色"
               "（endStyled=%d/%d, 加载 %.1fs）" % (end, size, load_s),
               e is not None and not dialogs and end < size,
               "endStyled=%d，弹窗 %r" % (end, dialogs))
    finally:
        close_app(pr, hw)


# ---------------------------------------------------------------------------

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", default="bin_new/notepad2md.exe")
    args = ap.parse_args()
    exe = args.exe if os.path.isabs(args.exe) else os.path.join(ROOT, args.exe)
    if not os.path.exists(exe):
        print("找不到 exe: " + exe)
        return 2

    work = tempfile.mkdtemp(prefix="n2col_")
    try:
        app_dir = os.path.join(work, "app")
        os.makedirs(app_dir)
        app_exe = os.path.join(app_dir, "notepad2md.exe")
        shutil.copy2(exe, app_exe)
        write_ini(app_dir, 5)

        data_dir = os.path.join(work, "data")
        os.makedirs(data_dir)
        small = os.path.join(data_dir, "small.log")
        big = os.path.join(data_dir, "big.log")

        print("[生成测试日志]")
        small_size = make_log(small, 1)
        big_size = make_log(big, 100)
        print("  1MB=%d 字节, 100MB=%d 字节" % (small_size, big_size))

        print("[基线：LargeFileColouriseMB=5]")
        run_small_full_styling(app_exe, small, small_size)
        run_big_incremental(app_exe, big, big_size)

        print("[阈值：LargeFileColouriseMB=0]")
        run_zero_threshold(app_exe, app_dir, small, small_size)
    finally:
        shutil.rmtree(work, ignore_errors=True)

    nfail = sum(1 for _, ok in RESULTS if not ok)
    print("\n着色 E2E: 通过 %d, 失败 %d" % (len(RESULTS) - nfail, nfail))
    return 0 if nfail == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
