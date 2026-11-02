#!/usr/bin/env python3
"""加载安全 E2E：超大文件拒绝、编码尾部不完整拒绝、正常加载、空文档保存保护。

用法: python tests/run/e2e_load_safety.py [--exe PATH]

要点：
  · 超大文件用稀疏文件（truncate）构造，绝不真正读入；
  · 每次启动都用临时目录里的 exe 副本 + 同目录 ini，避免写仓库或用户配置；
  · 所有等待都有超时；退出时先 WM_CLOSE，对保存提示答「否」，10 秒后强杀。
"""
import argparse
import ctypes
import ctypes.wintypes as W
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile
import time

u = ctypes.WinDLL("user32", use_last_error=True)
k = ctypes.WinDLL("kernel32", use_last_error=True)

u.SendMessageW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM]
u.SendMessageW.restype = ctypes.c_ssize_t
u.PostMessageW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM]
u.GetDlgItem.argtypes = [W.HWND, ctypes.c_int]
u.GetDlgItem.restype = W.HWND
u.SendMessageTimeoutW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM,
                                  W.UINT, W.UINT, ctypes.POINTER(ctypes.c_size_t)]
u.SendMessageTimeoutW.restype = ctypes.c_size_t

WM_COMMAND, WM_CLOSE = 0x0111, 0x0010
WM_CLEAR = 0x0303
SCI_GETLENGTH = 2006
SCI_SETSEL = 2160
SCI_GETFIRSTVISIBLELINE = 2152
IDM_FILE_SAVE = 40004
IDCANCEL, IDYES, IDNO = 2, 6, 7
SMTO_ABORTIFHUNG = 2
IDC_FILENAME = 0xFB05

BIG_SIZES = (4831838208, 2362232012, 1181116006)   # 4.5 / 2.2 / 1.1 GiB
HASH_CHUNK = 64 * 1024

RESULT = []


def record(name, ok, detail=""):
    RESULT.append((name, ok))
    print("  %s %s%s" % ("PASS" if ok else "FAIL", name,
                         "" if ok else "  <- " + str(detail)[:200]))


# ---------------------------------------------------------------- Win32 辅助

def wait_idle(hw, timeout=3.0):
    """等窗口线程把已投递的消息处理完（同 test_log_bigfile 的用法）。"""
    res = ctypes.c_size_t(0)
    return bool(u.SendMessageTimeoutW(hw, 0, 0, 0, SMTO_ABORTIFHUNG,
                                      int(timeout * 1000), ctypes.byref(res)))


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


def find_dialog(pid, to=4.0, exclude=()):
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


def find_save_dialog(pid, main, to=10.0):
    """另存为对话框：优先 #32770，个别系统上按标题兜底。"""
    end = time.time() + to
    while time.time() < end:
        d = find_dialog(pid, 0.1)
        if d:
            return d

        box = []

        @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
        def cb(h, _):
            if h == main:
                return True
            p = W.DWORD()
            u.GetWindowThreadProcessId(h, ctypes.byref(p))
            if p.value == pid and u.IsWindowVisible(h):
                t = window_text(h)
                tl = t.lower()
                if "另存为" in t or "save as" in tl:
                    box.append(h)
                    return False
            return True

        u.EnumWindows(cb, 0)
        if box:
            return box[0]
        time.sleep(0.1)
    return None


def window_text(h):
    n = u.GetWindowTextLengthW(h)
    if n <= 0:
        return ""
    b = ctypes.create_unicode_buffer(n + 1)
    u.GetWindowTextW(h, b, n + 1)
    return b.value


def dialog_text(h):
    out = []

    @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    def cb(c, _):
        t = window_text(c)
        if t.strip():
            out.append(t)
        return True

    u.EnumChildWindows(h, cb, 0)
    return " | ".join(out)


def wait_gone(h, to=6.0):
    end = time.time() + to
    while time.time() < end and u.IsWindow(h):
        time.sleep(0.1)


# ---------------------------------------------------------------- 文件 / 进程

