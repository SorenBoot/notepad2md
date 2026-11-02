/* Unit tests for src/Encoding.c (encoding detection). */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Encoding.h"

static int g_pass = 0;
static int g_fail = 0;
static const char *g_case = "";

static void fail(const char *what)
{
  g_fail++;
  printf("  FAIL [%s] %s\n", g_case, what);
}

static void ok(void)
{
  g_pass++;
}

#define CHECK(cond) do { if (cond) ok(); else fail(#cond); } while (0)

static BYTE g_buf[64 * 1024];

static size_t Enc(UINT cp, LPCWSTR w)
{
  int n = WideCharToMultiByte(cp, 0, w, -1, (LPSTR)g_buf, (int)sizeof(g_buf), NULL, NULL);
  return n > 0 ? (size_t)(n - 1) : 0;
}

static size_t Utf16(LPCWSTR w, BOOL be, BOOL bom)
{
  size_t n = 0, i, cch = wcslen(w);
  if (bom) { g_buf[n++] = be ? 0xFE : 0xFF; g_buf[n++] = be ? 0xFF : 0xFE; }
  for (i = 0; i < cch; i++) {
    BYTE lo = (BYTE)(w[i] & 0xFF), hi = (BYTE)(w[i] >> 8);
    g_buf[n++] = be ? hi : lo;
    g_buf[n++] = be ? lo : hi;
  }
  return n;
}

static size_t Utf32(LPCWSTR w, BOOL be, BOOL bom)
{
  size_t n = 0, i, cch = wcslen(w);
  if (bom) {
    if (be) { g_buf[0] = 0; g_buf[1] = 0; g_buf[2] = 0xFE; g_buf[3] = 0xFF; }
    else    { g_buf[0] = 0xFF; g_buf[1] = 0xFE; g_buf[2] = 0; g_buf[3] = 0; }
    n = 4;
  }
  for (i = 0; i < cch; i++) {
    UINT c = w[i];
    int k;
    if (c >= 0xD800 && c <= 0xDBFF && i + 1 < cch) {
      c = 0x10000 + ((c - 0xD800) << 10) + (w[i + 1] - 0xDC00);
      i++;
    }
    for (k = 0; k < 4; k++)
      g_buf[n++] = be ? (BYTE)(c >> (8 * (3 - k))) : (BYTE)(c >> (8 * k));
  }
  return n;
}

/* Detects g_buf[0..n) and checks kind + code page; prints one table row. */
static void Expect(const char *name, size_t n, ENC_KIND kind, UINT cp, UINT cpAlt)
{
  ENC_RESULT r;
  int good;
  g_case = name;
  Enc_Detect(g_buf, n, &r);
  good = r.kind == kind && (r.codePage == cp || (cpAlt && r.codePage == cpAlt));
  printf("  %-34s %-14ls conf=%3d bom=%d ascii=%d %s\n", name, Enc_KindName(&r),
         r.confidence, r.hasBom, r.pureAscii, good ? "ok" : "<-- WRONG");
  if (good) ok(); else fail("unexpected encoding");
}

static void TestBoms(void)
{
  size_t n;
  n = Utf32(L"\xFEFFhello", FALSE, FALSE); Expect("BOM UTF-32LE", n, ENC_KIND_UTF32LE, 12000, 0);
  n = Utf32(L"hello", TRUE, TRUE);         Expect("BOM UTF-32BE", n, ENC_KIND_UTF32BE, 12001, 0);
  n = Utf16(L"hello", FALSE, TRUE);        Expect("BOM UTF-16LE", n, ENC_KIND_UTF16LE, 1200, 0);
  n = Utf16(L"hello", TRUE, TRUE);         Expect("BOM UTF-16BE", n, ENC_KIND_UTF16BE, 1201, 0);
  n = Enc(65001, L"\xFEFFhello");          Expect("BOM UTF-8", n, ENC_KIND_UTF8, 65001, 0);
  {
    ENC_RESULT r;
    Enc_Detect(g_buf, n, &r);
    g_case = "BOM UTF-8 fields";
    CHECK(r.hasBom && r.bomLen == 3 && r.confidence == 100);
  }
}

