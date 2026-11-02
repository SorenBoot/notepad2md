/* ==========================================================================
   CodecTools.c unit tests. Links the production code directly; needs only
   kernel32/advapi32. Strings are written with \x escapes so the source
   encoding does not matter.
   ========================================================================== */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "CodecTools.h"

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

static void dumpw(const WCHAR *p, int n)
{
  int i;
  printf("        |");
  if (!p) { printf("(null)|\n"); return; }
  for (i = 0; i < n; i++) {
    if (p[i] >= 0x20 && p[i] < 0x7F) putchar((char)p[i]);
    else printf("<%04X>", p[i]);
  }
  printf("| (%d)\n", n);
}

/* Takes ownership of got. The length is read through a pointer because the
   call producing got sets it, and argument evaluation order is unspecified. */
static void eqw(WCHAR *got, const int *pLen, const WCHAR *want, const char *what)
{
  int wl = (int)wcslen(want);
  int gotLen = *pLen;
  if (!got || gotLen != wl || memcmp(got, want, (size_t)wl * sizeof(WCHAR)) != 0 ||
      got[gotLen] != 0) {
    fail(what);
    printf("        got: "); dumpw(got, got ? gotLen : 0);
    printf("        want:"); dumpw(want, wl);
  } else
    ok();
  CT_Free(got);
}

static void eqs(const char *got, const char *want, const char *what)
{
  if (strcmp(got, want) != 0) {
    fail(what);
    printf("        got  %s\n        want %s\n", got, want);
  } else
    ok();
}

static void check(int cond, const char *what)
{
  if (cond) ok(); else fail(what);
}

static void expect_err(WCHAR *got, int err, int want, const char *what)
{
  if (got || err != want) {
    fail(what);
    printf("        got ptr=%p err=%d, want NULL err=%d\n", (void *)got, err, want);
  } else
    ok();
  CT_Free(got);
}

#define L_ZHONGWEN L"\x4E2D\x6587"
#define L_EMOJI    L"\xD83D\xDE00"

/* ------------------------------------------------------------------ URL */

static void TestUrl(void)
{
  int n;
  WCHAR *r;
  const WCHAR *in = L_ZHONGWEN L" a b&c";

  g_case = "url";
  eqw(CT_UrlEncode(in, -1, TRUE, &n), &n,
      L"%E4%B8%AD%E6%96%87%20a%20b%26c", "component");
  eqw(CT_UrlEncode(in, -1, FALSE, &n), &n,
      L"%E4%B8%AD%E6%96%87%20a%20b&c", "full-url keeps &");
  eqw(CT_UrlEncode(L"http://x.com/a b?q=" L_ZHONGWEN L"&r=%41#f", -1, FALSE, &n), &n,
      L"http://x.com/a%20b?q=%E4%B8%AD%E6%96%87&r=%41#f", "full-url keeps reserved and %XX");
  eqw(CT_UrlEncode(L"100%", -1, FALSE, &n), &n, L"100%25", "full-url lone % encoded");
  eqw(CT_UrlEncode(L"a-_.~!*", -1, TRUE, &n), &n, L"a-_.~%21%2A", "component unreserved");
  eqw(CT_UrlEncode(L_EMOJI, -1, TRUE, &n), &n, L"%F0%9F%98%80", "emoji");
  eqw(CT_UrlEncode(L"\xD800x", -1, TRUE, &n), &n, L"%EF%BF%BDx", "lone surrogate -> FFFD");

  eqw(CT_UrlDecode(L"%E4%B8%AD%E6%96%87", -1, FALSE, 936, &n), &n, L_ZHONGWEN, "utf-8");
  eqw(CT_UrlDecode(L"%D6%D0", -1, FALSE, 936, &n), &n, L"\x4E2D", "gbk fallback");
  eqw(CT_UrlDecode(L"%e4%b8%ad", -1, FALSE, 936, &n), &n, L"\x4E2D", "lowercase hex");
  eqw(CT_UrlDecode(L"%F0%9F%98%80", -1, FALSE, 936, &n), &n, L_EMOJI, "emoji");
  eqw(CT_UrlDecode(L"100%25 %zz %4 %", -1, FALSE, 936, &n), &n, L"100% %zz %4 %", "invalid kept");
  eqw(CT_UrlDecode(L"a+b", -1, TRUE, 936, &n), &n, L"a b", "plus as space");
  eqw(CT_UrlDecode(L"a+b", -1, FALSE, 936, &n), &n, L"a+b", "plus kept");
  eqw(CT_UrlDecode(L"%E4%B8%ADx%D6%D0", -1, FALSE, 936, &n), &n, L"\x4E2Dx\x4E2D",
      "independent runs");

  r = CT_UrlEncode(in, -1, TRUE, &n);
  eqw(CT_UrlDecode(r, n, FALSE, 65001, &n), &n, in, "round-trip");
  CT_Free(r);
}

