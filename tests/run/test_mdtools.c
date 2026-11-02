/* Unit tests for MdTools.c (pure logic, no Win32). */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "MdTools.h"

static int g_pass = 0;
static int g_fail = 0;
static const char *g_case = "";

static void fail(const char *what)
{
  g_fail++;
  printf("  FAIL [%s] %s\n", g_case, what);
}

static void ok(void) { g_pass++; }

static void dump(const char *p, size_t cb)
{
  size_t i;
  printf("        |");
  for (i = 0; i < cb; i++) {
    unsigned char c = (unsigned char)p[i];
    if (c == '\r') printf("\\r");
    else if (c == '\n') printf("\\n\n        |");
    else if (c == '\t') printf("\\t");
    else putchar(c);
  }
  printf("|\n");
}

static void expect_str(const char *got, size_t gotLen, const char *want)
{
  if (!want) {
    if (got) { fail("expected NULL"); dump(got, gotLen); } else ok();
    return;
  }
  if (!got) { fail("got NULL"); return; }
  if (gotLen != strlen(want) || memcmp(got, want, gotLen) != 0 || got[gotLen]) {
    fail("output mismatch");
    printf("        got  (%u):", (unsigned)gotLen); dump(got, gotLen);
    printf("        want (%u):", (unsigned)strlen(want)); dump(want, strlen(want));
  } else
    ok();
}

static void expect_int(long got, long want, const char *what)
{
  if (got != want) { fail(what); printf("        got %ld want %ld\n", got, want); }
  else ok();
}

/* ------------------------------------------------------------ width */

static void TestWidth(void)
{
  g_case = "width";
  expect_int(Md_DisplayWidth("abc", 3), 3, "ascii");
  expect_int(Md_DisplayWidth("\xE4\xB8\xAD\xE6\x96\x87", 6), 4, "CJK");
  expect_int(Md_DisplayWidth("\xED\x95\x9C", 3), 2, "Hangul");
  expect_int(Md_DisplayWidth("\xEF\xBC\xA1", 3), 2, "fullwidth A");
  expect_int(Md_DisplayWidth("\xF0\x9F\x98\x80", 4), 2, "emoji 1F600");
  expect_int(Md_DisplayWidth("\xE2\x98\x85", 3), 2, "U+2605");
  expect_int(Md_DisplayWidth("e\xCC\x81", 3), 1, "combining acute");
  expect_int(Md_DisplayWidth("a\xE2\x80\x8B" "b", 5), 2, "ZWSP");
  expect_int(Md_DisplayWidth("\xE2\x9D\xA4\xEF\xB8\x8F", 6), 2, "heart + FE0F");
}

/* ------------------------------------------------------------ tables */

static void table_case(const char *name, const char *in, const char *want)
{
  size_t n = 0;
  char *r;
  g_case = name;
  r = Md_AlignTable(in, strlen(in), &n);
  expect_str(r, n, want);
  Md_Free(r);
}

