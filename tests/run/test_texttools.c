/* ==========================================================================
   TextTools.c 的单元测试：字数统计、数字统计、命名转换、时间戳、
   中英文加空格、标点统一、全半角、简繁转换。

   直接把生产代码编进来测；时区相关只测确定性的 bias 版本，
   系统时区版本只做往返检查。
   ========================================================================== */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <math.h>

#include "TextTools.h"

static int g_pass = 0;
static int g_fail = 0;
static int g_skip = 0;
static const char *g_case = "";

/* ------------------------------------------------------------------ 框架 */

static void fail(const char *what)
{
  g_fail++;
  printf("  FAIL [%s] %s\n", g_case, what);
}

static void ok(void)
{
  g_pass++;
}

/* 宽字符串转 UTF-8 打印，控制字符转义 */
static void dumpw(const WCHAR *p, int cch)
{
  int i;
  printf("|");
  for (i = 0; i < cch; i++) {
    WCHAR c = p[i];
    if (c == '\r') printf("\\r");
    else if (c == '\n') printf("\\n");
    else if (c == '\t') printf("\\t");
    else {
      char buf[8];
      int n = 1;
      if (c >= 0xD800 && c <= 0xDBFF && i + 1 < cch) n = 2;
      n = WideCharToMultiByte(CP_UTF8, 0, p + i, n, buf, sizeof(buf), NULL, NULL);
      fwrite(buf, 1, (size_t)n, stdout);
      if (c >= 0xD800 && c <= 0xDBFF && i + 1 < cch) i++;
    }
  }
  printf("|\n");
}

typedef WCHAR *(*TT_FN)(const WCHAR *, int, int *);

/* want == NULL 表示期望返回 NULL（无变化） */
static void check_out(const char *name, WCHAR *got, int cchGot,
                      const WCHAR *want)
{
  g_case = name;
  if (!want) {
    if (got) {
      fail("期望 NULL（无变化）");
      printf("        got  "); dumpw(got, cchGot);
    } else
      ok();
  } else {
    int cchWant = (int)wcslen(want);
    if (!got || cchGot != cchWant ||
        memcmp(got, want, (size_t)cchWant * sizeof(WCHAR)) != 0 ||
        got[cchGot] != 0) {
      fail("输出不符");
      printf("        got  ");
      if (got) dumpw(got, cchGot); else printf("NULL\n");
      printf("        want "); dumpw(want, cchWant);
    } else
      ok();
  }
  TT_Free(got);
}

static void run(TT_FN fn, const char *name, const WCHAR *in, const WCHAR *want)
{
  int cch = -1;
  WCHAR *got = fn(in, (int)wcslen(in), &cch);
  if (!got && cch != 0) { g_case = name; fail("NULL 时 outLen 应为 0"); }
  check_out(name, got, cch, want);
}

/* f(f(x)) == f(x)：第二次应返回 NULL */
static void run_idem(TT_FN fn, const char *name, const WCHAR *in)
{
  int cch1, cch2;
  WCHAR *a = fn(in, (int)wcslen(in), &cch1);
  WCHAR *b;
  g_case = name;
  if (!a) { ok(); return; }
  b = fn(a, cch1, &cch2);
  if (b) {
    fail("不幂等");
    printf("        1st  "); dumpw(a, cch1);
    printf("        2nd  "); dumpw(b, cch2);
  } else
    ok();
  TT_Free(a);
  TT_Free(b);
}

static void expect_int(const char *what, int got, int want)
{
  if (got != want) {
    fail(what);
    printf("        got %d want %d\n", got, want);
  } else
    ok();
}

static void expect_dbl(const char *what, double got, double want)
{
  if (fabs(got - want) > 1e-9 * (fabs(want) + 1)) {
    fail(what);
    printf("        got %.10g want %.10g\n", got, want);
  } else
    ok();
}

/* ------------------------------------------------------------------ 字数 */

static void count_case(const char *name, const WCHAR *s, int cjk, int words,
                       int chars, int charsNoSpace, int lines)
{
  TT_COUNTS c;
  TT_CountText(s, (int)wcslen(s), &c);
  g_case = name;
  expect_int("cjk", c.cjk, cjk);
  expect_int("words", c.words, words);
  expect_int("wordsTotal", c.wordsTotal, cjk + words);
  expect_int("chars", c.chars, chars);
  expect_int("charsNoSpace", c.charsNoSpace, charsNoSpace);
  expect_int("lines", c.lines, lines);
}