/* ------------------------------------------------------------------ Base64 */

static void TestBase64(void)
{
  int n, err;
  WCHAR *r;

  g_case = "base64";
  eqw(CT_Base64Encode(L_ZHONGWEN, -1, 65001, FALSE, 0, &n), &n, L"5Lit5paH", "utf-8");
  eqw(CT_Base64Encode(L"\x4E2D", -1, 65001, FALSE, 0, &n), &n, L"5Lit", "one char");
  eqw(CT_Base64Encode(L"ab", -1, 65001, FALSE, 0, &n), &n, L"YWI=", "padding");
  eqw(CT_Base64Encode(L"ab", -1, 65001, TRUE, 0, &n), &n, L"YWI", "url-safe no padding");
  eqw(CT_Base64Encode(L"\xFB\xFF", -1, 1252, FALSE, 0, &n), &n, L"+/8=", "std alphabet");
  eqw(CT_Base64Encode(L"\xFB\xFF", -1, 1252, TRUE, 0, &n), &n, L"-_8", "url alphabet");
  eqw(CT_Base64Encode(L_ZHONGWEN, -1, 936, FALSE, 0, &n), &n, L"1tDOxA==", "gbk");
  eqw(CT_Base64Encode(L_ZHONGWEN, -1, 936, TRUE, 0, &n), &n, L"1tDOxA", "gbk url-safe");
  eqw(CT_Base64Decode(L"1tDOxA", -1, 936, &n, &err), &n, L_ZHONGWEN, "gbk missing padding");
  eqw(CT_Base64Encode(L_ZHONGWEN, -1, 1200, FALSE, 0, &n), &n, L"LU6HZQ==", "utf-16le");
  eqw(CT_Base64Encode(L"abcdefghij", -1, 65001, FALSE, 4, &n), &n,
      L"YWJj\r\nZGVm\r\nZ2hp\r\nag==", "wrap");
  eqw(CT_Base64Encode(L"", 0, 65001, FALSE, 0, &n), &n, L"", "empty");

  eqw(CT_Base64Decode(L"5Lit5paH", -1, 936, &n, &err), &n, L_ZHONGWEN, "decode utf-8");
  eqw(CT_Base64Decode(L"5Lit\r\n 5p aH", -1, 936, &n, &err), &n, L_ZHONGWEN, "whitespace");
  eqw(CT_Base64Decode(L"YWI", -1, 936, &n, &err), &n, L"ab", "missing padding");
  eqw(CT_Base64Decode(L"YWI=", -1, 936, &n, &err), &n, L"ab", "with padding");
  eqw(CT_Base64Decode(L"1tDOxA==", -1, 936, &n, &err), &n, L_ZHONGWEN, "gbk prefer");
  eqw(CT_Base64Decode(L"LU6HZQ==", -1, 1200, &n, &err), &n, L_ZHONGWEN, "utf-16 prefer");
  eqw(CT_Base64Decode(L"//4tTodl", -1, 936, &n, &err), &n, L_ZHONGWEN, "utf-16le BOM");
  eqw(CT_Base64Decode(L"77u/5Lit", -1, 936, &n, &err), &n, L"\x4E2D", "utf-8 BOM stripped");

  r = CT_Base64Encode(L"x" L_EMOJI, -1, 65001, TRUE, 0, &n);
  eqw(CT_Base64Decode(r, n, 936, &n, &err), &n, L"x" L_EMOJI, "url-safe round-trip");
  CT_Free(r);

  err = -1; r = CT_Base64Decode(L"5Li*", -1, 936, &n, &err);
  expect_err(r, err, CT_ERR_BAD_BASE64, "bad char");
  err = -1; r = CT_Base64Decode(L"5", -1, 936, &n, &err);
  expect_err(r, err, CT_ERR_BAD_BASE64, "bad length");
  err = -1; r = CT_Base64Decode(L"YW=I", -1, 936, &n, &err);
  expect_err(r, err, CT_ERR_BAD_BASE64, "data after padding");
  err = -1; r = CT_Base64Decode(L"AAEC", -1, 936, &n, &err);
  expect_err(r, err, CT_ERR_BINARY, "binary (NUL)");
  err = -1; r = CT_Base64Decode(L"AQIDBAUG", -1, 936, &n, &err);
  expect_err(r, err, CT_ERR_BINARY, "binary (controls)");
}

/* ------------------------------------------------------------------ \u */