static void TestTable(void)
{
  table_case("table-basic",
    "a|b\n-|-\n1|22",
    "| a   | b   |\n| --- | --- |\n| 1   | 22  |");

  table_case("table-cjk",
    "| 名字 | x |\n|---|---|\n| 中文标题 | 1 |\n",
    "| 名字     | x   |\n| -------- | --- |\n| 中文标题 | 1   |\n");

  table_case("table-align-markers",
    "|L|C|R|\n|:-|:-:|-:|\n|a|b|c|\n|long|longer|longest|\n",
    "| L    |   C    |       R |\n"
    "| :--- | :----: | ------: |\n"
    "| a    |   b    |       c |\n"
    "| long | longer | longest |\n");

  table_case("table-center-odd",
    "|x|\n|:-:|\n|abcde|\n|ab|\n",
    "|   x   |\n| :---: |\n| abcde |\n|  ab   |\n");

  table_case("table-escaped-pipe",
    "|a|b|\n|-|-|\n|x\\|y|z|\n",
    "| a    | b   |\n| ---- | --- |\n| x\\|y | z   |\n");

  table_case("table-code-span-pipe",
    "|a|b|\n|-|-|\n|`x|y`|z|\n",
    "| a     | b   |\n| ----- | --- |\n| `x|y` | z   |\n");

  table_case("table-ragged",
    "|a|b|c|\n|-|-|-|\n|1|\n|1|2|3|4|\n",
    "| a   | b   | c   |     |\n"
    "| --- | --- | --- | --- |\n"
    "| 1   |     |     |     |\n"
    "| 1   | 2   | 3   | 4   |\n");

  table_case("table-crlf",
    "|a|b|\r\n|-|-|\r\n|1|2|\r\n",
    "| a   | b   |\r\n| --- | --- |\r\n| 1   | 2   |\r\n");

  table_case("table-indent",
    "  |a|\n  |-|\n  |b|",
    "  | a   |\n  | --- |\n  | b   |");

  table_case("table-no-align-row", "|a|b|\n|1|2|\n", NULL);
  table_case("table-one-line", "|a|b|", NULL);
  table_case("table-empty-cell-ok",
    "|a||\n|-|-|\n",
    "| a   |     |\n| --- | --- |\n");
}

static void TestFindTable(void)
{
  const char *t = "intro\n\n|a|b|\n|-|-|\n|1|2|\n\nafter | x\n";
  size_t st = 99, en = 99, caret;
  g_case = "find-table";

  caret = (size_t)(strstr(t, "|1|") - t) + 2;
  if (Md_FindTableBlock(t, strlen(t), caret, &st, &en)) {
    ok();
    expect_int((long)st, (long)(strstr(t, "|a|") - t), "start");
    expect_int((long)en, (long)(strstr(t, "|1|2|") - t + 5), "end");
  } else fail("not found in body");

  caret = (size_t)(strstr(t, "|a|") - t);
  expect_int(Md_FindTableBlock(t, strlen(t), caret, &st, &en), 1, "header line");
  expect_int(Md_FindTableBlock(t, strlen(t), 2, &st, &en), 0, "prose line");
  caret = (size_t)(strstr(t, "after") - t);
  expect_int(Md_FindTableBlock(t, strlen(t), caret, &st, &en), 0, "lone pipe line");

  {
    const char *u = "|a|b|\r\n|-|-|\r\n|1|2|";
    expect_int(Md_FindTableBlock(u, strlen(u), strlen(u), &st, &en), 1, "caret at EOF");
    expect_int((long)st, 0, "crlf start");
    expect_int((long)en, (long)strlen(u), "crlf end");
  }
}

static void csv_case(const char *name, const char *in, char delim, const char *want)
{
  size_t n = 0;
  char *r;
  g_case = name;
  r = Md_CsvToTable(in, strlen(in), delim, &n);
  expect_str(r, n, want);
  Md_Free(r);
}

static void TestCsv(void)
{
  csv_case("csv-basic", "name,age\nBob,30\n", 0,
    "| name | age |\n| ---- | --- |\n| Bob  | 30  |\n");

  csv_case("csv-quotes",
    "a,b\n\"x, y\",\"say \"\"hi\"\"\"\n\"line1\nline2\",p|q\n", 0,
    "| a              | b        |\n"
    "| -------------- | -------- |\n"
    "| x, y           | say \"hi\" |\n"
    "| line1<br>line2 | p\\|q     |\n");

  csv_case("tsv-auto", "k\tv\n1\t2,3\n", 0,
    "| k   | v   |\n| --- | --- |\n| 1   | 2,3 |\n");

  csv_case("csv-semicolon-auto", "a;b;c\n1,5;2;3", 0,
    "| a   | b   | c   |\n| --- | --- | --- |\n| 1,5 | 2   | 3   |");

  csv_case("csv-explicit-delim", "a;b\n1;2\n", ',',
    "| a;b |\n| --- |\n| 1;2 |\n");

  csv_case("csv-crlf-ragged", "h1,h2\r\nonly\r\n", 0,
    "| h1   | h2  |\r\n| ---- | --- |\r\n| only |     |\r\n");

  csv_case("csv-cjk", "名,值\n中文,1\n", 0,
    "| 名   | 值  |\n| ---- | --- |\n| 中文 | 1   |\n");

  csv_case("csv-empty", "", 0, NULL);
}