static void TestCount(void)
{
  count_case("count-空", L"", 0, 0, 0, 0, 0);
  count_case("count-英文", L"Hello world", 0, 2, 11, 10, 1);
  count_case("count-中英混排", L"使用Go语言 v2", 4, 2, 9, 8, 1);
  count_case("count-撇号连字符", L"don't well-known -x- a-", 0, 4, 23, 20, 1);
  count_case("count-数字小数千分位", L"3.14 1,000 x.y", 0, 4, 14, 12, 1);
  count_case("count-CRLF", L"ab\r\ncd\r\n", 0, 2, 4, 4, 2);
  count_case("count-混合换行", L"a\rb\nc\r\n\r\nd", 0, 4, 4, 4, 5);
  count_case("count-只有换行", L"\r\n", 0, 0, 0, 0, 1);
  count_case("count-emoji代理对", L"a\U0001F600b", 0, 2, 3, 3, 1);
  count_case("count-扩展B汉字", L"\U00020000\U00020001", 2, 0, 2, 2, 1);
  count_case("count-假名谚文", L"ひらがなカタカナ한국어", 11, 0, 11, 11, 1);
  count_case("count-中文标点不计字", L"你好，世界！", 4, 0, 6, 6, 1);
  count_case("count-全角空格", L"中\x3000文", 2, 0, 3, 2, 1);
  count_case("count-tab", L"a\tb", 0, 2, 3, 2, 1);
  count_case("count-带重音", L"café naïve", 0, 2, 10, 9, 1);

  /* len 为 0 时不读缓冲区 */
  {
    TT_COUNTS c;
    TT_CountText(NULL, 0, &c);
    g_case = "count-NULL";
    expect_int("lines", c.lines, 0);
  }
}

/* ------------------------------------------------------------------ 数字 */

static void num_case(const char *name, const WCHAR *s, int count, double sum,
                     double mn, double mx)
{
  TT_NUMSTATS n;
  TT_NumberStats(s, (int)wcslen(s), &n);
  g_case = name;
  expect_dbl("count", n.count, count);
  expect_dbl("sum", n.sum, sum);
  if (count > 0) {
    expect_dbl("avg", n.avg, sum / count);
    expect_dbl("min", n.min, mn);
    expect_dbl("max", n.max, mx);
  } else {
    expect_dbl("avg", n.avg, 0);
  }
}

static void TestNumbers(void)
{
  num_case("num-空", L"", 0, 0, 0, 0);
  num_case("num-无数字", L"hello 世界", 0, 0, 0, 0);
  num_case("num-基本", L"1 2 3", 3, 6, 1, 3);
  num_case("num-负数小数", L"-1.5, 2.25 和 -3", 3, -2.25, -3, 2.25);
  num_case("num-千分位", L"1,234,567 加 1,000", 2, 1235567, 1000, 1234567);
  num_case("num-非法千分位", L"1,23", 2, 24, 1, 23);
  num_case("num-千分位后多位", L"1,2345", 2, 2346, 1, 2345);
  num_case("num-首段超3位", L"1234,567", 2, 1801, 567, 1234);
  num_case("num-标识符内不算", L"abc123 x 12 a1b2", 1, 12, 12, 12);
  num_case("num-后缀不算", L"12px 0x1F 3rd 7", 1, 7, 7, 7);
  num_case("num-减号不是负号", L"5-3 a-2", 3, 10, 2, 5);
  num_case("num-版本号整体跳过", L"v1.2.3 1.2.3 4", 1, 4, 4, 4);
  num_case("num-中文贴数字", L"共3个，价格12.5元", 2, 15.5, 3, 12.5);
  num_case("num-多行CRLF", L"10\r\n-20\r\n30.5", 3, 20.5, -20, 30.5);
  num_case("num-句末点号", L"总计 42.", 1, 42, 42, 42);
  num_case("num-括号", L"(-7) [8]", 2, 1, -7, 8);
  num_case("num-emoji相邻", L"\U0001F600 5", 1, 5, 5, 5);
}

/* ------------------------------------------------------------------ 命名 */

static int g_mode;
static WCHAR *naming(const WCHAR *s, int len, int *outLen)
{
  return TT_ConvertNaming(s, len, g_mode, outLen);
}