static void TestUnicodeEscape(void)
{
  static const struct { int style; const WCHAR *want; } cases[] = {
    { CT_UESC_JS,      L"a\\u4E2D\\uD83D\\uDE00" },
    { CT_UESC_ES6,     L"a\\u{4E2D}\\u{1F600}" },
    { CT_UESC_PY,      L"a\\u4E2D\\U0001F600" },
    { CT_UESC_HTMLHEX, L"a&#x4E2D;&#x1F600;" },
    { CT_UESC_HTMLDEC, L"a&#20013;&#128512;" },
  };
  const WCHAR *in = L"a\x4E2D" L_EMOJI;
  int i, n;

  g_case = "unicode-escape";
  for (i = 0; i < (int)(sizeof(cases) / sizeof(cases[0])); i++) {
    WCHAR *r = CT_UnicodeEscape(in, -1, cases[i].style, &n);
    WCHAR *copy = r ? (WCHAR *)malloc(((size_t)n + 1) * sizeof(WCHAR)) : NULL;
    if (copy) memcpy(copy, r, ((size_t)n + 1) * sizeof(WCHAR));
    eqw(r, &n, cases[i].want, "escape style");
    eqw(CT_UnicodeUnescape(copy, n, &n), &n, in, "unescape round-trip");
    free(copy);
  }

  eqw(CT_UnicodeUnescape(L"\\u4e2d\\u{1f600}\\U0001F600&#X4E2D;&#20013;", -1, &n), &n,
      L"\x4E2D" L_EMOJI L_EMOJI L"\x4E2D\x4E2D", "mixed");
  eqw(CT_UnicodeUnescape(L"\\uD83D\\uDE00", -1, &n), &n, L_EMOJI, "pair");
  eqw(CT_UnicodeUnescape(L"\\uD83D!", -1, &n), &n, L"\\uD83D!", "lone high kept");
  eqw(CT_UnicodeUnescape(L"\\uDE00", -1, &n), &n, L"\\uDE00", "lone low kept");
  eqw(CT_UnicodeUnescape(L"\\u12 \\u{} \\u{110000} \\U00110000 &#x; &#12 \\x", -1, &n), &n,
      L"\\u12 \\u{} \\u{110000} \\U00110000 &#x; &#12 \\x", "invalid kept");
  eqw(CT_UnicodeUnescape(L"\\\\u4E2D", -1, &n), &n, L"\\\\u4E2D", "escaped backslash");
  eqw(CT_UnicodeUnescape(L"\\u0000", -1, &n), &n, L"\\u0000", "NUL kept");
}

/* ------------------------------------------------------------------ HTML */

static void TestHtml(void)
{
  int n;
  WCHAR *r;
  const WCHAR *in = L"<a href=\"x\">Tom's & " L"\x4E2D" L_EMOJI L"</a>";

  g_case = "html";
  eqw(CT_HtmlEncode(in, -1, FALSE, &n), &n,
      L"&lt;a href=&quot;x&quot;&gt;Tom&#39;s &amp; \x4E2D" L_EMOJI L"&lt;/a&gt;", "basic");
  eqw(CT_HtmlEncode(in, -1, TRUE, &n), &n,
      L"&lt;a href=&quot;x&quot;&gt;Tom&#39;s &amp; &#x4E2D;&#x1F600;&lt;/a&gt;", "non-ascii");

  r = CT_HtmlEncode(in, -1, TRUE, &n);
  eqw(CT_HtmlDecode(r, n, &n), &n, in, "round-trip");
  CT_Free(r);

  eqw(CT_HtmlDecode(L"&nbsp;&mdash;&hellip;&copy;&eacute;&alpha;&Alpha;&euro;&apos;", -1, &n), &n,
      L"\x00A0\x2014\x2026\x00A9\x00E9\x03B1\x0391\x20AC'", "named");
  eqw(CT_HtmlDecode(L"&AElig;&zwnj;&rArr;&rarr;", -1, &n), &n,
      L"\x00C6\x200C\x21D2\x2192", "table ends and case");
  eqw(CT_HtmlDecode(L"&foo; &amp &copy &#xZZ; &;", -1, &n), &n,
      L"&foo; &amp &copy &#xZZ; &;", "unknown kept");
  eqw(CT_HtmlDecode(L"&#x1F600;&#128512;&#150;", -1, &n), &n,
      L_EMOJI L_EMOJI L"\x2013", "numeric + cp1252 C1");
  eqw(CT_HtmlDecode(L"&#xD83D;&#0;", -1, &n), &n, L"&#xD83D;&#0;", "invalid numeric kept");
}

/* Every HTML 4 entity (252) plus apos, generated from Python html.entities.
   Each must decode, which also proves the lookup table is correctly sorted. */
