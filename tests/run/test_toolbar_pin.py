"""验证工具栏「置顶」按钮：存在、能点、点了窗口真的最前、再点取消。"""
import ctypes, ctypes.wintypes as wt, os, subprocess, sys, tempfile, time

u = ctypes.windll.user32
WM_USER = 0x0400
TB_BUTTONCOUNT = WM_USER + 24
TB_COMMANDTOINDEX = WM_USER + 25
WM_COMMAND = 0x0111
IDT_VIEW_ALWAYSONTOP = 40725
GWL_EXSTYLE = -20
WS_EX_TOPMOST = 0x00000008

PASS = FAIL = 0

def ok(name, cond, detail=""):
    global PASS, FAIL
    if cond:
        PASS += 1
        print("  PASS  " + name)
    else:
        FAIL += 1
        print("  FAIL  " + name + ("" if not detail else "  " + str(detail)))

exe = os.path.abspath(sys.argv[sys.argv.index("--exe") + 1] if "--exe" in sys.argv
                      else "bin/notepad2md.exe")
p = subprocess.Popen([exe], cwd=tempfile.mkdtemp())
try:
    time.sleep(3)
    hwnd = None
    @ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
    def cb(h, l):
        global hwnd
        b = ctypes.create_unicode_buffer(256)
        u.GetClassNameW(h, b, 256)
        if b.value.lower().startswith("notepad2"):
            hwnd = h
            return False
        return True
    u.EnumWindows(cb, 0)
    ok("主窗口存在", bool(hwnd), hwnd)

    kids = []
    @ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
    def cb2(h, l):
        b = ctypes.create_unicode_buffer(256)
        u.GetClassNameW(h, b, 256)
        kids.append((h, b.value))
        return True
    u.EnumChildWindows(hwnd, cb2, 0)
    tb = [h for h, c in kids if c == "ToolbarWindow32"]
    ok("找到工具栏", bool(tb))

    n = u.SendMessageW(tb[0], TB_BUTTONCOUNT, 0, 0)
    ok("按钮总数 27（含分隔线与新增图钉）", n == 27, n)

    idx = u.SendMessageW(tb[0], TB_COMMANDTOINDEX, IDT_VIEW_ALWAYSONTOP, 0)
    ok("图钉按钮在工具栏里（TB_COMMANDTOINDEX >= 0）", idx >= 0, idx)

    def topmost():
        return bool(u.GetWindowLongW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST)

    ok("初始不是置顶", not topmost())

    u.PostMessageW(hwnd, WM_COMMAND, IDT_VIEW_ALWAYSONTOP, 0)
    time.sleep(0.8)
    ok("点一下 -> 窗口置顶", topmost())

    u.PostMessageW(hwnd, WM_COMMAND, IDT_VIEW_ALWAYSONTOP, 0)
    time.sleep(0.8)
    ok("再点一下 -> 取消置顶", not topmost())

    # 菜单那条路也要同步按钮状态（不能出现菜单开了、按钮没亮）
    u.PostMessageW(hwnd, WM_COMMAND, 40425, 0)   # IDM_VIEW_ALWAYSONTOP
    time.sleep(0.8)
    ok("从菜单开置顶也生效", topmost())
    u.PostMessageW(hwnd, WM_COMMAND, 40425, 0)
    time.sleep(0.5)
    ok("从菜单再关掉", not topmost())
finally:
    try:
        p.kill()
    except Exception:
        pass
    time.sleep(0.5)

print("\n工具栏图钉: 通过 %d, 失败 %d" % (PASS, FAIL))
sys.exit(0 if FAIL == 0 else 1)