static void name_case(const char *name, const WCHAR *in, const WCHAR *camel,
                      const WCHAR *pascalCase, const WCHAR *snake,
                      const WCHAR *kebab, const WCHAR *constant)
{
  const WCHAR *want[5];
  int m;
  want[0] = camel; want[1] = pascalCase; want[2] = snake;
  want[3] = kebab; want[4] = constant;
  for (m = TT_CASE_CAMEL; m <= TT_CASE_CONSTANT; m++) {
    const WCHAR *w = want[m];
    g_mode = m;
    /* 期望值与输入相同时函数应返回 NULL */
    if (w && wcscmp(w, in) == 0) w = NULL;
    run(naming, name, in, w);
  }
}

static void TestNaming(void)
{
  name_case("name-snake源", L"foo_bar_baz",
            L"fooBarBaz", L"FooBarBaz", L"foo_bar_baz", L"foo-bar-baz", L"FOO_BAR_BAZ");
  name_case("name-camel源", L"fooBarBaz",
            L"fooBarBaz", L"FooBarBaz", L"foo_bar_baz", L"foo-bar-baz", L"FOO_BAR_BAZ");
  name_case("name-缩写", L"HTTPServer",
            L"httpServer", L"HttpServer", L"http_server", L"http-server", L"HTTP_SERVER");
  name_case("name-缩写加数字", L"getHTTPResponse2Code",
            L"getHttpResponse2Code", L"GetHttpResponse2Code",
            L"get_http_response2_code", L"get-http-response2-code",
            L"GET_HTTP_RESPONSE2_CODE");
  name_case("name-常量源", L"MAX_VALUE",
            L"maxValue", L"MaxValue", L"max_value", L"max-value", L"MAX_VALUE");
  name_case("name-kebab源", L"my-css-class",
            L"myCssClass", L"MyCssClass", L"my_css_class", L"my-css-class", L"MY_CSS_CLASS");
  name_case("name-全大写单词", L"ID",
            L"id", L"Id", L"id", L"id", L"ID");
  name_case("name-连续分隔符", L"a__b--c",
            L"aBC", L"ABC", L"a_b_c", L"a-b-c", L"A_B_C");
  name_case("name-首尾下划线保留", L"__init__",
            L"__init__", L"__Init__", L"__init__", L"__init__", L"__INIT__");
  name_case("name-多行多token", L"fooBar, baz_qux\r\nHTTPServer();",
            L"fooBar, bazQux\r\nhttpServer();",
            L"FooBar, BazQux\r\nHttpServer();",
            L"foo_bar, baz_qux\r\nhttp_server();",
            L"foo-bar, baz-qux\r\nhttp-server();",
            L"FOO_BAR, BAZ_QUX\r\nHTTP_SERVER();");
  name_case("name-纯数字不动", L"2026-10-31 v",
            L"2026-10-31 v", L"2026-10-31 V", L"2026-10-31 v",
            L"2026-10-31 v", L"2026-10-31 V");
  name_case("name-中文原样", L"变量 userName 值",
            L"变量 userName 值", L"变量 UserName 值", L"变量 user_name 值",
            L"变量 user-name 值", L"变量 USER_NAME 值");

  g_mode = TT_CASE_SNAKE;
  run(naming, "name-空", L"", NULL);
  {
    int cch = 5;
    WCHAR *p = TT_ConvertNaming(L"ab", 2, 99, &cch);
    g_case = "name-非法mode";
    if (p || cch != 0) fail("非法 mode 应返回 NULL"); else ok();
    TT_Free(p);
  }
}

/* ------------------------------------------------------------------ 时间戳 */

static void e2t_case(const char *name, long long v, BOOL ms, int bias,
                     const WCHAR *want)
{
  WCHAR out[64];
  BOOL r = TT_EpochToText(v, ms, bias, out);
  g_case = name;
  if (!want) {
    if (r) { fail("应失败"); printf("        got "); dumpw(out, (int)wcslen(out)); }
    else ok();
    return;
  }
  if (!r || wcscmp(out, want) != 0) {
    fail("EpochToText 不符");
    printf("        got  "); if (r) dumpw(out, (int)wcslen(out)); else printf("FALSE\n");
    printf("        want "); dumpw(want, (int)wcslen(want));
  } else
    ok();
}

static void t2e_case(const char *name, const WCHAR *s, int bias, BOOL okWant,
                     long long want)
{
  long long v = -12345;
  BOOL r = TT_TextToEpoch(s, (int)wcslen(s), bias, &v);
  g_case = name;
  if (r != okWant) {
    fail(okWant ? "应解析成功" : "应解析失败");
    return;
  }
  if (okWant && v != want) {
    fail("TextToEpoch 不符");
    printf("        got %lld want %lld\n", v, want);
  } else
    ok();
}