/* ------------------------------------------------------------ lists */

static void list_case(const char *line, int wantKind, const char *wantPrefix,
                      long wantMarkerLen)
{
  char buf[64];
  int k;
  g_case = line;
  k = Md_ListContinuation(line, strlen(line), buf, sizeof(buf));
  expect_int(k, wantKind, "kind");
  if (wantKind == MD_LIST_CONTINUE) {
    if (strcmp(buf, wantPrefix) != 0) {
      fail("prefix");
      printf("        got <%s> want <%s>\n", buf, wantPrefix);
    } else ok();
  }
  if (wantMarkerLen >= 0)
    expect_int((long)Md_ListMarkerLen(line, strlen(line)), wantMarkerLen, "marker len");
}

static void TestList(void)
{
  list_case("- item", MD_LIST_CONTINUE, "- ", 2);
  list_case("* item", MD_LIST_CONTINUE, "* ", 2);
  list_case("+ item", MD_LIST_CONTINUE, "+ ", 2);
  list_case("-   wide", MD_LIST_CONTINUE, "-   ", 4);
  list_case("  - nested", MD_LIST_CONTINUE, "  - ", 4);
  list_case("\t\t* tabbed", MD_LIST_CONTINUE, "\t\t* ", 4);
  list_case("- item\r\n", MD_LIST_CONTINUE, "- ", 2);
  list_case("1. one", MD_LIST_CONTINUE, "2. ", 3);
  list_case("9) nine", MD_LIST_CONTINUE, "10) ", 3);
  list_case("   41. x", MD_LIST_CONTINUE, "   42. ", 7);
  list_case("- [ ] todo", MD_LIST_CONTINUE, "- [ ] ", 6);
  list_case("* [x] done", MD_LIST_CONTINUE, "* [ ] ", 6);
  list_case("- [X] Done", MD_LIST_CONTINUE, "- [ ] ", 6);
  list_case("1. [ ] t", MD_LIST_CONTINUE, "2. [ ] ", 7);
  list_case("> quote", MD_LIST_CONTINUE, "> ", 2);
  list_case("> - item", MD_LIST_CONTINUE, "> - ", 4);
  list_case("> > deep", MD_LIST_CONTINUE, "> > ", 4);
  list_case(">  1. x", MD_LIST_CONTINUE, ">  2. ", 6);

  list_case("- ", MD_LIST_EXIT, NULL, 2);
  list_case("  -   ", MD_LIST_EXIT, NULL, 6);
  list_case("3. ", MD_LIST_EXIT, NULL, 3);
  list_case("- [ ] ", MD_LIST_EXIT, NULL, 6);
  list_case("- [x]", MD_LIST_EXIT, NULL, 5);
  list_case("> ", MD_LIST_EXIT, NULL, 2);
  list_case(">", MD_LIST_EXIT, NULL, 1);
  list_case("> - ", MD_LIST_EXIT, NULL, 4);

  list_case("-foo", MD_LIST_NONE, NULL, 0);
  list_case("**bold**", MD_LIST_NONE, NULL, 0);
  list_case("---", MD_LIST_NONE, NULL, 0);
  list_case("* * *", MD_LIST_NONE, NULL, 0);
  list_case("- - -", MD_LIST_NONE, NULL, 0);
  list_case("1.5 is", MD_LIST_NONE, NULL, 0);
  list_case("1.", MD_LIST_NONE, NULL, 0);
  list_case("plain text", MD_LIST_NONE, NULL, 0);
  list_case("", MD_LIST_NONE, NULL, 0);
  list_case("-", MD_LIST_NONE, NULL, 0);
  list_case("#1. heading", MD_LIST_NONE, NULL, 0);

  {
    char tiny[3];
    g_case = "list-small-cap";
    expect_int(Md_ListContinuation("- [ ] x", 7, tiny, sizeof(tiny)),
               MD_LIST_NONE, "cap too small");
  }
}