static void TestHtmlAllEntities(void)
{
  static const struct { const char *name; unsigned cp; } ref[] = {
    {"AElig",0x00C6}, {"Aacute",0x00C1}, {"Acirc",0x00C2}, {"Agrave",0x00C0},
    {"Alpha",0x0391}, {"Aring",0x00C5}, {"Atilde",0x00C3}, {"Auml",0x00C4},
    {"Beta",0x0392}, {"Ccedil",0x00C7}, {"Chi",0x03A7}, {"Dagger",0x2021},
    {"Delta",0x0394}, {"ETH",0x00D0}, {"Eacute",0x00C9}, {"Ecirc",0x00CA},
    {"Egrave",0x00C8}, {"Epsilon",0x0395}, {"Eta",0x0397}, {"Euml",0x00CB},
    {"Gamma",0x0393}, {"Iacute",0x00CD}, {"Icirc",0x00CE}, {"Igrave",0x00CC},
    {"Iota",0x0399}, {"Iuml",0x00CF}, {"Kappa",0x039A}, {"Lambda",0x039B},
    {"Mu",0x039C}, {"Ntilde",0x00D1}, {"Nu",0x039D}, {"OElig",0x0152},
    {"Oacute",0x00D3}, {"Ocirc",0x00D4}, {"Ograve",0x00D2}, {"Omega",0x03A9},
    {"Omicron",0x039F}, {"Oslash",0x00D8}, {"Otilde",0x00D5}, {"Ouml",0x00D6},
    {"Phi",0x03A6}, {"Pi",0x03A0}, {"Prime",0x2033}, {"Psi",0x03A8},
    {"Rho",0x03A1}, {"Scaron",0x0160}, {"Sigma",0x03A3}, {"THORN",0x00DE},
    {"Tau",0x03A4}, {"Theta",0x0398}, {"Uacute",0x00DA}, {"Ucirc",0x00DB},
    {"Ugrave",0x00D9}, {"Upsilon",0x03A5}, {"Uuml",0x00DC}, {"Xi",0x039E},
    {"Yacute",0x00DD}, {"Yuml",0x0178}, {"Zeta",0x0396}, {"aacute",0x00E1},
    {"acirc",0x00E2}, {"acute",0x00B4}, {"aelig",0x00E6}, {"agrave",0x00E0},
    {"alefsym",0x2135}, {"alpha",0x03B1}, {"amp",0x0026}, {"and",0x2227},
    {"ang",0x2220}, {"apos",0x0027}, {"aring",0x00E5}, {"asymp",0x2248},
    {"atilde",0x00E3}, {"auml",0x00E4}, {"bdquo",0x201E}, {"beta",0x03B2},
    {"brvbar",0x00A6}, {"bull",0x2022}, {"cap",0x2229}, {"ccedil",0x00E7},
    {"cedil",0x00B8}, {"cent",0x00A2}, {"chi",0x03C7}, {"circ",0x02C6},
    {"clubs",0x2663}, {"cong",0x2245}, {"copy",0x00A9}, {"crarr",0x21B5},
    {"cup",0x222A}, {"curren",0x00A4}, {"dArr",0x21D3}, {"dagger",0x2020},
    {"darr",0x2193}, {"deg",0x00B0}, {"delta",0x03B4}, {"diams",0x2666},
    {"divide",0x00F7}, {"eacute",0x00E9}, {"ecirc",0x00EA}, {"egrave",0x00E8},
    {"empty",0x2205}, {"emsp",0x2003}, {"ensp",0x2002}, {"epsilon",0x03B5},
    {"equiv",0x2261}, {"eta",0x03B7}, {"eth",0x00F0}, {"euml",0x00EB},
    {"euro",0x20AC}, {"exist",0x2203}, {"fnof",0x0192}, {"forall",0x2200},
    {"frac12",0x00BD}, {"frac14",0x00BC}, {"frac34",0x00BE}, {"frasl",0x2044},
    {"gamma",0x03B3}, {"ge",0x2265}, {"gt",0x003E}, {"hArr",0x21D4},
    {"harr",0x2194}, {"hearts",0x2665}, {"hellip",0x2026}, {"iacute",0x00ED},
    {"icirc",0x00EE}, {"iexcl",0x00A1}, {"igrave",0x00EC}, {"image",0x2111},
    {"infin",0x221E}, {"int",0x222B}, {"iota",0x03B9}, {"iquest",0x00BF},
    {"isin",0x2208}, {"iuml",0x00EF}, {"kappa",0x03BA}, {"lArr",0x21D0},
    {"lambda",0x03BB}, {"lang",0x2329}, {"laquo",0x00AB}, {"larr",0x2190},
    {"lceil",0x2308}, {"ldquo",0x201C}, {"le",0x2264}, {"lfloor",0x230A},
    {"lowast",0x2217}, {"loz",0x25CA}, {"lrm",0x200E}, {"lsaquo",0x2039},
    {"lsquo",0x2018}, {"lt",0x003C}, {"macr",0x00AF}, {"mdash",0x2014},
    {"micro",0x00B5}, {"middot",0x00B7}, {"minus",0x2212}, {"mu",0x03BC},
    {"nabla",0x2207}, {"nbsp",0x00A0}, {"ndash",0x2013}, {"ne",0x2260},
    {"ni",0x220B}, {"not",0x00AC}, {"notin",0x2209}, {"nsub",0x2284},
    {"ntilde",0x00F1}, {"nu",0x03BD}, {"oacute",0x00F3}, {"ocirc",0x00F4},
    {"oelig",0x0153}, {"ograve",0x00F2}, {"oline",0x203E}, {"omega",0x03C9},
    {"omicron",0x03BF}, {"oplus",0x2295}, {"or",0x2228}, {"ordf",0x00AA},
    {"ordm",0x00BA}, {"oslash",0x00F8}, {"otilde",0x00F5}, {"otimes",0x2297},
    {"ouml",0x00F6}, {"para",0x00B6}, {"part",0x2202}, {"permil",0x2030},
    {"perp",0x22A5}, {"phi",0x03C6}, {"pi",0x03C0}, {"piv",0x03D6},
    {"plusmn",0x00B1}, {"pound",0x00A3}, {"prime",0x2032}, {"prod",0x220F},
    {"prop",0x221D}, {"psi",0x03C8}, {"quot",0x0022}, {"rArr",0x21D2},
    {"radic",0x221A}, {"rang",0x232A}, {"raquo",0x00BB}, {"rarr",0x2192},
    {"rceil",0x2309}, {"rdquo",0x201D}, {"real",0x211C}, {"reg",0x00AE},
    {"rfloor",0x230B}, {"rho",0x03C1}, {"rlm",0x200F}, {"rsaquo",0x203A},
    {"rsquo",0x2019}, {"sbquo",0x201A}, {"scaron",0x0161}, {"sdot",0x22C5},
    {"sect",0x00A7}, {"shy",0x00AD}, {"sigma",0x03C3}, {"sigmaf",0x03C2},
    {"sim",0x223C}, {"spades",0x2660}, {"sub",0x2282}, {"sube",0x2286},
    {"sum",0x2211}, {"sup",0x2283}, {"sup1",0x00B9}, {"sup2",0x00B2},
    {"sup3",0x00B3}, {"supe",0x2287}, {"szlig",0x00DF}, {"tau",0x03C4},
    {"there4",0x2234}, {"theta",0x03B8}, {"thetasym",0x03D1}, {"thinsp",0x2009},
    {"thorn",0x00FE}, {"tilde",0x02DC}, {"times",0x00D7}, {"trade",0x2122},
    {"uArr",0x21D1}, {"uacute",0x00FA}, {"uarr",0x2191}, {"ucirc",0x00FB},
    {"ugrave",0x00F9}, {"uml",0x00A8}, {"upsih",0x03D2}, {"upsilon",0x03C5},
    {"uuml",0x00FC}, {"weierp",0x2118}, {"xi",0x03BE}, {"yacute",0x00FD},
    {"yen",0x00A5}, {"yuml",0x00FF}, {"zeta",0x03B6}, {"zwj",0x200D},
    {"zwnj",0x200C},
  };
  int i, bad = 0, count = (int)(sizeof(ref) / sizeof(ref[0]));

  g_case = "html-all-entities";
  check(count == 253, "reference has 252 + apos");
  for (i = 0; i < count; i++) {
    WCHAR in[24];
    int k = 0, n = 0;
    const char *p = ref[i].name;
    WCHAR *r;
    in[k++] = '&';
    while (*p) in[k++] = (WCHAR)*p++;
    in[k++] = ';';
    in[k] = 0;
    r = CT_HtmlDecode(in, k, &n);
    if (!r || n != 1 || r[0] != (WCHAR)ref[i].cp) {
      if (bad++ < 5) printf("        &%s; not decoded to U+%04X\n", ref[i].name, ref[i].cp);
    }
    CT_Free(r);
  }
  check(bad == 0, "every named entity decodes");
}