static void TestTimestamp(void)
{
  e2t_case("e2t-纪元0", 0, FALSE, 0, L"1970-01-01 00:00:00");
  e2t_case("e2t-纪元0-UTC+8", 0, FALSE, 480, L"1970-01-01 08:00:00");
  e2t_case("e2t-纪元0-UTC-5", 0, FALSE, -300, L"1969-12-31 19:00:00");
  e2t_case("e2t-纪元0-ms", 0, TRUE, 0, L"1970-01-01 00:00:00.000");
  e2t_case("e2t-ms", 1700000000123LL, TRUE, 480, L"2023-11-15 06:13:20.123");
  e2t_case("e2t-秒", 1700000000LL, FALSE, 0, L"2023-11-14 22:13:20");
  e2t_case("e2t-闰日", 951782400LL, FALSE, 0, L"2000-02-29 00:00:00");
  e2t_case("e2t-闰日2024", 1709164800LL, FALSE, 0, L"2024-02-29 00:00:00");
  e2t_case("e2t-负ms", -1LL, TRUE, 0, L"1969-12-31 23:59:59.999");
  e2t_case("e2t-2038", 2147483648LL, FALSE, 0, L"2038-01-19 03:14:08");
  e2t_case("e2t-越界", 300000000000LL, FALSE, 0, NULL);

  t2e_case("t2e-纪元0", L"1970-01-01 00:00:00", 0, TRUE, 0);
  t2e_case("t2e-UTC+8", L"1970-01-01 08:00:00", 480, TRUE, 0);
  t2e_case("t2e-T分隔无秒", L"2023-11-14T22:13", 0, TRUE, 1699999980LL);
  t2e_case("t2e-斜杠", L"2023/11/14 22:13:20", 0, TRUE, 1700000000LL);
  t2e_case("t2e-只有日期", L"2000-02-29", 0, TRUE, 951782400LL);
  t2e_case("t2e-单位数月日", L"2000-2-9", 0, TRUE, 950054400LL);
  t2e_case("t2e-首尾空白与毫秒", L"  2023-11-14 22:13:20.999 \r\n", 0, TRUE, 1700000000LL);
  t2e_case("t2e-非闰年2月29", L"2023-02-29", 0, FALSE, 0);
  t2e_case("t2e-1900非闰", L"1900-02-29", 0, FALSE, 0);
  t2e_case("t2e-混合分隔符", L"2023-11/14", 0, FALSE, 0);
  t2e_case("t2e-月份越界", L"2023-13-01", 0, FALSE, 0);
  t2e_case("t2e-小时越界", L"2023-01-01 24:00", 0, FALSE, 0);
  t2e_case("t2e-尾随垃圾", L"2023-01-01 10:00x", 0, FALSE, 0);
  t2e_case("t2e-空", L"", 0, FALSE, 0);
  t2e_case("t2e-数字", L"1700000000", 0, FALSE, 0);

  /* 往返：任意 bias 下 text → epoch → text 不变 */
  {
    static const int biases[] = { 0, 480, -300, 345, -720, 840 };
    int k;
    g_case = "时间往返";
    for (k = 0; k < 6; k++) {
      WCHAR out[64];
      long long v;
      if (!TT_EpochToText(1709164800LL + 12345, FALSE, biases[k], out) ||
          !TT_TextToEpoch(out, (int)wcslen(out), biases[k], &v) ||
          v != 1709164800LL + 12345) {
        fail("往返不一致");
        printf("        bias=%d\n", biases[k]);
      } else
        ok();
    }
  }

  /* 系统时区版本：结果依赖本机时区，只测格式与往返 */
  {
    int cch, cch2;
    WCHAR *a = TT_ConvertTimestamp(L" 1700000000 ", 12, &cch);
    WCHAR *b;
    g_case = "ConvertTimestamp-秒往返";
    if (!a || cch != 19) {
      fail("10 位秒应转成 19 字符文本");
    } else {
      ok();
      b = TT_ConvertTimestamp(a, cch, &cch2);
      check_out("ConvertTimestamp-秒往返", b, cch2, L"1700000000");
    }
    TT_Free(a);

    a = TT_ConvertTimestamp(L"1700000000123", 13, &cch);
    g_case = "ConvertTimestamp-13位ms";
    if (!a || cch != 23 || a[19] != '.' || wcscmp(a + 20, L"123") != 0) {
      fail("13 位毫秒应转成带 .fff 的文本");
      if (a) { printf("        got "); dumpw(a, cch); }
    } else
      ok();
    TT_Free(a);

    a = TT_ConvertTimestamp(L"170000000", 9, &cch);
    check_out("ConvertTimestamp-9位不认", a, cch, NULL);
    a = TT_ConvertTimestamp(L"abc", 3, &cch);
    check_out("ConvertTimestamp-垃圾", a, cch, NULL);
    a = TT_ConvertTimestamp(L"", 0, &cch);
    check_out("ConvertTimestamp-空", a, cch, NULL);
  }
}

