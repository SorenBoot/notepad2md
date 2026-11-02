#!/usr/bin/env python3
"""Markdown 写作工具（MdCmd.c）— 端到端验收

纯逻辑由 tests/run/test_mdtools.c 覆盖，这里验接线：菜单命令、快捷键路径、
回车续写列表（真实 SCN_CHARADDED 路径：向 Scintilla 发 WM_CHAR）。

用法:  python tests/run/e2e_markdown.py [--exe PATH]
"""

import argparse
import os
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import e2e_textcmd as T  # noqa: E402

u = T.u
WM_CHAR = 0x0102
SCI_SETSEL, SCI_GOTOPOS, SCI_DOCUMENTEND = 2160, 2025, 2318
SCI_GETCURRENTPOS = 2008

IDM_MD_ALIGNTABLE = 41050
IDM_MD_CSVTOTABLE = 41051
IDM_MD_LISTCONTINUE = 41052
IDM_MD_TOC = 41053
record, check = T.record, T.check


SCI_NEWLINE = 2329   # 与真实回车同一路径（Editor::NewLine → SCN_CHARADDED）


def typekeys(d, s):
    for ch in s:
        if ch in "\r\n":
            u.SendMessageW(d.edit, SCI_NEWLINE, 0, 0)
        else:
            u.SendMessageW(d.edit, WM_CHAR, ord(ch), 0)
    time.sleep(0.2)


def at_end(d):
    u.SendMessageW(d.edit, SCI_DOCUMENTEND, 0, 0)
    time.sleep(0.1)


def run_all(workdir):
    print("[表格对齐]")
    raw = "| a | 中文 |\n|-|:-:|\n| 长一点 | x |\n"
    with T.Doc(workdir, "t.md", raw) as d:
        u.SendMessageW(d.edit, SCI_GOTOPOS, 2, 0)
        d.run(IDM_MD_ALIGNTABLE)
        got = d.saved()
        check("对齐（中文按 2 列宽，保留 :-: 居中）", got,
              "| a      | 中文 |\n| ------ | :--: |\n| 长一点 |  x   |\n")
        # 第二次对齐不应再改变
        d.run(IDM_MD_ALIGNTABLE)
        check("再次对齐不变", d.saved(), got)

    with T.Doc(workdir, "nt.md", "plain text\n") as d:
        d.no_selection()
        u.PostMessageW(d.hw, T.WM_COMMAND, IDM_MD_ALIGNTABLE, 0)
        info = T.find_dialog(d.pid, 2.0)
        record("光标不在表格内时给出提示", info is not None)
        if info:
            u.PostMessageW(info, T.WM_COMMAND, T.IDOK, 0)
            T.wait_gone(info)
        check("不在表格内时不改文档", d.saved(), "plain text\n")

    print("[CSV/TSV 转表格]")
    with T.Doc(workdir, "c.md", "name,age\n张三,30\nBob,4\n") as d:
        d.no_selection()
        d.run(IDM_MD_CSVTOTABLE)
        got = d.saved()
        record("CSV 段落转为表格", got.startswith("| name") and "| ---" in got and "张三" in got,
               repr(got))
    with T.Doc(workdir, "tsv.md", "x\ty\n1\t2\n") as d:
        d.select_all()
        d.run(IDM_MD_CSVTOTABLE)
        got = d.saved()
        record("TSV 选区转为表格", got.startswith("| x") and "| 1" in got, repr(got))

    print("[目录]")
    doc = "# 标题一\n\n## Sub Two\n\n## Sub Two\n"
    with T.Doc(workdir, "toc.md", doc) as d:
        d.no_selection()
        d.run(IDM_MD_TOC)
        got = d.saved()
        record("插入 TOC 块", got.startswith("<!-- TOC -->") and "<!-- /TOC -->" in got, repr(got))
        record("TOC 链接 slug 去重", "(#sub-two)" in got and "(#sub-two-1)" in got, repr(got))
        at_end(d)
        typekeys(d, "\n## 新章节\n")
        d.run(IDM_MD_TOC)
        got2 = d.saved()
        record("更新 TOC（原地替换，不重复插入）",
               got2.count("<!-- TOC -->") == 1 and "新章节" in got2.split("<!-- /TOC -->")[0],
               repr(got2))

    print("[列表续写]")
    with T.Doc(workdir, "l.md", "- one") as d:
        at_end(d)
        typekeys(d, "\r")
        typekeys(d, "two\r")
        got = d.saved()
        check("回车续写 - 列表", got.replace("\r\n", "\n"), "- one\n- two\n- ")
        typekeys(d, "\r")
        got = d.saved()
        check("空项再回车退出列表", got.replace("\r\n", "\n"), "- one\n- two\n\n")
    with T.Doc(workdir, "n.md", "1. a") as d:
        at_end(d)
        typekeys(d, "\r")
        check("有序列表编号 +1", d.saved().replace("\r\n", "\n"), "1. a\n2. ")
    with T.Doc(workdir, "task.md", "- [x] done") as d:
        at_end(d)
        typekeys(d, "\r")
        check("任务列表续写为未勾选", d.saved().replace("\r\n", "\n"), "- [x] done\n- [ ] ")
    with T.Doc(workdir, "fence.md", "```\n- in code") as d:
        at_end(d)
        typekeys(d, "\r")
        check("代码块内不续写", d.saved().replace("\r\n", "\n"), "```\n- in code\n")
    with T.Doc(workdir, "txt.txt", "- not markdown") as d:
        at_end(d)
        typekeys(d, "\r")
        check(".txt 不续写", d.saved().replace("\r\n", "\n"), "- not markdown\n")
    with T.Doc(workdir, "off.md", "- one") as d:
        d.run(IDM_MD_LISTCONTINUE)          # 关
        at_end(d)
        typekeys(d, "\r")
        got = d.saved().replace("\r\n", "\n")
        d.run(IDM_MD_LISTCONTINUE)          # 还原
        check("关闭开关后不续写", got, "- one\n")