/* ------------------------------------------------------------ headings */

typedef struct { int n; int line[16]; int level[16]; char text[16][64]; } HCOLL;

static void hcb(void *ud, int line, int level, const char *text, size_t n)
{
  HCOLL *h = (HCOLL *)ud;
  if (h->n >= 16 || n >= 64) return;
  h->line[h->n] = line;
  h->level[h->n] = level;
  memcpy(h->text[h->n], text, n);
  h->text[h->n][n] = '\0';
  h->n++;
}

static void TestHeadings(void)
{
  const char *doc =
    "# Title\n"              /* 0 */
    "```\n"                  /* 1 */
    "# in fence\n"           /* 2 */
    "```js\n"                /* 3: shorter-or-equal run closes */
    "    # not heading\n"    /* 4 */
    "   ## Title ##   \n"    /* 5 */
    "#nospace\n"             /* 6 */
    "####### seven\n"        /* 7 */
    "###### six\r\n"         /* 8 */
    "~~~~\n"                 /* 9 */
    "# x\n"                  /* 10 */
    "~~~\n"                  /* 11: shorter, does not close */
    "~~~~~\n"                /* 12 */
    "\n"                     /* 13 */
    "## C# ##\n"             /* 14 */
    "##\ttab\n"              /* 15 */
    "#\r\n"                  /* 16 */
    "### a#\n";              /* 17 */
  HCOLL h;
  memset(&h, 0, sizeof(h));
  g_case = "headings";
  Md_ScanHeadings(doc, strlen(doc), hcb, &h);
  expect_int(h.n, 7, "count");
  if (h.n == 7) {
    expect_int(h.line[0], 0, "l0");  expect_int(h.level[0], 1, "v0");
    expect_str(h.text[0], strlen(h.text[0]), "Title");
    expect_int(h.line[1], 5, "l1");  expect_int(h.level[1], 2, "v1");
    expect_str(h.text[1], strlen(h.text[1]), "Title");
    expect_int(h.line[2], 8, "l2");  expect_int(h.level[2], 6, "v2");
    expect_str(h.text[2], strlen(h.text[2]), "six");
    expect_int(h.line[3], 14, "l3");
    expect_str(h.text[3], strlen(h.text[3]), "C#");
    expect_int(h.line[4], 15, "l4");
    expect_str(h.text[4], strlen(h.text[4]), "tab");
    expect_int(h.line[5], 16, "l5");
    expect_str(h.text[5], strlen(h.text[5]), "");
    expect_int(h.line[6], 17, "l6");
    expect_str(h.text[6], strlen(h.text[6]), "a#");
  }
}

static void plain_case(const char *in, const char *want)
{
  char buf[128];
  size_t n;
  g_case = in;
  n = Md_HeadingPlainText(in, strlen(in), buf, sizeof(buf));
  expect_str(buf, n, want);
}

static void TestPlain(void)
{
  plain_case("Hello **World**", "Hello World");
  plain_case("*em* and _em_ and ~~del~~", "em and em and del");
  plain_case("Use `a*b` here", "Use a*b here");
  plain_case("See [the docs](http://x.y/(z)) now", "See the docs now");
  plain_case("![alt *text*](img.png) pic", "alt text pic");
  plain_case("[**bold link**](u)", "bold link");
  plain_case("a \\* b \\_c\\_", "a * b _c_");
  plain_case("snake_case_name", "snake_case_name");
  plain_case("2 * 3", "2 * 3");
  plain_case("[not a link]", "[not a link]");
  plain_case("中文 **粗体**", "中文 粗体");
  {
    char small[5];
    size_t n;
    g_case = "plain-truncate-utf8";
    n = Md_HeadingPlainText("ab\xE4\xB8\xAD", 5, small, sizeof(small));
    expect_str(small, n, "ab");
  }
}

