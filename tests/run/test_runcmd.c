/* ==========================================================================
   RunCmd 纯逻辑单测（命令推断 / 变量展开）

   链接真实的 RunCmd.o，只给 Preview / Notepad2 的外部符号打桩，
   所以测的是生产代码本身。
   ========================================================================== */

#include <windows.h>
#include <ole2.h>
#include <exdisp.h>
#include <mshtml.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "scintilla.h"
#include "RunCmd.h"

/* ---- 桩：RunCmd.c 依赖的外部符号 ---- */
HWND  hwndMain = NULL;
HWND  hwndPreview = NULL;
BOOL  bShowPreview = FALSE;
BOOL  bPreviewDocLoaded = FALSE;
BOOL  bSaveBeforeRunningTools = FALSE;

BOOL Preview_SetHtml(HWND h, const char *html) { (void)h; (void)html; return TRUE; }
IWebBrowser2* Preview_GetBrowser(void) { return NULL; }
void PreviewToggle(BOOL b) { (void)b; }
void PreviewUpdate(void) {}
BOOL StatusSetText(HWND h, UINT p, LPCWSTR t) { (void)h; (void)p; (void)t; return TRUE; }
BOOL FileSave(BOOL a, BOOL b, BOOL c, BOOL d) { (void)a; (void)b; (void)c; (void)d; return TRUE; }

/* ---- 迷你框架 ---- */
static int g_pass = 0, g_fail = 0;
static const char *g_case = "";

static void checkW(const wchar_t *got, const wchar_t *want, const char *what)
{
  if (wcscmp(got, want) != 0) {
    g_fail++;
    printf("  FAIL [%s] %s\n        got  = %ls\n        want = %ls\n",
           g_case, what, got, want);
  } else
    g_pass++;
}

static void checkTrue(BOOL cond, const char *what)
{
  if (!cond) {
    g_fail++;
    printf("  FAIL [%s] %s\n", g_case, what);
  } else
    g_pass++;
}

/* ---- 用例 ---- */

static void TestExpandVars(void)
{
  wchar_t out[MAX_PATH * 4];

  g_case = "ExpandVars";

  RunCmd_ExpandVarsForTest(L"D:\\tmp\\hello.py", L"python \"%FILE%\"", out, 1024);
  checkW(out, L"python \"D:\\tmp\\hello.py\"", "%FILE% 带引号");

  RunCmd_ExpandVarsForTest(L"D:\\tmp\\hello.py", L"%DIR%", out, 1024);
  checkW(out, L"D:\\tmp", "%DIR%");

  RunCmd_ExpandVarsForTest(L"D:\\tmp\\hello.py", L"%NAME%", out, 1024);
  checkW(out, L"hello", "%NAME% 去扩展名");

  RunCmd_ExpandVarsForTest(L"D:\\tmp\\hello.py", L"%EXT%", out, 1024);
  checkW(out, L"py", "%EXT% 无点");

  RunCmd_ExpandVarsForTest(L"D:\\tmp\\a.js", L"%file%|%dir%|%name%|%ext%", out, 1024);
  checkW(out, L"D:\\tmp\\a.js|D:\\tmp|a|js", "变量名大小写不敏感");

  /* 砍掉的变量必须原样保留，不能吞字符 */
  RunCmd_ExpandVarsForTest(L"D:\\tmp\\a.js", L"%LINE% %SEL%", out, 1024);
  checkW(out, L"%LINE% %SEL%", "未知变量原样保留");

  RunCmd_ExpandVarsForTest(L"D:\\tmp\\Makefile", L"%NAME%.%EXT%", out, 1024);
  checkW(out, L"Makefile.", "无扩展名文件");

  RunCmd_ExpandVarsForTest(L"C:\\a b\\x.py", L"%FILE% %FILE%", out, 1024);
  checkW(out, L"C:\\a b\\x.py C:\\a b\\x.py", "空格路径原样展开");

  RunCmd_ExpandVarsForTest(L"D:\\tmp\\a.py", L"", out, 1024);
  checkW(out, L"", "空模板");

  /* 中文路径不能被转码破坏 */
  RunCmd_ExpandVarsForTest(L"D:\\\u4e2d\u6587\\\u4f60\u597d.py", L"%DIR%|%NAME%", out, 1024);
  checkW(out, L"D:\\\u4e2d\u6587|\u4f60\u597d", "中文路径保持完整");
}

