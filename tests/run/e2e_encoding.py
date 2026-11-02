#!/usr/bin/env python3
"""打开时编码识别（Enc_Detect 接入 EditLoadFile）— 端到端验收

用法:  python tests/run/e2e_encoding.py [--exe PATH]
"""

import argparse
import os
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import e2e_textcmd as T            # noqa: E402
import e2e_statusinfo as S         # noqa: E402

u = T.u
STATUS_CODEPAGE = 2
SCI_GETTEXT = 2182
IDYES, IDNO = 6, 7
IDM_ENCODING_SMARTDETECT = 40457
record, check = T.record, T.check


class Raw(T.Doc):
    """按原始字节写文件，不加 BOM。"""

    def __init__(self, workdir, name, data, minlen=1):
        self.path = os.path.join(workdir, name)
        with open(self.path, "wb") as f:
            f.write(data)
        self.size = minlen


def text(d):
    import ctypes
    n = u.SendMessageW(d.edit, 2006, 0, 0)
    r = S.Remote(d.pid)
    try:
        u.SendMessageW(d.edit, SCI_GETTEXT, n + 1, r.mem)
        buf = ctypes.create_string_buffer(n + 1)
        got = ctypes.c_size_t()
        S.k.ReadProcessMemory(r.h, r.mem, buf, n + 1, ctypes.byref(got))
        cp = u.SendMessageW(d.edit, 2137, 0, 0)       # SCI_GETCODEPAGE
        return buf.raw[:n].decode("utf-8" if cp == 65001 else "mbcs", "replace")
    finally:
        r.close()