/* ------------------------------------------------------------------ 中英空格 */

static void TestCjkSpacing(void)
{
  run(TT_CjkSpacing, "sp-Go", L"使用Go语言", L"使用 Go 语言");
  run(TT_CjkSpacing, "sp-数字", L"共3个", L"共 3 个");
  run(TT_CjkSpacing, "sp-中文标点不加", L"中文，English", NULL);
  run(TT_CjkSpacing, "sp-全角字母不加", L"中文Ａ", NULL);
  run(TT_CjkSpacing, "sp-已有空格", L"使用 Go 语言", NULL);
  run(TT_CjkSpacing, "sp-一边已有", L"使用 Go语言", L"使用 Go 语言");
  run(TT_CjkSpacing, "sp-空", L"", NULL);
  run(TT_CjkSpacing, "sp-纯英文", L"hello world", NULL);
  run(TT_CjkSpacing, "sp-假名谚文", L"カタカナABC한국어1", L"カタカナ ABC 한국어 1");
  run(TT_CjkSpacing, "sp-扩展B代理对", L"\U00020000x", L"\U00020000 x");
  run(TT_CjkSpacing, "sp-emoji不算", L"\U0001F600x中", L"\U0001F600x 中");
  run(TT_CjkSpacing, "sp-代码内不动", L"运行`npm安装`即可a",
      L"运行`npm安装`即可 a");
  run(TT_CjkSpacing, "sp-代码边界", L"用`go`写", NULL);
  run(TT_CjkSpacing, "sp-未闭合反引号照常", L"运行`npm安装\n下一行", L"运行`npm 安装\n下一行");
  run(TT_CjkSpacing, "sp-反引号不跨行", L"a`中b\nc`中", L"a`中 b\nc`中");
  run(TT_CjkSpacing, "sp-URL内不动", L"访问https://例子.cn/路径a文档",
      L"访问 https://例子.cn/路径a文档");
  run(TT_CjkSpacing, "sp-URL后", L"见http://x.cn 和Go", L"见 http://x.cn 和 Go");
  run(TT_CjkSpacing, "sp-CRLF", L"第1行\r\n第2行", L"第 1 行\r\n第 2 行");
  run_idem(TT_CjkSpacing, "sp-幂等1", L"使用Go语言和Rust写了3个CLI工具");
  run_idem(TT_CjkSpacing, "sp-幂等2", L"运行`npm安装`即可a，访问https://x.cn/中b");
}

/* ------------------------------------------------------------------ 标点 */