static void TestBuildCommand(void)
{
  wchar_t out[MAX_PATH * 4];
  BOOL ok;

  g_case = "BuildCommand";

  ok = RunCmd_BuildCommandForTest(L"D:\\tmp\\hello.py", out, 1024);
  checkTrue(ok, ".py 应有映射");
  checkW(out, L"python \"D:\\tmp\\hello.py\"", ".py -> python");

  ok = RunCmd_BuildCommandForTest(L"D:\\tmp\\a.pyw", out, 1024);
  checkTrue(ok && wcsstr(out, L"python") != NULL, ".pyw -> python");

  ok = RunCmd_BuildCommandForTest(L"D:\\tmp\\a.js", out, 1024);
  checkTrue(ok && wcsstr(out, L"node") != NULL, ".js -> node");

  ok = RunCmd_BuildCommandForTest(L"D:\\tmp\\a.mjs", out, 1024);
  checkTrue(ok && wcsstr(out, L"node") != NULL, ".mjs -> node");

  ok = RunCmd_BuildCommandForTest(L"D:\\tmp\\a.ts", out, 1024);
  checkTrue(ok && wcsstr(out, L"node") != NULL, ".ts -> node");

  ok = RunCmd_BuildCommandForTest(L"D:\\tmp\\a.bat", out, 1024);
  checkTrue(ok && wcsstr(out, L"cmd /c") != NULL, ".bat -> cmd /c");

  ok = RunCmd_BuildCommandForTest(L"D:\\tmp\\a.cmd", out, 1024);
  checkTrue(ok && wcsstr(out, L"cmd /c") != NULL, ".cmd -> cmd /c");

  ok = RunCmd_BuildCommandForTest(L"D:\\tmp\\a.ps1", out, 1024);
  checkTrue(ok && wcsstr(out, L"powershell") != NULL, ".ps1 -> powershell");

  ok = RunCmd_BuildCommandForTest(L"D:\\tmp\\A.PY", out, 1024);
  checkTrue(ok && wcsstr(out, L"python") != NULL, "扩展名大小写不敏感");

  /* 无映射且无项目文件：必须明确返回 FALSE（宿主据此提示，不静默失败）*/
  ok = RunCmd_BuildCommandForTest(L"D:\\tmp\\a.qqq", out, 1024);
  checkTrue(!ok, "未知扩展名应返回 FALSE");
}

static void TestProjectProbe(void)
{
  wchar_t dir[MAX_PATH], file[MAX_PATH], proj[MAX_PATH], out[MAX_PATH * 4];
  BOOL ok;
  HANDLE h;
  DWORD w;

  g_case = "ProjectProbe";

  GetTempPathW(MAX_PATH, dir);
  wcscat(dir, L"n2md_runcmd_test");
  CreateDirectoryW(dir, NULL);

  wcscpy(proj, dir);
  wcscat(proj, L"\\Demo.csproj");
  h = CreateFileW(proj, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                  FILE_ATTRIBUTE_NORMAL, NULL);
  if (h != INVALID_HANDLE_VALUE) {
    WriteFile(h, "<Project/>", 10, &w, NULL);
    CloseHandle(h);
  }

  wcscpy(file, dir);
  wcscat(file, L"\\Program.cs");

  ok = RunCmd_BuildCommandForTest(file, out, 1024);
  checkTrue(ok, ".csproj 同目录应探测到项目");
  checkTrue(ok && wcsstr(out, L"dotnet run --project") != NULL,
            "应生成 dotnet run --project");

  /* 子目录里的文件应向上找到项目（Python 无映射，靠 csproj 命中）*/
  {
    wchar_t sub[MAX_PATH], subfile[MAX_PATH];
    wcscpy(sub, dir);
    wcscat(sub, L"\\src");
    CreateDirectoryW(sub, NULL);
    wcscpy(subfile, sub);
    wcscat(subfile, L"\\Util.cs");
    ok = RunCmd_BuildCommandForTest(subfile, out, 1024);
    checkTrue(ok && wcsstr(out, L"dotnet run --project") != NULL,
              "子目录向上探测 .csproj");
  }
}