def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def head_tail_sha(path, n=HASH_CHUNK):
    """只读首尾各 64 KB，避免为 4.5 GB 的稀疏文件算全量哈希。"""
    h = hashlib.sha256()
    with open(path, "rb") as f:
        h.update(f.read(n))
        size = os.fstat(f.fileno()).st_size
        if size > n:
            f.seek(size - n)
            h.update(f.read(n))
    return h.hexdigest()


INI_TEXT = (
    "[Settings]\r\n"
    "SaveSettings=0\r\n"
    "SaveRecentFiles=0\r\n"
    "MatchBraces=1\r\n"
    "ShowWordCount=0\r\n"
    "ShowInvisibleChars=0\r\n"
    "ShowOutline=0\r\n"
    "[Settings2]\r\n"
    "FileLoadWarningMB=0\r\n"
    "SingleFileInstance=0\r\n"
    "ReuseWindow=0\r\n"
)


def setup_context(root_exe, workdir):
    appdir = os.path.join(workdir, "app")
    os.makedirs(appdir)
    exe = os.path.join(appdir, "notepad2md.exe")
    shutil.copy2(root_exe, exe)
    # Notepad2 按 exe 同名 ini 读取；UTF-16 与它自己写出的格式一致。
    with open(os.path.join(appdir, "notepad2md.ini"), "w", encoding="utf-16") as f:
        f.write(INI_TEXT)
    return {"exe": exe, "appdir": appdir, "procs": []}


def launch(ctx, path):
    pr = subprocess.Popen([ctx["exe"], path], cwd=ctx["appdir"])
    ctx["procs"].append(pr)
    return pr


def close_app(pr, hw, pid):
    try:
        if hw and u.IsWindow(hw):
            u.PostMessageW(hw, WM_CLOSE, 0, 0)
        end = time.time() + 10
        while time.time() < end:
            if pr.poll() is not None:
                return
            d = find_dialog(pid, 0.3)
            if d:                       # 「是否保存」之类：一律不保存
                u.PostMessageW(d, WM_COMMAND, IDNO, 0)
                time.sleep(0.3)
            time.sleep(0.1)
        pr.kill()
        pr.wait(5)
    except Exception:
        try:
            pr.kill()
        except Exception:
            pass


# ---------------------------------------------------------------- 用例

def refuse_case(ctx, label, path, whole_hash=False):
    """超大文件 / 尾部不完整：必须拒绝、留空文档、Ctrl+S 走另存为、源文件不变。"""
    size0 = os.path.getsize(path)
    hash0 = sha256_file(path) if whole_hash else head_tail_sha(path)
    pr = launch(ctx, path)
    hw = None
    try:
        hw = find_main(pr.pid, 60)
        dlg = find_dialog(pr.pid, 30)
        msg = dialog_text(dlg) if dlg else ""
        if whole_hash:
            ok = (dlg is not None and pr.poll() is None and "1" in msg
                  and ("字节" in msg or "byte" in msg.lower()))
            record(label + "：提示末尾 1 字节不完整", ok,
                   "dialog=%r text=%r" % (dlg, msg))
        else:
            ok = dlg is not None and pr.poll() is None and ("MB" in msg or "GB" in msg)
            record(label + "：弹出大文件提示", ok,
                   "dialog=%r alive=%r text=%r" % (dlg, pr.poll() is None, msg))

        if not hw:
            record(label + "：主窗口存在", False, "未找到主窗口")
            return

        if dlg:
            u.PostMessageW(dlg, WM_CLOSE, 0, 0)
            wait_gone(dlg)
        time.sleep(0.4)
        wait_idle(hw, 3.0)

        e = find_edit(hw)
        n = int(u.SendMessageW(e, SCI_GETLENGTH, 0, 0)) if e else -1
        record(label + "：编辑器为空", e is not None and n == 0, "length=%r" % n)

        title = window_text(hw)
        fnbox = u.GetDlgItem(hw, IDC_FILENAME)
        fname = window_text(fnbox) if fnbox else ""
        untitled = "无标题" in title or "untitled" in title.lower()
        record(label + "：窗口回到无标题", untitled and fname == "",
               "title=%r filename=%r" % (title, fname))

        u.PostMessageW(hw, WM_COMMAND, IDM_FILE_SAVE, 0)
        d2 = find_save_dialog(pr.pid, hw, 10)
        record(label + "：Ctrl+S 打开另存为", d2 is not None, "没出现保存对话框")
        if d2:
            u.PostMessageW(d2, WM_CLOSE, 0, 0)
            wait_gone(d2)
        time.sleep(0.4)

        size1 = os.path.getsize(path)
        hash1 = sha256_file(path) if whole_hash else head_tail_sha(path)
        record(label + "：源文件字节不变",
               size0 == size1 and hash0 == hash1,
               "size %d -> %d, hash %s -> %s" % (size0, size1, hash0[:12], hash1[:12]))
    finally:
        close_app(pr, hw, pr.pid)