/* ------------------------------------------------------------------ C */

static void TestC(void)
{
  int n;
  WCHAR *r;
  const WCHAR in[] = { 'a', '\\', '"', '\'', '\n', '\r', '\t', 0, 7, 8, 12, 11,
                       1, 'z', 0x7F, 0x1B, 'A', 0, '5', 0x4E2D, 0xD83D, 0xDE00 };
  int inLen = (int)(sizeof(in) / sizeof(in[0]));

  g_case = "c-escape";
  r = CT_CEscape(in, inLen, &n);
  {
    WCHAR *copy = r ? (WCHAR *)malloc(((size_t)n + 1) * sizeof(WCHAR)) : NULL;
    if (copy) memcpy(copy, r, ((size_t)n + 1) * sizeof(WCHAR));
    eqw(r, &n, L"a\\\\\\\"\\'\\n\\r\\t\\0\\a\\b\\f\\v\\x01z\\x7F\\033A\\0005\x4E2D" L_EMOJI,
        "escape");
    r = CT_CUnescape(copy, n, &n);
    check(r && n == inLen && memcmp(r, in, sizeof(in)) == 0, "round-trip with NULs");
    CT_Free(r);
    free(copy);
  }

  eqw(CT_CUnescape(L"\\x41\\101\\u4E2D\\U0001F600\\e\\?", -1, &n), &n,
      L"AA\x4E2D" L_EMOJI L"\x1B?", "forms");
  eqw(CT_CUnescape(L"\\x4G\\1018\\uD83D\\uDE00", -1, &n), &n,
      L"\x0004G" L"A8" L_EMOJI, "short hex, octal max 3, pair");
  eqw(CT_CUnescape(L"\\q \\x \\u12 \\uD800 end\\", -1, &n), &n,
      L"\\q \\x \\u12 \\uD800 end\\", "unknown kept");
}