/* 解码层：管道里可能是 UTF-8，也可能是 GBK(ACP)。
   最坑的情况是 GBK 中文的字节恰好是「合法 UTF-8」（如 中文 = d6 d0 ce c4），
   只做严格校验会通过，然后解出希腊/西里尔字母 —— 用户看到的就是乱码。 */
static void TestDecode(void)
{
  /* 「中文输出测试」的 GBK 字节与对应 UTF-8 字节 */
  static const unsigned char gbkCn[] =
    {0xd6,0xd0,0xce,0xc4,0xca,0xe4,0xb3,0xf6,0xb2,0xe2,0xca,0xd4,0};
  static const unsigned char utf8Cn[] =
    {0xe4,0xb8,0xad,0xe6,0x96,0x87,0xe8,0xbe,0x93,0xe5,0x87,0xba,
     0xe6,0xb5,0x8b,0xe8,0xaf,0x95,0};
  char out[512];
  int n;

  g_case = "Decode";

  n = RunCmd_DecodeForTest((const char*)gbkCn, (int)sizeof(gbkCn) - 1,
                           out, sizeof(out));
  checkTrue(n > 0 && strcmp(out, (const char*)utf8Cn) == 0,
            "GBK 中文按 ACP 还原");

  n = RunCmd_DecodeForTest((const char*)utf8Cn, (int)sizeof(utf8Cn) - 1,
                           out, sizeof(out));
  checkTrue(n == (int)sizeof(utf8Cn) - 1 &&
            strcmp(out, (const char*)utf8Cn) == 0,
            "UTF-8 中文不被改写");

  n = RunCmd_DecodeForTest("hello", 5, out, sizeof(out));
  checkTrue(n == 5 && strcmp(out, "hello") == 0, "ASCII 原样");

  n = RunCmd_DecodeForTest("", 0, out, sizeof(out));
  checkTrue(n == 0 && out[0] == 0, "空输入安全");

  /* 单字节 0xE9 不是合法 UTF-8，走 ACP 分支也不能崩 */
  n = RunCmd_DecodeForTest("caf\xe9", 4, out, sizeof(out));
  checkTrue(n > 0, "非法 UTF-8 不崩");

  /* 混排：ASCII 前缀 + GBK 中文 */
  {
    static const unsigned char mixed[] =
      {'o','k',' ',0xd6,0xd0,0xce,0xc4,0};
    n = RunCmd_DecodeForTest((const char*)mixed, (int)sizeof(mixed) - 1,
                             out, sizeof(out));
    checkTrue(n == 3 + 6 && strncmp(out, "ok ", 3) == 0 &&
              strcmp(out + 3, (const char*)"\xe4\xb8\xad\xe6\x96\x87") == 0,
              "混排行正确");
  }
}


static int DecodeStr(const char *raw, char *out, int cbOut)
{
  return RunCmd_DecodeForTest(raw,(int)strlen(raw),out,cbOut);
}