/* ------------------------------------------------------------ slugs */

static void TestSlug(void)
{
  MD_SLUGCTX ctx;
  char buf[64];
  size_t n;
  int i;
  static const struct { const char *in, *want; } cases[] = {
    { "Hello World!", "hello-world" },
    { "中文 标题", "中文-标题" },
    { "API v2.0", "api-v20" },
    { "Hello World", "hello-world-1" },
    { "Hello World", "hello-world-2" },
    { "hello-world-1", "hello-world-1-1" },
    { "snake_case & co.", "snake_case--co" },
    { "  Lead", "--lead" },
    { "C++ / C#", "c--c" },
    { "中文，标点！", "中文标点" },
    { "Ünïcode ÀB", "ünïcode-àb" },
    { "", "" },
    { "", "-1" },
  };
  Md_SlugInit(&ctx);
  for (i = 0; i < (int)(sizeof(cases)/sizeof(cases[0])); i++) {
    g_case = cases[i].in;
    n = Md_Slug(&ctx, cases[i].in, strlen(cases[i].in), buf, sizeof(buf));
    expect_str(buf, n, cases[i].want);
  }
  Md_SlugFree(&ctx);

  /* dynamic: many duplicates, no fixed limit */
  Md_SlugInit(&ctx);
  for (i = 0; i < 2000; i++)
    n = Md_Slug(&ctx, "dup", 3, buf, sizeof(buf));
  g_case = "slug-2000-dups";
  expect_str(buf, n, "dup-1999");
  Md_SlugFree(&ctx);

  g_case = "slug-no-ctx";
  n = Md_Slug(NULL, "A B", 3, buf, sizeof(buf));
  expect_str(buf, n, "a-b");
}

/* ------------------------------------------------------------ TOC */

static void TestToc(void)
{
  size_t n, st, en;
  char *r;
  const char *doc =
    "## Intro\n"
    "### Detail *one*\n"
    "## Intro\n"
    "```\n# code\n```\n"
    "#### [Link](u) `x`\n";

  g_case = "toc-nesting";
  r = Md_BuildToc(doc, strlen(doc), &n);
  expect_str(r, n,
    "<!-- TOC -->\n"
    "- [Intro](#intro)\n"
    "  - [Detail one](#detail-one)\n"
    "- [Intro](#intro-1)\n"
    "    - [Link x](#link-x)\n"
    "<!-- /TOC -->");

  /* regenerate from text that already contains that TOC */
  {
    size_t dl = strlen(doc), tl = n;
    char *doc2 = (char *)malloc(tl + 2 + dl + 1);
    char *r2;
    size_t n2;
    memcpy(doc2, r, tl);
    memcpy(doc2 + tl, "\n\n", 2);
    memcpy(doc2 + tl + 2, doc, dl + 1);

    g_case = "toc-find";
    expect_int(Md_FindTocBlock(doc2, strlen(doc2), &st, &en), 1, "found");
    expect_int((long)st, 0, "start");
    expect_int((long)en, (long)tl, "end");

    g_case = "toc-regenerate";
    r2 = Md_BuildToc(doc2, strlen(doc2), &n2);
    expect_str(r2, n2, r);
    Md_Free(r2);
    free(doc2);
  }
  Md_Free(r);

  {
    /* a heading inside the TOC block is skipped, but still numbered */
    const char *d = "<!-- TOC -->\r\n# A\r\n<!-- /TOC -->\r\n# A\r\n## B\r\n";
    g_case = "toc-heading-inside-block-crlf";
    r = Md_BuildToc(d, strlen(d), &n);
    expect_str(r, n,
      "<!-- TOC -->\r\n- [A](#a-1)\r\n  - [B](#b)\r\n<!-- /TOC -->");
    Md_Free(r);
  }

  {
    const char *d = "```\n<!-- TOC -->\n<!-- /TOC -->\n```\ntext\n";
    g_case = "toc-find-in-fence";
    expect_int(Md_FindTocBlock(d, strlen(d), &st, &en), 0, "ignored in fence");
    g_case = "toc-find-unclosed";
    expect_int(Md_FindTocBlock("<!-- TOC -->\nx\n", 15, &st, &en), 0, "unclosed");
  }

  g_case = "toc-empty";
  r = Md_BuildToc("no headings\n", 12, &n);
  expect_str(r, n, "<!-- TOC -->\n<!-- /TOC -->");
  Md_Free(r);

  g_case = "toc-escape";
  r = Md_BuildToc("# a\\[b\\]\n", 9, &n);
  expect_str(r, n, "<!-- TOC -->\n- [a\\[b\\]](#ab)\n<!-- /TOC -->");
  Md_Free(r);
}