def run_all(workdir):
    print("[GBK]")
    gbk = "这是一段简体中文测试文本，用来检验编码识别。\n".encode("gbk")
    with Raw(workdir, "gbk.txt", gbk) as d:
        check("GBK 文件按 GBK 解出", text(d), "这是一段简体中文测试文本，用来检验编码识别。\n")
        s = S.status(d, STATUS_CODEPAGE)
        record("状态栏不是 UTF-8", "UTF-8" not in s, "状态栏 %r" % s)

    big5 = "這是一段繁體中文測試文字，用來檢驗編碼識別的效果。\n"
    with Raw(workdir, "big5.txt", big5.encode("big5")) as d:
        check("Big5 文件按 Big5 解出", text(d), big5)
        s = S.status(d, STATUS_CODEPAGE)
        record("状态栏显示 Big5", "Big5" in s or "950" in s, "状态栏 %r" % s)

    print("[UTF-8 + 过时的 coding 标签]")
    body = "# -*- coding: gbk -*-\n中文内容\n".encode("utf-8")
    with Raw(workdir, "tag.txt", body) as d:
        check(".txt 忽略过时标签，按 UTF-8 解", text(d), "# -*- coding: gbk -*-\n中文内容\n")
    gbkpy = "# -*- coding: gbk -*-\nx = '中文'\n".encode("gbk")
    with Raw(workdir, "tag.py", gbkpy) as d:
        check(".py 遵守 coding 标签", text(d), "# -*- coding: gbk -*-\nx = '中文'\n")

    print("[UTF-32]")
    s32 = "A中😀\n"
    data = b"\xff\xfe\x00\x00" + s32.encode("utf-32-le")
    with Raw(workdir, "u32.txt", data) as d:
        check("UTF-32 LE BOM 读入", text(d), s32)
        st = S.status(d, STATUS_CODEPAGE)
        record("状态栏显示 UTF-32", "UTF-32" in st, "状态栏 %r" % st)
        T.cmd(d.hw, T.IDM_FILE_SAVE, wait=1.0)
        with open(d.path, "rb") as f:
            check("UTF-32 原样写回", f.read(), data)
    data = s32.encode("utf-32-be")
    with Raw(workdir, "u32be.txt", data) as d:
        check("无 BOM UTF-32 BE 读入", text(d), s32)

    print("[二进制]")
    blob = bytes(range(256)) * 4
    with open(os.path.join(workdir, "bin.dat"), "wb") as f:
        f.write(blob)
    p = subprocess.Popen([T.EXE, os.path.join(workdir, "bin.dat")])
    dlg = T.find_dialog(p.pid, 6.0)
    record("二进制文件弹出确认", dlg is not None, "没弹出")
    if dlg:
        msg = T.dialog_text(dlg)
        record("提示含文件名", "bin.dat" in msg, msg)
        u.PostMessageW(dlg, T.WM_COMMAND, IDNO, 0)
        T.wait_gone(dlg)
    time.sleep(0.5)
    hw = T.find_main(p.pid, 3)
    if hw:
        u.PostMessageW(hw, T.WM_CLOSE, 0, 0)
    try:
        p.wait(timeout=4)
    except subprocess.TimeoutExpired:
        p.kill()

    print("[F9 编码对话框：搜索 + 最近]")
    LVM_GETITEMCOUNT, LVM_GETNEXTITEM = 0x1004, 0x100C
    IDC_ENCODINGFILTER, IDC_ENCODINGLIST = 1115, 100
    IDM_ENCODING_SELECT = 40105
    with Raw(workdir, "pick.txt", b"abc\n") as d:
        u.PostMessageW(d.hw, T.WM_COMMAND, IDM_ENCODING_SELECT, 0)
        dlg = T.find_dialog(d.pid)
        if not dlg:
            record("F9 对话框", False, "没弹出")
        else:
            lv = u.GetDlgItem(dlg, IDC_ENCODINGLIST)
            total = u.SendMessageW(lv, LVM_GETITEMCOUNT, 0, 0)
            T.set_text(u.GetDlgItem(dlg, IDC_ENCODINGFILTER), "18030")
            time.sleep(0.3)
            n = u.SendMessageW(lv, LVM_GETITEMCOUNT, 0, 0)
            record("搜索 18030 只剩 1 项（共 %d）" % total, n == 1 and total > 50, "剩 %d" % n)
            sel = u.SendMessageW(lv, LVM_GETNEXTITEM, -1, 2)   # LVNI_SELECTED
            record("过滤后自动选中第一项", sel == 0, "sel=%d" % sel)
            T.set_text(u.GetDlgItem(dlg, IDC_ENCODINGFILTER), "936")
            time.sleep(0.3)
            n = u.SendMessageW(lv, LVM_GETITEMCOUNT, 0, 0)
            record("按代码页号 936 搜到", n >= 1, "剩 %d" % n)
            T.set_text(u.GetDlgItem(dlg, IDC_ENCODINGFILTER), "18030")
            time.sleep(0.3)
            u.PostMessageW(dlg, T.WM_COMMAND, T.IDOK, 0)
            T.wait_gone(dlg)
            ask = T.find_dialog(d.pid, 2.0)       # ANSI -> 其他编码：「是否转换」
            if ask:
                u.PostMessageW(ask, T.WM_COMMAND, IDYES, 0)
                T.wait_gone(ask)
            time.sleep(0.4)
            st = S.status(d, STATUS_CODEPAGE)
            record("确定后编码切到 GB18030", "GB18030" in st, "状态栏 %r" % st)
        u.PostMessageW(d.hw, T.WM_COMMAND, IDM_ENCODING_SELECT, 0)
        dlg = T.find_dialog(d.pid)
        if dlg:
            lv = u.GetDlgItem(dlg, IDC_ENCODINGLIST)
            total2 = u.SendMessageW(lv, LVM_GETITEMCOUNT, 0, 0)
            record("再开时最近项排在最前（多 1 项）", total2 == total + 1,
                   "%d vs %d" % (total2, total))
            u.PostMessageW(dlg, T.WM_COMMAND, T.IDCANCEL, 0)
            T.wait_gone(dlg)

    print("[保存时字符丢失]")
    import ctypes
    S.k.WriteProcessMemory.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p,
                                       ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
    SCI_DOCUMENTEND, SCI_REPLACESEL = 2318, 2170

    def insert(d, s):
        cp = u.SendMessageW(d.edit, 2137, 0, 0)
        b = s.encode("utf-8" if cp == 65001 else "mbcs") + b"\0"
        r = S.Remote(d.pid)
        try:
            S.k.WriteProcessMemory(r.h, r.mem, b, len(b), None)
            u.SendMessageW(d.edit, SCI_DOCUMENTEND, 0, 0)
            u.SendMessageW(d.edit, SCI_REPLACESEL, 0, r.mem)
        finally:
            r.close()

    def lossy(name, answer):
        src = "简体中文测试文本，用来检验编码识别。\n".encode("gbk")
        with Raw(workdir, name, src) as d:
            # GBK 文档缓冲区是 ACP，emoji 插不进去；改用 F9 切到 Big5，再插繁体外的简体字
            insert(d, "x")
            u.PostMessageW(d.hw, T.WM_COMMAND, T.IDM_FILE_SAVE, 0)
            time.sleep(0.6)
            # 第一次保存没有丢失，应直接写盘
            ok_first = T.find_dialog(d.pid, 0.8) is None
            # 换成 Big5：简体字「简体检验识别」多数无法表示
            u.PostMessageW(d.hw, T.WM_COMMAND, 40105, 0)
            dlg = T.find_dialog(d.pid)
            T.set_text(u.GetDlgItem(dlg, 1115), "950")
            time.sleep(0.3)
            u.PostMessageW(dlg, T.WM_COMMAND, T.IDOK, 0)
            T.wait_gone(dlg)
            ask = T.find_dialog(d.pid, 1.5)
            if ask:
                u.PostMessageW(ask, T.WM_COMMAND, IDYES, 0)
                T.wait_gone(ask)
            time.sleep(0.3)
            u.PostMessageW(d.hw, T.WM_COMMAND, T.IDM_FILE_SAVE, 0)
            box = T.find_dialog(d.pid, 3.0)
            msg = T.dialog_text(box) if box else ""
            if box:
                u.PostMessageW(box, T.WM_COMMAND, answer, 0)
                T.wait_gone(box)
            time.sleep(0.8)
            with open(d.path, "rb") as f:
                data = f.read()
            st = S.status(d, STATUS_CODEPAGE)
            return ok_first, msg, data, st, src + b"x"

    ok_first, msg, data, st, before = lossy("loss_yes.txt", IDYES)
    record("无丢失时直接保存", ok_first)
    record("提示列出无法表示的字符（简）", "简" in msg and "第" in msg, msg[:120])
    check("是：改存 UTF-8", data.decode("utf-8", "replace"),
          "简体中文测试文本，用来检验编码识别。\nx")
    record("是：状态栏切到 UTF-8", "UTF-8" in st, st)

    _, _, data, _, _ = lossy("loss_no.txt", IDNO)
    record("否：按 Big5 保存并用占位符", b"?" in data and data != before, repr(data[:20]))

    _, _, data, _, before = lossy("loss_cancel.txt", T.IDCANCEL)
    check("取消：文件不变", data, before)

    print("[开关]")
    with Raw(workdir, "gbk2.txt", gbk) as d:
        T.cmd(d.hw, IDM_ENCODING_SMARTDETECT)    # 关
    with Raw(workdir, "gbk3.txt", gbk) as d:
        got = text(d)
        T.cmd(d.hw, IDM_ENCODING_SMARTDETECT)    # 还原
        # 系统 ACP 936 下老逻辑也能读对 GBK；这里只验开关不崩、内容可读
        record("关闭智能识别后仍能打开", len(got) > 0, repr(got))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", default="bin_new/notepad2md.exe")
    args = ap.parse_args()
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    T.EXE = args.exe if os.path.isabs(args.exe) else os.path.join(root, args.exe)
    if not os.path.exists(T.EXE):
        print("找不到 exe: " + T.EXE)
        return 2
    workdir = tempfile.mkdtemp(prefix="n2enc_")
    run_all(workdir)
    nfail = sum(1 for _, ok in T.RESULTS if not ok)
    print("\n编码识别 E2E: 通过 %d, 失败 %d" % (len(T.RESULTS) - nfail, nfail))
    return 0 if nfail == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