/* 编码判定新规则：含多字节的合法 UTF-8 → UTF-8；其余 → legacy 代码页 */
static void TestDecodeRules(void)
{
  static const char *utf8Lines[] = {
    "caf\xc3\xa9",                                   /* café */
    "\xd0\xbf\xd1\x80\xd0\xb8\xd0\xb2\xd0\xb5\xd1\x82", /* привет */
    "na\xc3\xafve",                                  /* naïve */
    "\xc2\xa9 2026",                                 /* © 2026 */
    "ok \xf0\x9f\x98\x80",                           /* emoji */
    "caf\xc3\xa9 \xe4\xb8\xad\xe6\x96\x87",          /* café 中文 */
  };
  char out[512];
  int i, n;

  g_case = "DecodeRules";

  for (i = 0; i < (int)(sizeof(utf8Lines) / sizeof(utf8Lines[0])); i++) {
    RunCmd_SetEncodingForTest(0, 936);
    n = DecodeStr(utf8Lines[i], out, sizeof(out));
    checkTrue(n == (int)strlen(utf8Lines[i]) && strcmp(out, utf8Lines[i]) == 0,
              "UTF-8 行在 936 下保持原样");
  }

  /* GBK：「中文输出测试」逐行按 936 */
  RunCmd_SetEncodingForTest(0, 936);
  n = DecodeStr("\xd6\xd0\xce\xc4\xca\xe4\xb3\xf6\xb2\xe2\xca\xd4", out, sizeof(out));
  checkTrue(strcmp(out, "\xe4\xb8\xad\xe6\x96\x87\xe8\xbe\x93\xe5\x87\xba"
                        "\xe6\xb5\x8b\xe8\xaf\x95") == 0, "GBK 按 936");

  /* OEM 路径：legacy 用 437 时 0x82 = é */
  RunCmd_SetEncodingForTest(0, 437);
  n = DecodeStr("caf\x82", out, sizeof(out));
  checkTrue(strcmp(out, "caf\xc3\xa9") == 0, "legacy=437 解 0x82 为 é");

  /* 强制编码 */
  RunCmd_SetEncodingForTest(936, 936);
  n = DecodeStr("caf\xc3\xa9", out, sizeof(out));
  checkTrue(strcmp(out, "caf\xc3\xa9") != 0, "强制 936 时 UTF-8 字节按 936 解");
  RunCmd_SetEncodingForTest(1252, 936);
  n = DecodeStr("caf\xc3\xa9", out, sizeof(out));
  checkTrue(strcmp(out, "caf\xc3\x83\xc2\xa9") == 0, "强制 1252");
  RunCmd_SetEncodingForTest(CP_UTF8, 936);
  n = DecodeStr("\xd6\xd0\xce\xc4", out, sizeof(out));
  checkTrue(strstr(out, "\xef\xbf\xbd") != NULL, "强制 UTF-8 时非法字节变 U+FFFD");
  RunCmd_SetEncodingForTest(CP_UTF8, 936);
  n = DecodeStr("caf\xc3\xa9", out, sizeof(out));
  checkTrue(strcmp(out, "caf\xc3\xa9") == 0, "强制 UTF-8 原样");
  checkTrue(RunCmd_StdinCPForTest() == CP_UTF8, "强制 UTF-8 时 stdin 也是 UTF-8");
  RunCmd_SetEncodingForTest(437, 936);
  checkTrue(RunCmd_StdinCPForTest() == 437, "强制 437 时 stdin 用 437");

  /* 粘滞：「执」GBK = d6 b4，恰好是合法 UTF-8（U+05B4）。
     本次运行先出现过 GBK 行，就按 GBK 解；新运行第一行就是它，按 UTF-8。 */
  RunCmd_SetEncodingForTest(0, 936);
  DecodeStr("\xd6\xd0\xce\xc4", out, sizeof(out));
  DecodeStr("\xd6\xb4", out, sizeof(out));
  checkTrue(strcmp(out, "\xe6\x89\xa7") == 0, "GBK 运行里的歧义行按 GBK（执）");
  checkTrue(RunCmd_StdinCPForTest() == 936, "GBK 运行的 stdin 用 936");
  /* c3 a9 同时是合法 GBK 汉字：GBK 运行里按粘滞规则判给 GBK */
  DecodeStr("caf\xc3\xa9", out, sizeof(out));
  checkTrue(strcmp(out, "caf\xc3\xa9") != 0, "GBK 运行里歧义的 café 字节按 GBK");
  /* 含 U+0800 以上字符的合法 UTF-8 不算歧义，照样按 UTF-8 */
  DecodeStr("caf\xc3\xa9 \xe4\xb8\xad", out, sizeof(out));
  checkTrue(strcmp(out, "caf\xc3\xa9 \xe4\xb8\xad") == 0, "GBK 运行里 café 中 仍是 UTF-8");

  RunCmd_SetEncodingForTest(0, 936);
  DecodeStr("\xe4\xb8\xad", out, sizeof(out));
  DecodeStr("\xd6\xb4", out, sizeof(out));
  checkTrue(strcmp(out, "\xd6\xb4") == 0, "UTF-8 运行里的歧义行按 UTF-8");
  checkTrue(RunCmd_StdinCPForTest() == CP_UTF8, "UTF-8 运行的 stdin 用 UTF-8");

  RunCmd_SetEncodingForTest(0, 0);
}