/* ------------------------------------------------------------ CF_HTML */

static long hdr_val(const char *buf, const char *key)
{
  const char *p = strstr(buf, key);
  if (!p) return -1;
  return strtol(p + strlen(key), NULL, 10);
}

static void TestCfHtml(void)
{
  const char *frag = "<p>中文 \xF0\x9F\x98\x80 é</p>";
  size_t n, fl = strlen(frag);
  long sh, eh, sf, ef;
  char *r;

  g_case = "cfhtml";
  r = Md_BuildCfHtml(frag, fl, &n);
  if (!r) { fail("NULL"); return; }
  ok();
  expect_int((long)strlen(r), (long)n, "length");
  if (strncmp(r, "Version:0.9\r\nStartHTML:0000000", 30) != 0) fail("header prefix");
  else ok();

  sh = hdr_val(r, "StartHTML:");
  eh = hdr_val(r, "EndHTML:");
  sf = hdr_val(r, "StartFragment:");
  ef = hdr_val(r, "EndFragment:");

  if (strstr(r, "StartHTML:") && strstr(r, "StartHTML:")[10 + 10] == '\r') ok();
  else fail("StartHTML not 10 digits");

  expect_int(sh, 105, "StartHTML = header length");
  if (sh >= 0 && strncmp(r + sh, "<html>", 6) == 0) ok(); else fail("StartHTML target");
  if (sf >= 0 && sf >= 20 && strncmp(r + sf - 20, "<!--StartFragment-->", 20) == 0) ok();
  else fail("StartFragment target");
  if (sf >= 0 && (size_t)sf + fl <= n && memcmp(r + sf, frag, fl) == 0) ok();
  else fail("fragment bytes");
  expect_int(ef - sf, (long)fl, "fragment byte length");
  if (ef >= 0 && strncmp(r + ef, "<!--EndFragment-->", 18) == 0) ok();
  else fail("EndFragment target");
  expect_int(eh, (long)n, "EndHTML = total length");
  if (eh >= 14 && strncmp(r + eh - 14, "</body></html>", 14) == 0) ok();
  else fail("EndHTML target");
  Md_Free(r);

  g_case = "cfhtml-empty";
  r = Md_BuildCfHtml("", 0, &n);
  expect_int(hdr_val(r, "StartFragment:"), hdr_val(r, "EndFragment:"), "empty fragment");
  Md_Free(r);
}

int main(void)
{
  printf("MdTools unit tests\n");
  printf(" [width]\n");    TestWidth();
  printf(" [table]\n");    TestTable();
  printf(" [find]\n");     TestFindTable();
  printf(" [csv]\n");      TestCsv();
  printf(" [list]\n");     TestList();
  printf(" [headings]\n"); TestHeadings();
  printf(" [plain]\n");    TestPlain();
  printf(" [slug]\n");     TestSlug();
  printf(" [toc]\n");      TestToc();
  printf(" [cfhtml]\n");   TestCfHtml();
  printf("\npassed %d, failed %d\n", g_pass, g_fail);
  return g_fail == 0 ? 0 : 1;
}