static void TestNoBomUnicode(void)
{
  static const WCHAR en[] = L"Hello world, this is plain English text.\r\n";
  static const WCHAR zh[] = L"中文测试文本，这是一个简单的例子。\r\n";
  size_t n;
  n = Utf16(en, FALSE, FALSE); Expect("UTF-16LE no BOM, English", n, ENC_KIND_UTF16LE, 1200, 0);
  n = Utf16(en, TRUE, FALSE);  Expect("UTF-16BE no BOM, English", n, ENC_KIND_UTF16BE, 1201, 0);
  n = Utf16(L"中文测试 mixed with English text 中文\r\n", FALSE, FALSE);
  Expect("UTF-16LE no BOM, Chinese+ASCII", n, ENC_KIND_UTF16LE, 1200, 0);
  n = Utf16(L"这是 a test 文本 for UTF-16BE detection\r\n", TRUE, FALSE);
  Expect("UTF-16BE no BOM, Chinese+ASCII", n, ENC_KIND_UTF16BE, 1201, 0);
  n = Utf32(en, FALSE, FALSE); Expect("UTF-32LE no BOM", n, ENC_KIND_UTF32LE, 12000, 0);
  n = Utf32(zh, TRUE, FALSE);  Expect("UTF-32BE no BOM, Chinese", n, ENC_KIND_UTF32BE, 12001, 0);
}

static void TestBinaryAscii(void)
{
  size_t i, n;
  srand(1);
  for (i = 0; i < 4096; i++)
    g_buf[i] = (BYTE)(rand() & 0xFF);
  Expect("random binary blob", 4096, ENC_KIND_BINARY, 0, 0);

  n = Enc(65001, L"Some text with one stray NUL here, then more ordinary text follows.");
  g_buf[20] = 0;
  Expect("text with one stray NUL", n, ENC_KIND_BINARY, 0, 0);

  for (i = 0; i < 400; i++)
    g_buf[i] = (BYTE)(i % 3 == 0 ? 0x01 : 'a');
  Expect("control-heavy, no NUL", 400, ENC_KIND_BINARY, 0, 0);

  n = Enc(65001, L"# Title\r\n\tplain ascii \x1B[0m text\n");
  Expect("pure ASCII", n, ENC_KIND_UTF8, 65001, 0);
  {
    ENC_RESULT r;
    Enc_Detect(g_buf, n, &r);
    g_case = "pure ASCII fields";
    CHECK(r.pureAscii && r.confidence == 100 && !r.hasBom);
  }
}

static void TestUtf8(void)
{
  static const struct { const char *name; LPCWSTR text; } s[] = {
    { "UTF-8 中文测试", L"中文测试" },
    { "UTF-8 日本語", L"日本語" },
    { "UTF-8 한국어", L"한국어" },
    { "UTF-8 café", L"café" },
    { "UTF-8 Grüße", L"Grüße" },
    { "UTF-8 привет", L"привет" },
    { "UTF-8 emoji", L"\xD83D\xDE00" },
    { "UTF-8 long mixed", L"Markdown 预览 — résumé, привет, 日本語のテキスト。" },
  };
  size_t i;
  for (i = 0; i < sizeof(s) / sizeof(s[0]); i++)
    Expect(s[i].name, Enc(65001, s[i].text), ENC_KIND_UTF8, 65001, 0);
}

static void TestLegacy(void)
{
  static const WCHAR para[] =
    L"中华人民共和国是一个历史悠久的国家，人民勤劳勇敢，创造了灿烂的文化。"
    L"经济发展迅速，社会不断进步，教育、科学和技术都取得了很大的成就。";
  WCHAR big[2048];
  size_t n;

  n = Enc(936, L"目录"); Expect("GBK 目录 (valid as UTF-8)", n, ENC_KIND_CODEPAGE, 936, 54936);
  n = Enc(936, L"中文测试文本，这是一个简单的例子。");
  Expect("GBK sentence", n, ENC_KIND_CODEPAGE, 936, 54936);
  big[0] = 0;
  while (wcslen(big) + wcslen(para) < 1100)
    wcscat(big, para);
  n = Enc(936, big);
  Expect("GBK 2 KB paragraph", n, ENC_KIND_CODEPAGE, 936, 54936);
  {
    g_case = "GBK paragraph size";
    CHECK(n >= 2000);
  }
  n = Enc(936, L"# README\r\n\r\nThis project 用于预览 Markdown 文件。\r\nSee docs/ for 更多说明.\r\n");
  Expect("GBK mixed with ASCII", n, ENC_KIND_CODEPAGE, 936, 54936);

  n = Enc(950, L"中文測試，這是一個繁體的例子。我們來說說。");
  Expect("Big5 sentence", n, ENC_KIND_CODEPAGE, 950, 0);
  n = Enc(932, L"日本語のテキストです。これはテストです。");
  Expect("Shift-JIS sentence", n, ENC_KIND_CODEPAGE, 932, 0);
  n = Enc(949, L"한국어 텍스트입니다. 이것은 테스트입니다.");
  Expect("EUC-KR sentence", n, ENC_KIND_CODEPAGE, 949, 0);

  n = Enc(1251, L"Это простой пример русского текста для проверки кодировки.");
  Expect("Windows-1251 Russian", n, ENC_KIND_CODEPAGE, 1251, 0);
  n = Enc(20866, L"Это простой пример русского текста для проверки кодировки.");
  Expect("KOI8-R Russian", n, ENC_KIND_CODEPAGE, 20866, 0);
  n = Enc(1252, L"Café crème brûlée, naïve façade");
  Expect("Windows-1252 French", n, ENC_KIND_CODEPAGE, 1252, 0);

  n = Enc(54936, L"GB18030 测试：\xD840\xDC00 和表情 \xD83D\xDE00 文本。");
  Expect("GB18030 with U+20000 / emoji", n, ENC_KIND_CODEPAGE, 54936, 0);
}