static void WriteIni(const wchar_t *path, const char *text)
{
  HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                         FILE_ATTRIBUTE_NORMAL, NULL);
  DWORD w;
  if (h != INVALID_HANDLE_VALUE) {
    WriteFile(h, text, (DWORD)strlen(text), &w, NULL);
    CloseHandle(h);
  }
}

static void TestIniEncoding(void)
{
  wchar_t ini[MAX_PATH], out[1024];
  UINT f, l;
  BOOL py, ok;
  wchar_t saved[256];
  DWORD hadPy;

  g_case = "IniEncoding";

  hadPy = GetEnvironmentVariableW(L"PYTHONIOENCODING", saved, 256);
  SetEnvironmentVariableW(L"PYTHONIOENCODING", NULL);

  GetTempPathW(MAX_PATH, ini);
  wcscat(ini, L"n2md_runcmd_enc.ini");

  /* 无 ini：bat 用 OEM，js 用 ACP，py 注入并强制 UTF-8 */
  RunCmd_SetIniPathForTest(L"C:\\nonexistent\\runcmd.ini");
  RunCmd_ResolveEncodingForTest(L"D:\\a.bat", L"cmd /c \"D:\\a.bat\"", &f, &l, &py);
  checkTrue(f == 0 && l == GetOEMCP() && !py, "bat -> auto + OEM");
  RunCmd_ResolveEncodingForTest(L"D:\\a.js", L"node \"D:\\a.js\"", &f, &l, &py);
  checkTrue(f == 0 && l == GetACP() && !py, "js -> auto + ACP");
  RunCmd_ResolveEncodingForTest(L"D:\\a.py", L"python \"D:\\a.py\"", &f, &l, &py);
  checkTrue(f == CP_UTF8 && py, "py -> 注入 PYTHONIOENCODING + UTF-8");
  RunCmd_ResolveEncodingForTest(L"D:\\a.txt", L"\"C:\\Py312\\python.exe\" x", &f, &l, &py);
  checkTrue(f == CP_UTF8 && py, "命令以 python.exe 开头也注入");
  RunCmd_ResolveEncodingForTest(L"D:\\a.txt", L"py -3 x", &f, &l, &py);
  checkTrue(f == CP_UTF8 && py, "命令以 py 开头也注入");

  /* 父进程已有 PYTHONIOENCODING：不注入、不强制 */
  SetEnvironmentVariableW(L"PYTHONIOENCODING", L"gbk");
  RunCmd_ResolveEncodingForTest(L"D:\\a.py", L"python \"D:\\a.py\"", &f, &l, &py);
  checkTrue(f == 0 && !py, "父进程已设 PYTHONIOENCODING 时不注入");
  SetEnvironmentVariableW(L"PYTHONIOENCODING", NULL);

  WriteIni(ini,
    "[runcmd]\r\n"
    "zzz=cmd /c echo %FILE%\r\n"
    "[options]\r\n"
    "encoding=oem\r\n"
    "encoding.js=utf8\r\n"
    "encoding.txt=1252\r\n"
    "encoding.log=bogus\r\n");
  RunCmd_SetIniPathForTest(ini);
  RunCmd_ResolveEncodingForTest(L"D:\\a.js", L"node a", &f, &l, &py);
  checkTrue(f == CP_UTF8, "encoding.js=utf8");
  RunCmd_ResolveEncodingForTest(L"D:\\a.txt", L"x", &f, &l, &py);
  checkTrue(f == 1252, "encoding.txt=1252");
  RunCmd_ResolveEncodingForTest(L"D:\\a.log", L"x", &f, &l, &py);
  checkTrue(f == 0, "无法识别的值按 auto");
  RunCmd_ResolveEncodingForTest(L"D:\\a.rb", L"ruby a", &f, &l, &py);
  checkTrue(f == GetOEMCP(), "全局 encoding=oem");
  RunCmd_ResolveEncodingForTest(L"D:\\a.py", L"python a", &f, &l, &py);
  checkTrue(f == GetOEMCP() && !py, "全局强制 legacy 时 py 不注入");
  ok = RunCmd_BuildCommandForTest(L"D:\\tmp\\a.zzz", out, 1024);
  checkTrue(ok && wcsstr(out, L"cmd /c echo") != NULL, "[runcmd] 映射不受影响");

  WriteIni(ini,
    "[options]\r\n"
    "encoding=ansi\r\n"
    "encoding.py=auto\r\n"
    "pythonutf8=0\r\n");
  RunCmd_ResolveEncodingForTest(L"D:\\a.py", L"python a", &f, &l, &py);
  checkTrue(f == 0 && !py && l == GetACP(), "pythonutf8=0 关掉注入");
  RunCmd_ResolveEncodingForTest(L"D:\\a.c", L"x", &f, &l, &py);
  checkTrue(f == GetACP(), "encoding=ansi");

  RunCmd_SetIniPathForTest(NULL);
  DeleteFileW(ini);
  if (hadPy)
    SetEnvironmentVariableW(L"PYTHONIOENCODING", saved);
}