def normal_case(ctx, label, data, path, expected):
    with open(path, "wb") as f:
        f.write(data)
    pr = launch(ctx, path)
    hw = None
    try:
        hw = find_main(pr.pid, 60)
        if not hw:
            record(label, False, "主窗口未起来")
            return
        e = None
        got = -1
        end = time.time() + 25
        while time.time() < end:
            e = find_edit(hw)
            if e:
                got = int(u.SendMessageW(e, SCI_GETLENGTH, 0, 0))
                if got == expected:
                    break
            time.sleep(0.2)
        detail = "got=%d want=%d" % (got, expected)
        if got != expected:
            d = find_dialog(pr.pid, 0.5)
            if d:
                detail += " dialog=" + dialog_text(d)
                u.PostMessageW(d, WM_CLOSE, 0, 0)
                wait_gone(d)
        record(label, got == expected, detail)
    finally:
        close_app(pr, hw, pr.pid)


def save_guard_case(ctx, workdir):
    """空文档 + 磁盘非空：Ctrl+S 必须确认；答「否」后文件不变。"""
    path = os.path.join(workdir, "guard.txt")
    body = ("The quick brown fox jumps over the lazy dog. 0123456789\n" * 3).encode()
    with open(path, "wb") as f:
        f.write(body)
    size0 = len(body)
    hash0 = sha256_file(path)

    pr = launch(ctx, path)
    hw = None
    try:
        hw = find_main(pr.pid, 60)
        if not hw:
            record("保存保护：主窗口存在", False, "未找到主窗口")
            return
        e = None
        got = -1
        end = time.time() + 25
        while time.time() < end:
            e = find_edit(hw)
            if e:
                got = int(u.SendMessageW(e, SCI_GETLENGTH, 0, 0))
                if got == size0:
                    break
            time.sleep(0.2)
        if not e or got != size0:
            record("保存保护：文件先正常打开", False, "length=%r want=%d" % (got, size0))
            return

        u.SendMessageW(e, SCI_SETSEL, 0, -1)
        time.sleep(0.2)
        u.SendMessageW(e, WM_CLEAR, 0, 0)
        time.sleep(0.3)
        n = int(u.SendMessageW(e, SCI_GETLENGTH, 0, 0))
        record("保存保护：清空后文档为空", n == 0, "length=%d" % n)

        u.PostMessageW(hw, WM_COMMAND, IDM_FILE_SAVE, 0)
        dlg = find_dialog(pr.pid, 10)
        msg = dialog_text(dlg) if dlg else ""
        hit = "清空" in msg or "erase" in msg.lower()
        record("保存保护：Ctrl+S 提示会清空磁盘文件", dlg is not None and hit,
               "dialog=%r text=%r" % (dlg, msg))
        if dlg:
            u.PostMessageW(dlg, WM_COMMAND, IDNO, 0)
            wait_gone(dlg)
        time.sleep(0.8)

        size1 = os.path.getsize(path)
        hash1 = sha256_file(path)
        record("保存保护：答否后文件不变", size0 == size1 and hash0 == hash1,
               "size %d -> %d" % (size0, size1))
    finally:
        close_app(pr, hw, pr.pid)