/* ------------------------------------------------------------------ hex */

static void TestHex(void)
{
  int n, err;
  WCHAR *r;

  g_case = "hex";
  eqw(CT_TextToHex(L"\x4E2D", -1, 65001, TRUE, &n), &n, L"E4 B8 AD", "utf-8");
  eqw(CT_TextToHex(L"\x4E2D", -1, 936, TRUE, &n), &n, L"D6 D0", "gbk");
  eqw(CT_TextToHex(L"\x4E2D", -1, 1200, TRUE, &n), &n, L"2D 4E", "utf-16le");
  eqw(CT_TextToHex(L"\x4E2D", -1, 1201, FALSE, &n), &n, L"4E2D", "utf-16be unspaced");
  eqw(CT_TextToHex(L_EMOJI, -1, 65001, FALSE, &n), &n, L"F09F9880", "emoji utf-8");

  eqw(CT_HexToText(L"E4 B8 AD", -1, 65001, &n, &err), &n, L"\x4E2D", "utf-8");
  eqw(CT_HexToText(L"d6d0", -1, 936, &n, &err), &n, L"\x4E2D", "gbk");
  eqw(CT_HexToText(L"2D 4E", -1, 1200, &n, &err), &n, L"\x4E2D", "utf-16le");
  eqw(CT_HexToText(L"0xE4, 0xB8, 0xAD", -1, 65001, &n, &err), &n, L"\x4E2D", "0x prefix");
  eqw(CT_HexToText(L"\\xE4\\xB8\\xAD", -1, 65001, &n, &err), &n, L"\x4E2D", "\\x prefix");
  eqw(CT_HexToText(L"F0 9F 98 80", -1, 65001, &n, &err), &n, L_EMOJI, "emoji");

  r = CT_TextToHex(L"x" L_ZHONGWEN, -1, 936, TRUE, &n);
  eqw(CT_HexToText(r, n, 936, &n, &err), &n, L"x" L_ZHONGWEN, "round-trip");
  CT_Free(r);

  err = -1; r = CT_HexToText(L"E4 B", -1, 65001, &n, &err);
  expect_err(r, err, CT_ERR_ODD_HEX, "odd");
  err = -1; r = CT_HexToText(L"E4 G0", -1, 65001, &n, &err);
  expect_err(r, err, CT_ERR_BAD_HEX, "bad char");
  err = -1; r = CT_HexToText(L"0x", -1, 65001, &n, &err);
  expect_err(r, err, CT_ERR_BAD_HEX, "bare prefix");
}

/* ------------------------------------------------------------------ char info */