static void TestPunct(void)
{
  run(TT_PunctToChinese, "zh-基本", L"你好, 世界! 好吗?",
      L"你好，世界！好吗？");
  run(TT_PunctToChinese, "zh-前面是英文不转", L"Hello, world. 你好", NULL);
  run(TT_PunctToChinese, "zh-句号", L"这是一句话. 下一句.", L"这是一句话。下一句。");
  run(TT_PunctToChinese, "zh-小数点", L"圆周率3.14", NULL);
  run(TT_PunctToChinese, "zh-省略号", L"等等...", NULL);
  run(TT_PunctToChinese, "zh-文件扩展名", L"文件.txt", NULL);
  run(TT_PunctToChinese, "zh-括号配对", L"中文(说明)结束", L"中文（说明）结束");
  run(TT_PunctToChinese, "zh-英文括号不转", L"call(中文)", NULL);
  run(TT_PunctToChinese, "zh-冒号与时间", L"时间: 12:30", L"时间：12:30");
  run(TT_PunctToChinese, "zh-空格后", L"中文 , 好", L"中文 ，好");
  run(TT_PunctToChinese, "zh-两个空格不删", L"中文,  好", L"中文，  好");
  run(TT_PunctToChinese, "zh-连续标点", L"什么?!", L"什么？！");
  run(TT_PunctToChinese, "zh-代码内不动", L"代码`中文, 好`中文,",
      L"代码`中文, 好`中文，");
  run(TT_PunctToChinese, "zh-URL不动", L"见https://a.cn/中文?q=1",
      NULL);
  run(TT_PunctToChinese, "zh-不跨行", L"中文\n, abc", NULL);
  run(TT_PunctToChinese, "zh-分号", L"甲; 乙", L"甲；乙");
  run(TT_PunctToChinese, "zh-空", L"", NULL);

  run(TT_PunctToEnglish, "en-基本", L"你好，世界！",
      L"你好, 世界!");
  run(TT_PunctToEnglish, "en-全部", L"（甲）、乙；丙：丁？“引”‘单’。",
      L"(甲), 乙; 丙: 丁? \"引\"'单'.");
  run(TT_PunctToEnglish, "en-已有空格", L"a，b，\nc。", L"a, b,\nc.");
  run(TT_PunctToEnglish, "en-收尾标点前不加", L"（好，）", L"(好,)");
  run(TT_PunctToEnglish, "en-连续标点", L"什么？！", L"什么?!");
  run(TT_PunctToEnglish, "en-结尾", L"完。", L"完.");
  run(TT_PunctToEnglish, "en-代码内不动", L"`，`，x", L"`，`, x");
  run(TT_PunctToEnglish, "en-无中文标点", L"a, b.", NULL);
  run(TT_PunctToEnglish, "en-emoji后", L"好，\U0001F600", L"好, \U0001F600");
}

/* ------------------------------------------------------------------ 全半角 */

static void TestWidth(void)
{
  run(TT_ToHalfWidth, "half-基本", L"ＡＢＣ１２３！～\x3000ｚ", L"ABC123!~ z");
  run(TT_ToHalfWidth, "half-中文不动", L"中文，句号。", L"中文,句号。");
  run(TT_ToHalfWidth, "half-无变化", L"abc 中文", NULL);
  run(TT_ToHalfWidth, "half-空", L"", NULL);
  run(TT_ToFullWidth, "full-基本", L"AB 1!~", L"ＡＢ\x3000１！～");
  run(TT_ToFullWidth, "full-控制字符不动", L"a\tb\r\nc", L"ａ\tｂ\r\nｃ");
  run(TT_ToFullWidth, "full-中文与emoji不动", L"中\U0001F600", NULL);

  /* 往返 */
  {
    const WCHAR *in = L"Hello, World! 123 ~{}";
    int c1, c2;
    WCHAR *a = TT_ToFullWidth(in, (int)wcslen(in), &c1);
    WCHAR *b = a ? TT_ToHalfWidth(a, c1, &c2) : NULL;
    check_out("width-往返", b, b ? c2 : 0, in);
    TT_Free(a);
  }
}

/* ------------------------------------------------------------------ 简繁 */

static void TestChinese(void)
{
  int cch;
  WCHAR *p = TT_ChineseConvert(L"简体中文", 4, TRUE, &cch);
  g_case = "简繁";
  if (!p) {
    g_skip++;
    printf("  SKIP [简繁] LCMapStringEx 不可用或未转换 (err=%lu)\n",
           GetLastError());
    return;
  }
  check_out("简→繁", p, cch, L"簡體中文");
  p = TT_ChineseConvert(L"簡體中文", 4, FALSE, &cch);
  check_out("繁→简", p, cch, L"简体中文");
  p = TT_ChineseConvert(L"abc", 3, TRUE, &cch);
  check_out("简繁-无变化", p, cch, NULL);
  p = TT_ChineseConvert(L"", 0, TRUE, &cch);
  check_out("简繁-空", p, cch, NULL);
}

/* ------------------------------------------------------------------ main */

int main(void)
{
  printf("文本工具单元测试\n");

  printf(" [字数]\n");     TestCount();
  printf(" [数字]\n");     TestNumbers();
  printf(" [命名]\n");     TestNaming();
  printf(" [时间戳]\n");   TestTimestamp();
  printf(" [中英空格]\n"); TestCjkSpacing();
  printf(" [标点]\n");     TestPunct();
  printf(" [全半角]\n");   TestWidth();
  printf(" [简繁]\n");     TestChinese();

  printf("\n通过 %d 项，失败 %d 项，跳过 %d 项\n", g_pass, g_fail, g_skip);
  return (g_fail == 0) ? 0 : 1;
}