def run_all(ctx, workdir):
    print("[超大文件：> 1 GiB 必须拒绝]")
    for size in BIG_SIZES:
        label = "超大文件 %d 字节" % size
        path = os.path.join(workdir, "big_%d.bin" % size)
        try:
            with open(path, "wb") as f:
                f.truncate(size)      # 只设文件长度，不写入内容
        except OSError as e:
            record(label + "：构造测试文件", False, repr(e))
            continue
        refuse_case(ctx, label, path, whole_hash=False)
        try:
            os.remove(path)
        except OSError:
            pass

    print("[不完整尾部：UTF-16 / UTF-32 必须拒绝]")
    p16 = os.path.join(workdir, "odd16.txt")
    # 2(BOM) + 10 + 1 = 13 字节；负载 11 字节，末尾 1 字节不完整。
    with open(p16, "wb") as f:
        f.write(b"\xff\xfe" + "abcde".encode("utf-16-le") + b"Z")
    refuse_case(ctx, "UTF-16 尾部不完整", p16, whole_hash=True)

    p32 = os.path.join(workdir, "odd32.txt")
    # 4(BOM) + 12 + 1 = 17 字节；负载 13 字节，末尾 1 字节不完整。
    with open(p32, "wb") as f:
        f.write(b"\xff\xfe\x00\x00" + "abc".encode("utf-32-le") + b"A")
    refuse_case(ctx, "UTF-32 尾部不完整", p32, whole_hash=True)

    print("[正常加载]")
    u8 = "# 加载安全\n这是一段 UTF-8 文本，用于验证正常打开。\n".encode("utf-8")
    normal_case(ctx, "UTF-8 正常加载（长度 = 文件字节数）",
                u8, os.path.join(workdir, "ok_utf8.txt"), len(u8))

    gbk_text = ("这是一段简体中文测试文本，用来验证加载路径是否正确。\n"
                "第二行内容同样使用简体中文，确保编码识别落在 GBK。\n"
                "第三行：正常打开后编辑器字节数应与文件大小一致。\n")
    gbk = gbk_text.encode("gbk")
    if k.GetACP() != 936:
        print("  注意：系统 ACP=%d，非 936；GBK 用例仍按字节长度断言" % k.GetACP())
    normal_case(ctx, "GBK 正常加载（长度 = 文件字节数）",
                gbk, os.path.join(workdir, "ok_gbk.txt"), len(gbk))

    wtext = "第一行 UTF-16 文本\n第二行中文内容\n"
    wdata = b"\xff\xfe" + wtext.encode("utf-16-le")
    normal_case(ctx, "UTF-16LE 正常加载（长度 = 转成 UTF-8 后的字节数）",
                wdata, os.path.join(workdir, "ok_utf16.txt"),
                len(wtext.encode("utf-8")))

    print("[空文档保存保护]")
    save_guard_case(ctx, workdir)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", default="bin_new/notepad2md.exe")
    args = ap.parse_args()
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    exe = args.exe if os.path.isabs(args.exe) else os.path.join(root, args.exe)
    if not os.path.exists(exe):
        print("找不到 exe: " + exe)
        return 2

    workdir = tempfile.mkdtemp(prefix="n2loadsafe_")
    ctx = None
    try:
        ctx = setup_context(exe, workdir)
        run_all(ctx, workdir)
    finally:
        if ctx:
            for pr in ctx["procs"]:
                try:
                    if pr.poll() is None:
                        pr.kill()
                        pr.wait(5)
                except Exception:
                    pass
        shutil.rmtree(workdir, ignore_errors=True)

    nfail = sum(1 for _, ok in RESULT if not ok)
    print("\n加载安全 E2E: 通过 %d, 失败 %d" % (len(RESULT) - nfail, nfail))
    return 0 if nfail == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