static void TestCharInfo(void)
{
  WCHAR out[128];
  int n;

  g_case = "charinfo";
  n = CT_CharInfo(0x4E2D, 936, out);
  eqw(_wcsdup(out), &n, L"U+4E2D  \x4E2D  UTF-8: E4 B8 AD  GBK: D6 D0", "zhong gbk");
  n = CT_CharInfo(0x4E2D, 950, out);
  eqw(_wcsdup(out), &n, L"U+4E2D  \x4E2D  UTF-8: E4 B8 AD  Big5: A4 A4", "zhong big5");
  n = CT_CharInfo(0x0009, 936, out);
  eqw(_wcsdup(out), &n, L"U+0009  TAB  UTF-8: 09  GBK: 09", "tab");
  n = CT_CharInfo(0x200B, 936, out);
  eqw(_wcsdup(out), &n, L"U+200B  ZWSP  UTF-8: E2 80 8B", "zwsp not in gbk");
  n = CT_CharInfo(0xFEFF, 65001, out);
  eqw(_wcsdup(out), &n, L"U+FEFF  BOM/ZWNBSP  UTF-8: EF BB BF", "bom");
  n = CT_CharInfo(0x00A0, 1252, out);
  eqw(_wcsdup(out), &n, L"U+00A0  NBSP  UTF-8: C2 A0  CP1252: A0", "nbsp cp1252");
  n = CT_CharInfo(0x1F600, 936, out);
  eqw(_wcsdup(out), &n, L"U+1F600  " L_EMOJI L"  UTF-8: F0 9F 98 80", "emoji");
  n = CT_CharInfo(0x1F600, 54936, out);
  eqw(_wcsdup(out), &n, L"U+1F600  " L_EMOJI L"  UTF-8: F0 9F 98 80  GB18030: 94 39 FC 36",
      "emoji gb18030");
  n = CT_CharInfo(0x00E9, 936, out);
  eqw(_wcsdup(out), &n, L"U+00E9  \x00E9  UTF-8: C3 A9  GBK: A8 A6", "e-acute in gbk");
  n = CT_CharInfo(0x0101, 1252, out);
  eqw(_wcsdup(out), &n, L"U+0101  \x0101  UTF-8: C4 81", "no best-fit to 'a'");
}

/* ------------------------------------------------------------------ mojibake */

static void TestMojibake(void)
{
  int n, err;
  UINT w = 0, r = 0;
  WCHAR *res;
  /* "中文" UTF-8 bytes read as GBK; Windows maps AD E6 to PUA U+E15F. */
  const WCHAR *gbkMoji = L"\x6D93\xE15F\x6783";
  /* "ä¸­æ–‡" = "中文" UTF-8 bytes read as cp1252 */
  const WCHAR *latinMoji = L"\x00E4\x00B8\x00AD\x00E6\x2013\x2021";

  g_case = "mojibake";
  eqw(CT_RepairMojibake(gbkMoji, -1, 936, 65001, &n, &err), &n, L_ZHONGWEN, "936->65001");
  eqw(CT_RepairMojibake(latinMoji, -1, 1252, 65001, &n, &err), &n, L_ZHONGWEN, "1252->65001");

  /* The 2-char form "涓枃" lost a byte pair; strict decode refuses it. */
  err = -1; res = CT_RepairMojibake(L"\x6D93\x6783", -1, 936, 65001, &n, &err);
  expect_err(res, err, CT_ERR_INVALID_SEQ, "lossy form refused");
  err = -1; res = CT_RepairMojibake(L"\x4E2D\x0101", -1, 1252, 65001, &n, &err);
  expect_err(res, err, CT_ERR_UNMAPPABLE, "not representable in wrongCP");

  check(CT_SuggestMojibakeRepair(gbkMoji, -1, &w, &r) && w == 936 && r == 65001,
        "suggest 936->65001");
  check(CT_SuggestMojibakeRepair(latinMoji, -1, &w, &r) && w == 1252 && r == 65001,
        "suggest 1252->65001");
  /* "中文测试" as GBK bytes read as UTF-8 is impossible; GBK read as 1252 is. */
  {
    const WCHAR *gbkAsLatin = L"\x00D6\x00D0\x00CE\x00C4\x00B2\x00E2\x00CA\x00D4";
    check(CT_SuggestMojibakeRepair(gbkAsLatin, -1, &w, &r) && w == 1252 && r == 936,
          "suggest 1252->936");
  }
  /* "Привет" as cp1251 bytes read as cp1252 */
  check(CT_SuggestMojibakeRepair(L"\x00CF\x00F0\x00E8\x00E2\x00E5\x00F2", -1, &w, &r) &&
        w == 1252 && r == 1251, "suggest 1252->1251");

  check(!CT_SuggestMojibakeRepair(L"Hello \x4E16\x754C", -1, &w, &r), "normal cjk text");
  check(!CT_SuggestMojibakeRepair(L"Hello world", -1, &w, &r), "ascii");
  check(!CT_SuggestMojibakeRepair(L"caf\x00E9 na\x00EFve r\x00E9sum\x00E9", -1, &w, &r),
        "normal latin text");
  check(!CT_SuggestMojibakeRepair(L"\x4E2D\x6587\x6D4B\x8BD5\xFF0C\x8FD9\x662F\x4E00\x6BB5"
                                  L"\x6B63\x5E38\x7684\x6587\x5B57\x3002", -1, &w, &r),
        "normal chinese sentence");
  check(!CT_SuggestMojibakeRepair(L"\x041F\x0440\x0438\x0432\x0435\x0442", -1, &w, &r),
        "normal cyrillic");
  check(!CT_SuggestMojibakeRepair(L"I " L_EMOJI L" you", -1, &w, &r), "emoji text");
}