static void TestEnvBlock(void)
{
  static const wchar_t src[] = L"=C:=C:\\\0PATH=C:\\bin\0Zed=1\0";
  static const wchar_t srcPy[] = L"PATH=x\0pythonioencoding=gbk\0";
  wchar_t *b;
  int n;

  g_case = "EnvBlock";

  b = RunCmd_BuildEnvBlockForTest(src, L"PYTHONIOENCODING", L"utf-8", &n);
  checkTrue(b != NULL, "建块成功");
  if (b) {
    const wchar_t *p = b;
    int cnt = 0, havePy = 0, havePath = 0, haveDrive = 0, haveZed = 0;
    for (; *p; p += wcslen(p) + 1) {
      cnt++;
      havePy    += !wcscmp(p, L"PYTHONIOENCODING=utf-8");
      havePath  += !wcscmp(p, L"PATH=C:\\bin");
      haveDrive += !wcscmp(p, L"=C:=C:\\");
      haveZed   += !wcscmp(p, L"Zed=1");
    }
    checkTrue(cnt == 4 && havePy == 1 && havePath == 1 && haveDrive == 1 && haveZed == 1,
              "原变量保留 + 追加 PYTHONIOENCODING");
    checkTrue(n == (int)(p - b) + 1 && b[n - 1] == 0 && b[n - 2] == 0, "双 NUL 结尾");
    free(b);
  }

  b = RunCmd_BuildEnvBlockForTest(srcPy, L"PYTHONIOENCODING", L"utf-8", &n);
  if (b) {
    checkTrue(n == (int)(sizeof(srcPy) / sizeof(wchar_t)) &&
              memcmp(b, srcPy, (size_t)n * sizeof(wchar_t)) == 0,
              "已存在（大小写不同）不重复");
    free(b);
  }

  b = RunCmd_BuildEnvBlockForTest(L"\0", L"A", L"b", &n);
  if (b) {
    checkTrue(!wcscmp(b, L"A=b") && b[4] == 0 && n == 5, "空块追加");
    free(b);
  }
}

/* 超长行切段 */
static char g_chunks[4][9000];
static int  g_chunkLen[4];
static int  g_nChunks;

static void CollectChunk(const char *s, int n)
{
  if (g_nChunks < 4 && n < (int)sizeof(g_chunks[0])) {
    memcpy(g_chunks[g_nChunks], s, (size_t)n);
    g_chunkLen[g_nChunks] = n;
  }
  g_nChunks++;
}

static void FeedLong(const char *tail, int cbTail, UINT force, UINT legacy)
{
  static char buf[9000];
  memset(buf, 'a', 8190);
  memcpy(buf + 8190, tail, (size_t)cbTail);
  buf[8190 + cbTail] = '\n';
  g_nChunks = 0;
  RunCmd_FeedForTest(buf, 8190 + cbTail + 1, force, legacy, CollectChunk);
}