IDM_MD_COPYRICH, IDM_MD_EXPORTHTML, IDM_MD_DARKPREVIEW = 41054, 41055, 41056
IDM_VIEW_MDPREVIEW = 40445


def read_clipboard():
    import ctypes
    import ctypes.wintypes as W
    k = ctypes.WinDLL("kernel32")
    k.GlobalLock.restype = ctypes.c_void_p
    k.GlobalLock.argtypes = [ctypes.c_void_p]
    k.GlobalSize.argtypes = [ctypes.c_void_p]
    k.GlobalSize.restype = ctypes.c_size_t
    k.GlobalUnlock.argtypes = [ctypes.c_void_p]
    u.GetClipboardData.restype = ctypes.c_void_p
    u.RegisterClipboardFormatW.restype = W.UINT
    cf = u.RegisterClipboardFormatW("HTML Format")
    out = {}
    for _ in range(20):
        if u.OpenClipboard(None):
            break
        time.sleep(0.1)
    try:
        for name, fmt in (("html", cf), ("text", 13)):
            h = u.GetClipboardData(fmt)
            if not h:
                continue
            p = k.GlobalLock(h)
            n = k.GlobalSize(h)
            raw = ctypes.string_at(p, n)
            k.GlobalUnlock(h)
            out[name] = raw.split(b"\0")[0].decode("utf-8") if name == "html" \
                else raw.decode("utf-16-le").split("\0")[0]
    finally:
        u.CloseClipboard()
    return out


def set_save_name(dlg, path):
    """通用保存对话框（Vista 风格）：文件名在 cmb13(0x47C) 下的 Edit 里。"""
    import ctypes
    import ctypes.wintypes as W
    u.FindWindowExW.restype = W.HWND
    u.FindWindowExW.argtypes = [W.HWND, W.HWND, W.LPCWSTR, W.LPCWSTR]
    edits = []

    @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    def cb(c, _):
        n = ctypes.create_unicode_buffer(32)
        u.GetClassNameW(c, n, 32)
        if n.value == "Edit" and u.IsWindowVisible(c):
            edits.append(c)
        return True

    combo = u.GetDlgItem(dlg, 0x47C)
    if combo:
        u.EnumChildWindows(combo, cb, 0)
    if not edits:
        u.EnumChildWindows(dlg, cb, 0)
    for e in edits[:1]:
        T.set_text(e, path)


def render_probe(path, dark=False):
    """打开预览，返回 N2MD_PREVIEW_DOM 落盘内容（整页或片段）。

    注意：打开 .md 文件时程序会自己把预览打开（Notepad2.c 里打开
    *.md 就 PreviewToggle(TRUE)），所以这里先等它落盘；只有在等不到时
    才补发一次开关命令。绝不能每轮都发 —— 预览已经开着时再发就是把预览关掉，
    后续切深色自然什么也不会发生（这就是本用例曾经失败的原因）。
    """
    import subprocess
    dump = os.path.join(tempfile.mkdtemp(prefix="n2md_pv_"), "frag.html")
    env = dict(os.environ, N2MD_PREVIEW_DOM=dump)
    p = subprocess.Popen([T.EXE, path], env=env)
    hw = T.find_main(p.pid)
    html = ""
    try:
        for _ in range(10):                 # 3 秒内等自动预览
            if os.path.exists(dump):
                break
            time.sleep(0.3)
        if not os.path.exists(dump):        # 没等到：手动开一次（只开一次）
            u.PostMessageW(hw, T.WM_COMMAND, IDM_VIEW_MDPREVIEW, 0)
            for _ in range(30):
                if os.path.exists(dump):
                    break
                time.sleep(0.3)
        time.sleep(0.4)
        if dark:
            if os.path.exists(dump):
                os.remove(dump)
            u.PostMessageW(hw, T.WM_COMMAND, IDM_MD_DARKPREVIEW, 0)
            for _ in range(40):
                if os.path.exists(dump) and b"#1e1e1e" in open(dump, "rb").read():
                    break
                time.sleep(0.2)
        if os.path.exists(dump):
            html = open(dump, "rb").read().decode("utf-8", "replace")
        if dark:
            u.PostMessageW(hw, T.WM_COMMAND, IDM_MD_DARKPREVIEW, 0)   # 还原
            time.sleep(0.5)
    finally:
        u.PostMessageW(hw, T.WM_CLOSE, 0, 0)
        try:
            p.wait(timeout=5)
        except Exception:
            p.kill()
    return html