static void TestHelpers(void)
{
  static const BYTE u8[] = { 'a', 0xE4, 0xB8, 0xAD, 'b', 0xC0, 0x80, 'c' };
  static const BYTE cut[] = { 'a', 0xE4, 0xB8 };
  static const BYTE eol[] = "a\r\nb\nc\rd\r\n\n\r";
  size_t crlf, lf, cr;

  g_case = "Enc_FindInvalidUtf8";
  CHECK(Enc_FindInvalidUtf8(u8, sizeof(u8), 0) == 5);
  CHECK(Enc_FindInvalidUtf8(u8, 5, 0) == -1);
  CHECK(Enc_FindInvalidUtf8(u8, sizeof(u8), 6) == 6);
  CHECK(Enc_FindInvalidUtf8(cut, sizeof(cut), 0) == 1);
  CHECK(Enc_FindInvalidUtf8((const BYTE *)"\xED\xA0\x80", 3, 0) == 0);

  g_case = "Enc_CountEol";
  Enc_CountEol(eol, sizeof(eol) - 1, &crlf, &lf, &cr);
  CHECK(crlf == 2 && lf == 2 && cr == 2);

  g_case = "Enc_ExtensionHonorsTags";
  CHECK(Enc_ExtensionHonorsTags(L"html"));
  CHECK(Enc_ExtensionHonorsTags(L".HTM"));
  CHECK(Enc_ExtensionHonorsTags(L".Py"));
  CHECK(Enc_ExtensionHonorsTags(L"css"));
  CHECK(Enc_ExtensionHonorsTags(L"el"));
  CHECK(!Enc_ExtensionHonorsTags(L".md"));
  CHECK(!Enc_ExtensionHonorsTags(L"txt"));
  CHECK(!Enc_ExtensionHonorsTags(L"log"));
  CHECK(!Enc_ExtensionHonorsTags(L"htmlx"));
  CHECK(!Enc_ExtensionHonorsTags(L""));
  CHECK(!Enc_ExtensionHonorsTags(NULL));

  g_case = "Enc_KindName";
  {
    ENC_RESULT r;
    memset(&r, 0, sizeof(r));
    r.kind = ENC_KIND_CODEPAGE; r.codePage = 866;
    CHECK(wcscmp(Enc_KindName(&r), L"CP866") == 0);
    r.codePage = 20866;
    CHECK(wcscmp(Enc_KindName(&r), L"KOI8-R") == 0);
    r.kind = ENC_KIND_BINARY;
    CHECK(wcscmp(Enc_KindName(&r), L"Binary") == 0);
  }
}

static void TestTiming(void)
{
  size_t n = 20u * 1024u * 1024u, i;
  BYTE *p = (BYTE *)malloc(n);
  LARGE_INTEGER f, a, b;
  ENC_RESULT r;
  if (!p) { fail("malloc 20 MB"); return; }
  for (i = 0; i < n; i++)
    p[i] = (i % 80 == 79) ? '\n' : (BYTE)('a' + i % 26);
  QueryPerformanceFrequency(&f);
  QueryPerformanceCounter(&a);
  Enc_Detect(p, n, &r);
  QueryPerformanceCounter(&b);
  g_case = "20 MB ASCII";
  CHECK(r.kind == ENC_KIND_UTF8 && r.pureAscii);
  printf("  20 MB ASCII: %.1f ms\n", (double)(b.QuadPart - a.QuadPart) * 1000.0 / (double)f.QuadPart);
  free(p);
}

int main(void)
{
  printf("Encoding detection tests\n");
  TestBoms();
  TestNoBomUnicode();
  TestBinaryAscii();
  TestUtf8();
  TestLegacy();
  TestHelpers();
  TestTiming();
  printf("\n%d passed, %d failed\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