static void TestLongLineCut(void)
{
  g_case = "LongLineCut";

  /* 3 字节 UTF-8「中」跨过 8191 字节缓冲上限 */
  FeedLong("\xe4\xb8\xad" "b", 4, 0, 936);
  checkTrue(g_nChunks == 2 && g_chunkLen[0] == 8190 &&
            g_chunkLen[1] == 4 && !memcmp(g_chunks[1], "\xe4\xb8\xad" "b", 4),
            "UTF-8 三字节不被切开（自动）");

  FeedLong("\xe4\xb8\xad" "b", 4, CP_UTF8, 936);
  checkTrue(g_nChunks == 2 && g_chunkLen[0] == 8190, "UTF-8 三字节不被切开（强制）");

  /* 4 字节 emoji 从 8189 开始 */
  {
    static char buf[9000];
    memset(buf, 'a', 8189);
    memcpy(buf + 8189, "\xf0\x9f\x98\x80\n", 5);
    g_nChunks = 0;
    RunCmd_FeedForTest(buf, 8194, 0, 936, CollectChunk);
    checkTrue(g_nChunks == 2 && g_chunkLen[0] == 8189 && g_chunkLen[1] == 4,
              "emoji 不被切开");
  }

  /* GBK 双字节：lead 在 8190、trail 在 8191 */
  FeedLong("\xd6\xd0" "b", 3, 0, 936);
  checkTrue(g_nChunks == 2 && g_chunkLen[0] == 8190 &&
            !memcmp(g_chunks[1], "\xd6\xd0" "b", 3), "GBK 双字节不被切开（自动）");

  FeedLong("\xd6\xd0" "b", 3, 936, 936);
  checkTrue(g_nChunks == 2 && g_chunkLen[0] == 8190, "GBK 双字节不被切开（强制 936）");

  /* 刚好放得下：不切 */
  FeedLong("b", 1, 0, 936);
  checkTrue(g_nChunks == 1 && g_chunkLen[0] == 8191, "8191 字节一行不切");
}

/* 存日志：写出来的必须是 UTF-8 BOM + 原文，记事本才认中文 */
static void TestSaveLog(void)
{
  WCHAR wszTmp[MAX_PATH];
  char buf[512];
  DWORD nRead = 0;
  HANDLE hFile;
  BOOL bOk;

  g_case = "SaveLog";

  GetTempPathW(MAX_PATH,wszTmp);
  lstrcatW(wszTmp,L"n2md_savelog_test.txt");
  DeleteFileW(wszTmp);

  /* 先喂两行进日志缓冲（走正常解码路径） */
  RunCmd_AppendForTest("hello",FALSE);
  RunCmd_AppendForTest("\xe4\xb8\xad\xe6\x96\x87",FALSE);

  bOk = RunCmd_WriteLogForTest(wszTmp);
  checkTrue(bOk, "写盘成功");
  if (!bOk)
    return;

  hFile = CreateFileW(wszTmp,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,
                      FILE_ATTRIBUTE_NORMAL,NULL);
  checkTrue(hFile != INVALID_HANDLE_VALUE, "能读回");
  if (hFile == INVALID_HANDLE_VALUE)
    return;
  ReadFile(hFile,buf,sizeof(buf) - 1,&nRead,NULL);
  CloseHandle(hFile);
  buf[nRead] = '\0';

  checkTrue(nRead > 3 && (unsigned char)buf[0] == 0xEF &&
            (unsigned char)buf[1] == 0xBB && (unsigned char)buf[2] == 0xBF,
            "带 UTF-8 BOM");
  checkTrue(strstr(buf + 3,"hello") != NULL, "内容含 hello");
  checkTrue(strstr(buf + 3,"\xe4\xb8\xad\xe6\x96\x87") != NULL, "内容含中文");

  DeleteFileW(wszTmp);
}

int main(void)
{
  printf("== RunCmd 单元测试 ==\n");
  TestExpandVars();
  TestBuildCommand();
  TestProjectProbe();
  TestDecode();
  TestDecodeRules();
  TestIniEncoding();
  TestEnvBlock();
  TestLongLineCut();
  TestSaveLog();
  printf("\n通过 %d, 失败 %d\n", g_pass, g_fail);
  return g_fail == 0 ? 0 : 1;
}