IDM_EDIT_PASTE = 40306


def set_clipboard_text(s):
    import ctypes
    k = ctypes.WinDLL("kernel32")
    k.GlobalAlloc.restype = ctypes.c_void_p
    k.GlobalLock.restype = ctypes.c_void_p
    k.GlobalLock.argtypes = [ctypes.c_void_p]
    k.GlobalUnlock.argtypes = [ctypes.c_void_p]
    u.SetClipboardData.argtypes = [ctypes.c_uint, ctypes.c_void_p]
    data = (s + "\0").encode("utf-16-le")
    h = k.GlobalAlloc(2, len(data))
    ctypes.memmove(k.GlobalLock(h), data, len(data))
    k.GlobalUnlock(h)
    for _ in range(20):
        if u.OpenClipboard(None):
            break
        time.sleep(0.1)
    u.EmptyClipboard()
    u.SetClipboardData(13, h)
    u.CloseClipboard()


def set_clipboard_bitmap(w=8, h=6):
    import ctypes
    g = ctypes.WinDLL("gdi32")
    g.CreateCompatibleBitmap.restype = ctypes.c_void_p
    g.CreateCompatibleDC.restype = ctypes.c_void_p
    g.SelectObject.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
    g.SetPixel.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_uint]
    g.DeleteDC.argtypes = [ctypes.c_void_p]
    u.GetDC.restype = ctypes.c_void_p
    u.ReleaseDC.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
    u.SetClipboardData.argtypes = [ctypes.c_uint, ctypes.c_void_p]
    sdc = u.GetDC(None)
    bmp = g.CreateCompatibleBitmap(ctypes.c_void_p(sdc), w, h)
    dc = g.CreateCompatibleDC(ctypes.c_void_p(sdc))
    old = g.SelectObject(dc, bmp)
    for x in range(w):
        for y in range(h):
            g.SetPixel(dc, x, y, 0x0000FF if (x + y) % 2 else 0x00FF00)
    g.SelectObject(dc, old)
    g.DeleteDC(dc)
    u.ReleaseDC(None, ctypes.c_void_p(sdc))
    for _ in range(20):
        if u.OpenClipboard(None):
            break
        time.sleep(0.1)
    u.EmptyClipboard()
    u.SetClipboardData(2, bmp)   # CF_BITMAP；剪贴板接管句柄
    u.CloseClipboard()


def run_paste(workdir):
    print("[粘贴为链接]")
    with T.Doc(workdir, "link.md", "see docs here") as d:
        u.SendMessageW(d.edit, SCI_SETSEL, 4, 8)
        set_clipboard_text("https://example.com/a?b=1")
        d.run(IDM_EDIT_PASTE)
        check("选中文字 + 剪贴板 URL → [文字](url)", d.saved(),
              "see [docs](https://example.com/a?b=1) here")
    with T.Doc(workdir, "nolink.md", "abc") as d:
        u.SendMessageW(d.edit, SCI_SETSEL, 0, 3)
        set_clipboard_text("not a url")
        d.run(IDM_EDIT_PASTE)
        check("剪贴板不是 URL 时普通粘贴", d.saved(), "not a url")
    with T.Doc(workdir, "nosel.md", "x") as d:
        at_end(d)
        set_clipboard_text("https://example.com")
        d.run(IDM_EDIT_PASTE)
        check("无选区时 Ctrl+V 普通粘贴 URL", d.saved(), "xhttps://example.com")
    with T.Doc(workdir, "link.txt", "abc") as d:
        u.SendMessageW(d.edit, SCI_SETSEL, 0, 3)
        set_clipboard_text("https://example.com")
        d.run(IDM_EDIT_PASTE)
        check(".txt 不做链接转换", d.saved(), "https://example.com")

    print("[粘贴图片]")
    sub = os.path.join(workdir, "img doc")
    os.makedirs(sub, exist_ok=True)
    with T.Doc(sub, "pic.md", "A\n") as d:
        at_end(d)
        set_clipboard_bitmap()
        T.cmd(d.hw, IDM_EDIT_PASTE, wait=1.5)
        got = d.saved()
        assets = os.path.join(sub, "assets")
        pngs = [f for f in os.listdir(assets)] if os.path.isdir(assets) else []
        record("assets\\ 下生成 PNG", len(pngs) == 1 and pngs[0].endswith(".png"), repr(pngs))
        if pngs:
            data = open(os.path.join(assets, pngs[0]), "rb").read()
            record("PNG 文件头正确", data[:8] == b"\x89PNG\r\n\x1a\n", repr(data[:8]))
            check("插入相对路径图片链接", got, "A\n![](assets/%s)" % pngs[0])
            record("文件名以文档名开头", pngs[0].startswith("pic-"), pngs[0])
    # 未保存的新文档：提示先保存
    import subprocess
    p = subprocess.Popen([T.EXE])
    hw = T.find_main(p.pid)
    time.sleep(1.0)
    set_clipboard_bitmap()
    u.PostMessageW(hw, T.WM_COMMAND, 41058, 0)   # IDM_MD_PASTEIMAGE
    box = T.find_dialog(p.pid, 3.0)
    record("未保存文档粘贴图片：提示先保存", box is not None and "assets" in T.dialog_text(box),
           T.dialog_text(box) if box else "没弹出")
    if box:
        u.PostMessageW(box, T.WM_COMMAND, T.IDOK, 0)
        T.wait_gone(box)
    u.PostMessageW(hw, T.WM_CLOSE, 0, 0)
    try:
        p.wait(timeout=4)
    except Exception:
        p.kill()