/* ------------------------------------------------------------------ normalize */

static void TestNormalize(void)
{
  int n, err;
  WCHAR *r;

  g_case = "normalize";
  err = -1;
  r = CT_Normalize(L"e\x0301", -1, CT_NFC, &n, &err);
  if (!r && err == CT_ERR_UNSUPPORTED) {
    printf("  (NormalizeString unavailable, skipped)\n");
    return;
  }
  eqw(r, &n, L"\x00E9", "NFC");
  eqw(CT_Normalize(L"\x00E9", -1, CT_NFD, &n, &err), &n, L"e\x0301", "NFD");
  eqw(CT_Normalize(L"\xFB01" L"\x2460", -1, CT_NFKC, &n, &err), &n, L"fi1", "NFKC");
  eqw(CT_Normalize(L"\x00C5", -1, CT_NFKD, &n, &err), &n, L"A\x030A", "NFKD");
  eqw(CT_Normalize(L_EMOJI L"\x00E9", -1, CT_NFD, &n, &err), &n, L_EMOJI L"e\x0301", "with pair");
  eqw(CT_Normalize(L"", 0, CT_NFC, &n, &err), &n, L"", "empty");
  err = -1; r = CT_Normalize(L"a", -1, 3, &n, &err);
  expect_err(r, err, CT_ERR_ARG, "bad form");
  err = -1; r = CT_Normalize(L"a\xD800", -1, CT_NFC, &n, &err);
  expect_err(r, err, CT_ERR_INVALID_SEQ, "lone surrogate");
}

/* ------------------------------------------------------------------ digest */

static void TestDigest(void)
{
  char h[65];
  g_case = "digest";
  check(CT_Digest((const BYTE *)"abc", 3, CT_MD5, h), "md5 ok");
  eqs(h, "900150983cd24fb0d6963f7d28e17f72", "md5");
  check(CT_Digest((const BYTE *)"abc", 3, CT_SHA1, h), "sha1 ok");
  eqs(h, "a9993e364706816aba3e25717850c26c9cd0d89d", "sha1");
  check(CT_Digest((const BYTE *)"abc", 3, CT_SHA256, h), "sha256 ok");
  eqs(h, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "sha256");
  check(CT_Digest(NULL, 0, CT_MD5, h), "empty ok");
  eqs(h, "d41d8cd98f00b204e9800998ecf8427e", "md5 empty");
  check(!CT_Digest((const BYTE *)"abc", 3, 99, h) && h[0] == 0, "bad alg");

  check(CT_DigestText(L"abc", -1, 65001, CT_SHA256, h), "text ok");
  eqs(h, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "text sha256");
  /* md5("中文") over UTF-8 and over GBK bytes */
  check(CT_DigestText(L_ZHONGWEN, -1, 65001, CT_MD5, h), "utf-8 ok");
  eqs(h, "a7bac2239fcdcb3a067903d8077c4a07", "md5 utf-8");
  check(CT_DigestText(L_ZHONGWEN, -1, 936, CT_MD5, h), "gbk ok");
  eqs(h, "bcce109775e8e1972e9f5fcda3e12895", "md5 gbk");
}

/* ------------------------------------------------------------------ misc */

static void TestMisc(void)
{
  int n = -1, err = -1;
  WCHAR *r;
  g_case = "misc";
  eqw(CT_UrlEncode(NULL, 0, TRUE, &n), &n, L"", "NULL,0 is empty");
  r = CT_Base64Decode(NULL, 5, 936, &n, &err);
  expect_err(r, err, CT_ERR_ARG, "NULL with len");
  eqw(CT_UnicodeEscape(L"ab\x4E2D" L"cd", 3, CT_UESC_JS, &n), &n, L"ab\\u4E2D", "explicit len");
  err = -1; r = CT_HexToText(L"41", -1, 12345, &n, &err);
  expect_err(r, err, CT_ERR_CODEPAGE, "bad code page");
}

int main(void)
{
  printf("CodecTools unit tests\n");
  printf(" [URL]\n");        TestUrl();
  printf(" [Base64]\n");     TestBase64();
  printf(" [Unicode]\n");    TestUnicodeEscape();
  printf(" [HTML]\n");       TestHtml(); TestHtmlAllEntities();
  printf(" [C]\n");          TestC();
  printf(" [Hex]\n");        TestHex();
  printf(" [CharInfo]\n");   TestCharInfo();
  printf(" [Mojibake]\n");   TestMojibake();
  printf(" [Normalize]\n");  TestNormalize();
  printf(" [Digest]\n");     TestDigest();
  printf(" [Misc]\n");       TestMisc();

  printf("\npassed %d, failed %d\n", g_pass, g_fail);
  return (g_fail == 0) ? 0 : 1;
}