def run_render(workdir):
    print("[复制为富文本]")
    with T.Doc(workdir, "rich.md", "# 标题\n\n**粗体** 与 `code`\n\n```c\nint x;\n```\n") as d:
        d.no_selection()
        d.run(IDM_MD_COPYRICH)
        cb = read_clipboard()
        h = cb.get("html", "")
        record("剪贴板有 HTML Format", "StartFragment:" in h and "<!--StartFragment-->" in h, h[:120])
        record("HTML 含渲染结果", "<strong>粗体</strong>" in h and "<code>code</code>" in h, h[:300])
        record("不带代码块复制按钮", "codeblock-copy" not in h, "")
        record("纯文本兜底是 Markdown 源", cb.get("text", "").startswith("# 标题"), repr(cb.get("text", ""))[:80])

    print("[导出 HTML]")
    out = os.path.join(workdir, "exp.html")
    with T.Doc(workdir, "exp.md", "# Hello\n\n中文段落\n") as d:
        u.PostMessageW(d.hw, T.WM_COMMAND, IDM_MD_EXPORTHTML, 0)
        dlg = T.find_dialog(d.pid, 5.0)
        if not dlg:
            record("导出 HTML 弹出保存对话框", False, "没弹出")
        else:
            time.sleep(0.8)
            set_save_name(dlg, out)
            u.PostMessageW(dlg, T.WM_COMMAND, T.IDOK, 0)
            T.wait_gone(dlg, 5.0)
            time.sleep(0.6)
            ok = os.path.exists(out)
            record("导出文件已写出", ok, out)
            if ok:
                s = open(out, "rb").read().decode("utf-8", "replace")
                record("导出为完整 HTML（含 <style>、中文、标题 id）",
                       s.startswith("<!DOCTYPE html>") and "<style>" in s and "中文段落" in s
                       and '<h1 id="hello">' in s, s[:200])

    print("[标题锚点 / 深色预览]")
    p = os.path.join(workdir, "ids.md")
    with open(p, "wb") as f:
        f.write("# Hello World\n\n## 中文 标题\n\n## Hello World\n".encode("utf-8"))
    html = render_probe(p)
    record("标题带 github 风格 id", '<h1 id="hello-world">' in html, html[:200])
    record("中文标题 id", '<h2 id="中文-标题">' in html, html[:300])
    record("重复标题 id 加 -1", '<h2 id="hello-world-1">' in html, html[:300])
    html = render_probe(p, dark=True)
    record("深色预览整页重载并带深色 CSS", "background:#1e1e1e" in html, html[:120])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", default="bin_new/notepad2md.exe")
    args = ap.parse_args()
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    T.EXE = args.exe if os.path.isabs(args.exe) else os.path.join(root, args.exe)
    if not os.path.exists(T.EXE):
        print("找不到 exe: " + T.EXE)
        return 2
    workdir = tempfile.mkdtemp(prefix="n2md_")
    run_all(workdir)
    run_render(workdir)
    run_paste(workdir)
    nfail = sum(1 for _, ok in T.RESULTS if not ok)
    print("\nMarkdown E2E: 通过 %d, 失败 %d" % (len(T.RESULTS) - nfail, nfail))
    return 0 if nfail == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
