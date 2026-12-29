/* MdTools: pure-logic Markdown editing helpers. See MdTools.h. */

#include "MdTools.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------ helpers */

typedef struct { char *p; size_t n, cap; int err; } SB;

static int sb_grow(SB *b, size_t extra)
{
  size_t need, cap;
  char *np;
  if (b->err) return 0;
  need = b->n + extra + 1;
  if (need <= b->cap) return 1;
  cap = b->cap ? b->cap : 64;
  while (cap < need) cap *= 2;
  np = (char *)realloc(b->p, cap);
  if (!np) { b->err = 1; return 0; }
  b->p = np;
  b->cap = cap;
  return 1;
}

static void sb_put(SB *b, const char *s, size_t n)
{
  if (n == 0 || !sb_grow(b, n)) return;
  memcpy(b->p + b->n, s, n);
  b->n += n;
}

static void sb_str(SB *b, const char *s) { sb_put(b, s, strlen(s)); }

static void sb_ch(SB *b, char c) { sb_put(b, &c, 1); }

static void sb_rep(SB *b, char c, size_t n)
{
  if (n == 0 || !sb_grow(b, n)) return;
  memset(b->p + b->n, c, n);
  b->n += n;
}

static char *sb_finish(SB *b, size_t *outLen)
{
  if (!sb_grow(b, 0)) {
    free(b->p);
    if (outLen) *outLen = 0;
    return NULL;
  }
  b->p[b->n] = '\0';
  if (outLen) *outLen = b->n;
  return b->p;
}

static int is_ws(char c) { return c == ' ' || c == '\t'; }

static int is_ascii_punct(unsigned char c)
{
  return (c >= 0x21 && c <= 0x2F) || (c >= 0x3A && c <= 0x40) ||
         (c >= 0x5B && c <= 0x60) || (c >= 0x7B && c <= 0x7E);
}

/* EOL style from the first '\n' in the text. */
static const char *detect_eol(const char *s, size_t len)
{
  size_t i;
  for (i = 0; i < len; i++)
    if (s[i] == '\n')
      return (i > 0 && s[i-1] == '\r') ? "\r\n" : "\n";
  return "\n";
}

/* Line [pos, *e) without CR/LF; *next = start of next line (or len). */
static void line_at(const char *s, size_t len, size_t pos, size_t *e, size_t *next)
{
  size_t i = pos;
  while (i < len && s[i] != '\n') i++;
  *next = (i < len) ? i + 1 : len;
  if (i > pos && s[i-1] == '\r') i--;
  *e = i;
}

/* Decodes one UTF-8 sequence. Invalid bytes return 0xFFFFFFFF, adv 1. */
static unsigned long utf8_dec(const unsigned char *s, size_t n, size_t *adv)
{
  unsigned long cp;
  size_t k, i;
  unsigned char c = s[0];
  if (c < 0x80) { *adv = 1; return c; }
  if (c >= 0xC2 && c <= 0xDF)      { k = 1; cp = c & 0x1F; }
  else if (c >= 0xE0 && c <= 0xEF) { k = 2; cp = c & 0x0F; }
  else if (c >= 0xF0 && c <= 0xF4) { k = 3; cp = c & 0x07; }
  else { *adv = 1; return 0xFFFFFFFFUL; }
  if (n < k + 1) { *adv = 1; return 0xFFFFFFFFUL; }
  for (i = 1; i <= k; i++) {
    if ((s[i] & 0xC0) != 0x80) { *adv = 1; return 0xFFFFFFFFUL; }
    cp = (cp << 6) | (s[i] & 0x3F);
  }
  *adv = k + 1;
  return cp;
}

static void utf8_enc(SB *b, unsigned long cp)
{
  char t[4];
  if (cp < 0x80) { t[0] = (char)cp; sb_put(b, t, 1); }
  else if (cp < 0x800) {
    t[0] = (char)(0xC0 | (cp >> 6)); t[1] = (char)(0x80 | (cp & 0x3F));
    sb_put(b, t, 2);
  } else if (cp < 0x10000) {
    t[0] = (char)(0xE0 | (cp >> 12)); t[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
    t[2] = (char)(0x80 | (cp & 0x3F));
    sb_put(b, t, 3);
  } else {
    t[0] = (char)(0xF0 | (cp >> 18)); t[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    t[2] = (char)(0x80 | ((cp >> 6) & 0x3F)); t[3] = (char)(0x80 | (cp & 0x3F));
    sb_put(b, t, 4);
  }
}

/* Index just past the code span starting at s[i] (a backtick run), or 0 if
   the run has no matching closing run before n. */
static size_t code_span_end(const char *s, size_t n, size_t i, size_t *runOut)
{
  size_t r = 0, j;
  while (i + r < n && s[i + r] == '`') r++;
  *runOut = r;
  j = i + r;
  while (j < n) {
    if (s[j] == '`') {
      size_t k = 0;
      while (j + k < n && s[j + k] == '`') k++;
      if (k == r) return j + k;
      j += k;
    } else
      j++;
  }
  return 0;
}

void Md_Free(void *p) { free(p); }

/* ------------------------------------------------------------ width */

static int cp_width(unsigned long cp)
{
  if ((cp >= 0x0300 && cp <= 0x036F) || (cp >= 0x200B && cp <= 0x200F) ||
      (cp >= 0xFE00 && cp <= 0xFE0F))
    return 0;
  if ((cp >= 0x1100 && cp <= 0x115F) || (cp >= 0x2E80 && cp <= 0x303E) ||
      (cp >= 0x3041 && cp <= 0x33FF) || (cp >= 0x3400 && cp <= 0x4DBF) ||
      (cp >= 0x4E00 && cp <= 0x9FFF) || (cp >= 0xA000 && cp <= 0xA4CF) ||
      (cp >= 0xAC00 && cp <= 0xD7A3) || (cp >= 0xF900 && cp <= 0xFAFF) ||
      (cp >= 0xFE30 && cp <= 0xFE4F) || (cp >= 0xFF00 && cp <= 0xFF60) ||
      (cp >= 0xFFE0 && cp <= 0xFFE6) || (cp >= 0x2600 && cp <= 0x27BF) ||
      (cp >= 0x1F300 && cp <= 0x1FAFF) || (cp >= 0x20000 && cp <= 0x2FFFD) ||
      (cp >= 0x30000 && cp <= 0x3FFFD))
    return 2;
  return 1;
}

int Md_DisplayWidth(const char *utf8, size_t len)
{
  const unsigned char *s = (const unsigned char *)utf8;
  size_t i = 0, adv;
  int w = 0;
  while (i < len) {
    unsigned long cp = utf8_dec(s + i, len - i, &adv);
    w += (cp == 0xFFFFFFFFUL) ? 1 : cp_width(cp);
    i += adv;
  }
  return w;
}

/* ------------------------------------------------------------ tables */

typedef MD_CSV_CELL SPAN;
typedef struct { SPAN *v; size_t n, cap; int err; } SPANS;
typedef struct { size_t *first, *count; size_t n, cap; int err; } ROWS;

enum { AL_NONE, AL_LEFT, AL_RIGHT, AL_CENTER };

static void span_append(SPANS *a, size_t off, size_t end)
{
  if (a->err) return;
  if (a->n == a->cap) {
    size_t cap = a->cap ? a->cap * 2 : 16;
    SPAN *nv = (SPAN *)realloc(a->v, cap * sizeof(SPAN));
    if (!nv) { a->err = 1; return; }
    a->v = nv;
    a->cap = cap;
  }
  a->v[a->n].off = off;
  a->v[a->n].len = end - off;
  a->n++;
}

static void spans_push(SPANS *spans, const char *text, size_t start, size_t end)
{
  while (start < end && is_ws(text[start])) start++;
  while (end > start && is_ws(text[end-1])) end--;
  span_append(spans,start,end);
}

static void rows_push(ROWS *r, size_t first, size_t count)
{
  if (r->err) return;
  if (r->n == r->cap) {
    size_t cap = r->cap ? r->cap * 2 : 16;
    size_t *f = (size_t *)realloc(r->first, cap * sizeof(size_t));
    size_t *c;
    if (!f) { r->err = 1; return; }
    r->first = f;
    c = (size_t *)realloc(r->count, cap * sizeof(size_t));
    if (!c) { r->err = 1; return; }
    r->count = c;
    r->cap = cap;
  }
  r->first[r->n] = first;
  r->count[r->n] = count;
  r->n++;
}

/* Splits the row s[a,b) into trimmed cells. Returns the number of cell
   pipes (unescaped, outside code spans). out may be NULL. */
static size_t split_row(const char *s, size_t a, size_t b, SPANS *out)
{
  size_t pipes = 0, i, cs;
  int trailing = 0;
  while (a < b && is_ws(s[a])) a++;
  while (b > a && is_ws(s[b-1])) b--;
  if (a < b && s[a] == '|') { a++; pipes++; }
  cs = i = a;
  while (i < b) {
    char c = s[i];
    if (c == '\\' && i + 1 < b) { i += 2; continue; }
    if (c == '`') {
      size_t r, e = code_span_end(s, b, i, &r);
      i = e ? e : i + r;
      continue;
    }
    if (c == '|') {
      if (out) spans_push(out, s, cs, i);
      pipes++;
      cs = ++i;
      if (i == b) trailing = 1;
      continue;
    }
    i++;
  }
  if (!trailing && out) spans_push(out, s, cs, b);
  return pipes;
}

static int parse_align_cell(const char *p, size_t n)
{
  size_t i = 0, dashes = 0;
  int l = 0, r = 0;
  if (i < n && p[i] == ':') { l = 1; i++; }
  while (i < n && p[i] == '-') { dashes++; i++; }
  if (i < n && p[i] == ':') { r = 1; i++; }
  if (i != n || dashes == 0) return -1;
  return l && r ? AL_CENTER : l ? AL_LEFT : r ? AL_RIGHT : AL_NONE;
}

/* Parses an alignment row; returns column count or 0. *aligns is malloc'ed. */
static size_t parse_align_row(const char *s, size_t a, size_t b, int **aligns)
{
  SPANS sp = { NULL, 0, 0, 0 };
  size_t i, n = 0;
  int *al = NULL;
  if (aligns) *aligns = NULL;
  if (split_row(s, a, b, &sp) == 0 || sp.err || sp.n == 0) goto done;
  al = (int *)malloc(sp.n * sizeof(int));
  if (!al) goto done;
  for (i = 0; i < sp.n; i++) {
    al[i] = parse_align_cell(s + sp.v[i].off, sp.v[i].len);
    if (al[i] < 0) { free(al); al = NULL; goto done; }
  }
  n = sp.n;
done:
  free(sp.v);
  if (aligns) *aligns = al; else free(al);
  return n;
}

/* Renders rows (row 0 = header) with an alignment row after the header. */
static char *render_table(const char *pool, const SPANS *cells, const ROWS *rows,
                          const int *aligns, size_t nAlign,
                          const char *indent, size_t indentLen,
                          const char *eol, int trailingEol, size_t *outLen)
{
  SB o = { NULL, 0, 0, 0 };
  size_t cols = nAlign, r, c;
  size_t *width;

  for (r = 0; r < rows->n; r++)
    if (rows->count[r] > cols) cols = rows->count[r];
  if (cols == 0) return NULL;
  width = (size_t *)calloc(cols, sizeof(size_t));
  if (!width) return NULL;
  for (c = 0; c < cols; c++) width[c] = 3;
  for (r = 0; r < rows->n; r++)
    for (c = 0; c < rows->count[r]; c++) {
      const SPAN *sp = &cells->v[rows->first[r] + c];
      size_t w = (size_t)Md_DisplayWidth(pool + sp->off, sp->len);
      if (w > width[c]) width[c] = w;
    }

  /* output line k: 0 = header, 1 = alignment row, k >= 2 = rows[k-1] */
  for (r = 0; r <= rows->n; r++) {
    sb_put(&o, indent, indentLen);
    sb_ch(&o, '|');
    for (c = 0; c < cols; c++) {
      int al = c < nAlign ? aligns[c] : AL_NONE;
      size_t w = width[c];
      sb_ch(&o, ' ');
      if (r == 1) {
        if (al == AL_LEFT)        { sb_ch(&o, ':'); sb_rep(&o, '-', w - 1); }
        else if (al == AL_RIGHT)  { sb_rep(&o, '-', w - 1); sb_ch(&o, ':'); }
        else if (al == AL_CENTER) { sb_ch(&o, ':'); sb_rep(&o, '-', w - 2); sb_ch(&o, ':'); }
        else                        sb_rep(&o, '-', w);
      } else {
        size_t row = r == 0 ? 0 : r - 1, n = 0, cw = 0, pad, lp, rp;
        const char *p = "";
        if (c < rows->count[row]) {
          const SPAN *sp = &cells->v[rows->first[row] + c];
          p = pool + sp->off;
          n = sp->len;
          cw = (size_t)Md_DisplayWidth(p, n);
        }
        pad = w - cw;
        if (al == AL_RIGHT)       { lp = pad; rp = 0; }
        else if (al == AL_CENTER) { lp = pad / 2; rp = pad - lp; }
        else                      { lp = 0; rp = pad; }
        sb_rep(&o, ' ', lp);
        sb_put(&o, p, n);
        sb_rep(&o, ' ', rp);
      }
      sb_str(&o, " |");
    }
    if (r < rows->n || trailingEol) sb_str(&o, eol);
  }
  free(width);
  return sb_finish(&o, outLen);
}

char *Md_AlignTable(const char *s, size_t len, size_t *outLen)
{
  SPANS cells = { NULL, 0, 0, 0 };
  ROWS rows = { NULL, NULL, 0, 0, 0 };
  int *aligns = NULL;
  size_t nAlign = 0, pos = 0, e, next, indentLen = 0, lineNo = 0;
  int trailingEol;
  const char *eol;
  char *res = NULL;

  if (outLen) *outLen = 0;
  if (!s || len == 0) return NULL;
  eol = detect_eol(s, len);
  trailingEol = s[len-1] == '\n';
  while (indentLen < len && is_ws(s[indentLen])) indentLen++;

  while (pos < len) {
    size_t a, first = cells.n;
    line_at(s, len, pos, &e, &next);
    a = pos;
    while (a < e && is_ws(s[a])) a++;
    if (a == e) goto out;  /* blank line: not a single table */
    if (lineNo == 1) {
      nAlign = parse_align_row(s, pos, e, &aligns);
      if (nAlign == 0) goto out;
    } else {
      split_row(s, pos, e, &cells);
      rows_push(&rows, first, cells.n - first);
    }
    lineNo++;
    pos = next;
  }
  if (lineNo < 2 || cells.err || rows.err) goto out;
  res = render_table(s, &cells, &rows, aligns, nAlign, s, indentLen, eol,
                     trailingEol, outLen);
out:
  free(cells.v);
  free(rows.first);
  free(rows.count);
  free(aligns);
  return res;
}

static int line_has_pipe(const char *s, size_t a, size_t b)
{
  size_t i = a;
  while (i < b && is_ws(s[i])) i++;
  if (i == b) return 0;
  return split_row(s, a, b, NULL) > 0;
}

int Md_FindTableBlock(const char *text, size_t len, size_t caretPos,
                      size_t *start, size_t *end)
{
  size_t ls, le, next, bs, be, pos, hdr = (size_t)-1, prevStart = (size_t)-1;
  if (!text || caretPos > len) return 0;

  ls = caretPos;
  while (ls > 0 && text[ls-1] != '\n') ls--;
  line_at(text, len, ls, &le, &next);
  if (!line_has_pipe(text, ls, le)) return 0;

  /* extend upward */
  bs = ls;
  while (bs > 0) {
    size_t ps = bs - 1, pe, pn;
    while (ps > 0 && text[ps-1] != '\n') ps--;
    line_at(text, len, ps, &pe, &pn);
    if (!line_has_pipe(text, ps, pe)) break;
    bs = ps;
  }
  /* extend downward */
  be = le;
  pos = next;
  while (pos > ls && pos < len) {
    size_t e2, n2;
    line_at(text, len, pos, &e2, &n2);
    if (!line_has_pipe(text, pos, e2)) break;
    be = e2;
    pos = n2;
  }

  /* first alignment row in the block; the header is the line above it */
  pos = bs;
  while (pos <= be) {
    size_t e2, n2;
    line_at(text, len, pos, &e2, &n2);
    if (prevStart != (size_t)-1 && parse_align_row(text, pos, e2, NULL) > 0) {
      hdr = prevStart;
      break;
    }
    prevStart = pos;
    if (n2 <= pos || n2 > be) break;
    pos = n2;
  }
  if (hdr == (size_t)-1 || ls < hdr) return 0;
  if (start) *start = hdr;
  if (end) *end = be;
  return 1;
}

static char *csv_read(const char *s, size_t len, char delim, size_t *outLen, MD_CSV *raw)
{
  SB pool = { NULL, 0, 0, 0 };
  SPANS cells = { NULL, 0, 0, 0 };
  ROWS rows = { NULL, NULL, 0, 0, 0 };
  size_t i = 0, fieldStart = 0, rowFirst = 0, nAlign = 0, r;
  int inq = 0, atStart = 1, closed = 0, *aligns = NULL;
  const char *eol;
  char *res = NULL;

  if (outLen) *outLen = 0;
  if (!s || len == 0) return NULL;
  eol = detect_eol(s, len);

  if (delim == 0) {
    size_t tabs = 0, semi = 0, comma = 0;
    for (i = 0; i < len && s[i] != '\n' && s[i] != '\r'; i++) {
      if (s[i] == '\t') tabs++;
      else if (s[i] == ';') semi++;
      else if (s[i] == ',') comma++;
    }
    delim = tabs ? '\t' : (semi > comma ? ';' : ',');
    i = 0;
  }

#define END_FIELD() do { if (raw) span_append(&cells, fieldStart, pool.n); \
                         if (!raw) spans_push(&cells, pool.p, fieldStart, pool.n); \
                         fieldStart = pool.n; atStart = 1; closed = 0; } while (0)
#define END_ROW() do { size_t cnt = cells.n - rowFirst; \
                       if (!raw && cnt == 1 && cells.v[rowFirst].len == 0) cells.n--; \
                       else if (cnt > 0) rows_push(&rows, rowFirst, cnt); \
                       rowFirst = cells.n; } while (0)

  while (i < len) {
    char c = s[i];
    if (inq) {
      if (c == '"') {
        if (i + 1 < len && s[i+1] == '"') { sb_ch(&pool, '"'); i += 2; }
        else { inq = 0; closed = raw != NULL; i++; }
      } else if (c == '\r' || c == '\n') {
        if (raw) sb_put(&pool,s+i,(c == '\r' && i+1 < len && s[i+1] == '\n') ? 2 : 1);
        if (!raw) sb_str(&pool, "<br>");
        i += (c == '\r' && i + 1 < len && s[i+1] == '\n') ? 2 : 1;
      } else if (c == '|' && !raw) { sb_str(&pool, "\\|"); i++; }
      else { sb_ch(&pool, c); i++; }
      continue;
    }
    if (raw && closed && c != delim && c != '\r' && c != '\n') goto out;
    if (raw && c == '"' && (!atStart || pool.n != fieldStart)) goto out;
    if (c == '"' && atStart) {
      pool.n = fieldStart;  /* drop leading blanks before the quote */
      inq = 1;
      atStart = 0;
      i++;
    } else if (c == delim) {
      END_FIELD();
      i++;
    } else if (c == '\r' || c == '\n') {
      END_FIELD();
      END_ROW();
      i += (c == '\r' && i + 1 < len && s[i+1] == '\n') ? 2 : 1;
    } else {
      if (c == '|' && !raw) sb_str(&pool, "\\|");
      else sb_ch(&pool, c);
      if (!is_ws(c)) atStart = 0;
      i++;
    }
  }
  if (raw && inq) goto out;
  if (pool.n > fieldStart || cells.n > rowFirst || (raw && !atStart)) {
    END_FIELD();
    END_ROW();
  }
#undef END_FIELD
#undef END_ROW

  if (pool.err || cells.err || rows.err || rows.n == 0) goto out;
  nAlign = rows.count[0];
  for (r = 0; r < rows.n; r++)
    if (rows.count[r] > nAlign) nAlign = rows.count[r];
  if (raw) {
    if (!sb_grow(&pool,0)) goto out;
    pool.p[pool.n] = 0;
    raw->text = pool.p;
    raw->cells = cells.v;
    raw->first = rows.first;
    raw->count = rows.count;
    raw->rows = rows.n;
    raw->columns = nAlign;
    return pool.p;
  }
  aligns = (int *)calloc(nAlign, sizeof(int));
  if (!aligns) goto out;
  if (!sb_grow(&pool, 0)) goto out;
  res = render_table(pool.p, &cells, &rows, aligns, nAlign, "", 0, eol,
                     s[len-1] == '\n', outLen);
out:
  free(pool.p);
  free(cells.v);
  free(rows.first);
  free(rows.count);
  free(aligns);
  return res;
}

char *Md_CsvToTable(const char *text, size_t length, char delimiter, size_t *outputLength)
{
  return csv_read(text,length,delimiter,outputLength,NULL);
}

int Md_CsvParse(const char *text, size_t length, char delimiter, MD_CSV *output)
{
  memset(output,0,sizeof(*output));
  return csv_read(text,length,delimiter,NULL,output) != NULL;
}

void Md_CsvFree(MD_CSV *data)
{
  free(data->text);
  free(data->cells);
  free(data->first);
  free(data->count);
  memset(data,0,sizeof(*data));
}

/* ------------------------------------------------------------ lists */

static int is_hr(const char *p, size_t n)
{
  size_t i = 0, cnt = 0;
  char c;
  while (i < n && is_ws(p[i])) i++;
  if (i == n) return 0;
  c = p[i];
  if (c != '-' && c != '*' && c != '_') return 0;
  for (; i < n; i++) {
    if (p[i] == c) cnt++;
    else if (!is_ws(p[i])) return 0;
  }
  return cnt >= 3;
}

static int list_parse(const char *line, size_t len, SB *pre, size_t *markerLen)
{
  size_t i = 0, j;
  int quote = 0, list = 0;

  while (len > 0 && (line[len-1] == '\n' || line[len-1] == '\r')) len--;
  *markerLen = 0;

  while (i < len && is_ws(line[i])) i++;
  while (i < len && line[i] == '>') {
    quote = 1;
    i++;
    while (i < len && is_ws(line[i])) i++;
  }
  sb_put(pre, line, i);
  j = i;

  if (!is_hr(line + i, len - i) && i < len) {
    char c = line[i];
    if ((c == '-' || c == '*' || c == '+') && i + 1 < len && is_ws(line[i+1])) {
      sb_ch(pre, c);
      j = i + 1;
      list = 1;
    } else if (c >= '0' && c <= '9') {
      size_t k = i;
      unsigned long num = 0;
      while (k < len && k - i < 9 && line[k] >= '0' && line[k] <= '9')
        num = num * 10 + (unsigned long)(line[k++] - '0');
      if (k < len && (line[k] == '.' || line[k] == ')') &&
          k + 1 < len && is_ws(line[k+1])) {
        char t[16];
        snprintf(t, sizeof(t), "%lu", num + 1);
        sb_str(pre, t);
        sb_ch(pre, line[k]);
        j = k + 1;
        list = 1;
      }
    }
  }

  if (list) {
    size_t sp = j;
    while (j < len && is_ws(line[j])) j++;
    sb_put(pre, line + sp, j - sp);
    if (j + 2 < len && line[j] == '[' && line[j+2] == ']' &&
        (line[j+1] == ' ' || line[j+1] == 'x' || line[j+1] == 'X') &&
        (j + 3 == len || is_ws(line[j+3]))) {
      j += 3;
      sp = j;
      while (j < len && is_ws(line[j])) j++;
      sb_str(pre, "[ ]");
      if (j > sp) sb_put(pre, line + sp, j - sp);
      else sb_ch(pre, ' ');
    }
    *markerLen = j;
    return j == len ? MD_LIST_EXIT : MD_LIST_CONTINUE;
  }
  if (quote) {
    *markerLen = i;
    return i == len ? MD_LIST_EXIT : MD_LIST_CONTINUE;
  }
  return MD_LIST_NONE;
}

int Md_ListContinuation(const char *line, size_t len, char *outPrefix, size_t cap)
{
  SB pre = { NULL, 0, 0, 0 };
  size_t ml;
  int kind;
  if (outPrefix && cap) outPrefix[0] = '\0';
  if (!line) return MD_LIST_NONE;
  kind = list_parse(line, len, &pre, &ml);
  if (kind == MD_LIST_CONTINUE) {
    if (pre.err || !outPrefix || pre.n + 1 > cap) kind = MD_LIST_NONE;
    else {
      if (pre.n) memcpy(outPrefix, pre.p, pre.n);
      outPrefix[pre.n] = '\0';
    }
  }
  free(pre.p);
  return kind;
}

size_t Md_ListMarkerLen(const char *line, size_t len)
{
  SB pre = { NULL, 0, 0, 0 };
  size_t ml = 0;
  int kind;
  if (!line) return 0;
  kind = list_parse(line, len, &pre, &ml);
  free(pre.p);
  return kind == MD_LIST_NONE ? 0 : ml;
}

/* ------------------------------------------------------------ headings */

typedef void (*HCB)(void *ud, int line, int level, const char *text,
                    size_t textLen, size_t lineStart);

/* Same rules as Outline.c Rebuild / Notepad2.c PreviewScanHeadings. */
static void scan_headings(const char *s, size_t len, HCB cb, void *ud)
{
  size_t p = 0;
  int line = 0, fence = 0;
  if (!s) return;
  while (p < len) {
    size_t e = p, q, ec;
    int indent = 0, run;

    while (e < len && s[e] != '\n') e++;
    ec = (e > p && s[e-1] == '\r') ? e - 1 : e;

    q = p;
    while (q < e && s[q] == ' ') { q++; indent++; }

    if (e - q >= 3 && (s[q] == '`' || s[q] == '~')) {
      char ch = s[q];
      run = 0;
      while (q + run < e && s[q + run] == ch) run++;
      if (run >= 3) {
        if (fence == 0) fence = run;
        else if (run >= fence) fence = 0;
        goto next_line;
      }
    }

    if (fence == 0 && indent < 4 && q < ec && s[q] == '#') {
      run = 0;
      while (q + run < ec && s[q + run] == '#') run++;
      if (run <= 6 && (q + run >= ec || is_ws(s[q + run]))) {
        size_t t = q + run, te = ec;
        while (t < te && is_ws(s[t])) t++;
        while (te > t && is_ws(s[te-1])) te--;
        if (te > t && s[te-1] == '#') {
          size_t m = te;
          while (m > t && s[m-1] == '#') m--;
          if (m == t || is_ws(s[m-1])) {
            while (m > t && is_ws(s[m-1])) m--;
            te = m;
          }
        }
        cb(ud, line, run, s + t, te - t, p);
      }
    }

  next_line:
    if (e < len) { p = e + 1; line++; }
    else break;
  }
}

typedef struct { MD_HEADING_CB cb; void *ud; } PUBCB;

static void pub_cb(void *ud, int line, int level, const char *text,
                   size_t textLen, size_t lineStart)
{
  PUBCB *pc = (PUBCB *)ud;
  (void)lineStart;
  pc->cb(pc->ud, line, level, text, textLen);
}

void Md_ScanHeadings(const char *s, size_t len, MD_HEADING_CB cb, void *ud)
{
  PUBCB pc;
  if (!cb) return;
  pc.cb = cb;
  pc.ud = ud;
  scan_headings(s, len, pub_cb, &pc);
}

/* [text](dest) starting at s[i] == '['. */
static int link_at(const char *s, size_t n, size_t i, size_t *ts, size_t *te,
                   size_t *end)
{
  size_t j = i + 1, k;
  int depth = 1;
  while (j < n) {
    if (s[j] == '\\' && j + 1 < n) { j += 2; continue; }
    if (s[j] == '`') {
      size_t r, e = code_span_end(s, n, j, &r);
      j = e ? e : j + r;
      continue;
    }
    if (s[j] == '[') depth++;
    else if (s[j] == ']' && --depth == 0) break;
    j++;
  }
  if (j >= n || j + 1 >= n || s[j+1] != '(') return 0;
  k = j + 2;
  depth = 1;
  while (k < n) {
    if (s[k] == '\\' && k + 1 < n) { k += 2; continue; }
    if (s[k] == '(') depth++;
    else if (s[k] == ')' && --depth == 0) break;
    k++;
  }
  if (k >= n) return 0;
  *ts = i + 1;
  *te = j;
  *end = k + 1;
  return 1;
}

static int is_wordch(char c)
{
  unsigned char u = (unsigned char)c;
  return u >= 0x80 || (u >= '0' && u <= '9') || (u >= 'a' && u <= 'z') ||
         (u >= 'A' && u <= 'Z');
}

static int is_space_or_edge(const char *s, size_t n, size_t i, int before)
{
  if (before) return i == 0 || is_ws(s[i-1]);
  return i + 1 >= n || is_ws(s[i+1]);
}

static void plain_text(const char *s, size_t n, SB *o)
{
  size_t i = 0;
  while (i < n) {
    char c = s[i];
    size_t ts, te, end;
    if (c == '\\' && i + 1 < n && is_ascii_punct((unsigned char)s[i+1])) {
      sb_ch(o, s[i+1]);
      i += 2;
    } else if (c == '`') {
      size_t r, e = code_span_end(s, n, i, &r);
      if (e) {
        size_t a = i + r, b = e - r, k;
        int allSp = 1;
        for (k = a; k < b; k++) if (s[k] != ' ') { allSp = 0; break; }
        if (!allSp && b - a >= 2 && s[a] == ' ' && s[b-1] == ' ') { a++; b--; }
        sb_put(o, s + a, b - a);
        i = e;
      } else {
        sb_put(o, s + i, r);
        i += r;
      }
    } else if (c == '!' && i + 1 < n && s[i+1] == '[' &&
               link_at(s, n, i + 1, &ts, &te, &end)) {
      plain_text(s + ts, te - ts, o);
      i = end;
    } else if (c == '[' && link_at(s, n, i, &ts, &te, &end)) {
      plain_text(s + ts, te - ts, o);
      i = end;
    } else if (c == '*' || c == '_') {
      int lone = is_space_or_edge(s, n, i, 1) && is_space_or_edge(s, n, i, 0);
      int intra = c == '_' && i > 0 && i + 1 < n &&
                  is_wordch(s[i-1]) && is_wordch(s[i+1]);
      if (lone || intra) sb_ch(o, c);
      i++;
    } else if (c == '~' && i + 1 < n && s[i+1] == '~') {
      i += 2;
    } else {
      sb_ch(o, c);
      i++;
    }
  }
}

/* Copies b into out[cap] without splitting a UTF-8 sequence. */
static size_t copy_out(const SB *b, char *out, size_t cap)
{
  size_t n;
  if (!out || cap == 0) return 0;
  n = b->err ? 0 : b->n;
  if (n > cap - 1) {
    n = cap - 1;
    while (n > 0 && ((unsigned char)b->p[n] & 0xC0) == 0x80) n--;
  }
  if (n) memcpy(out, b->p, n);
  out[n] = '\0';
  return n;
}

size_t Md_HeadingPlainText(const char *text, size_t len, char *out, size_t cap)
{
  SB o = { NULL, 0, 0, 0 };
  size_t n;
  if (text) plain_text(text, len, &o);
  n = copy_out(&o, out, cap);
  free(o.p);
  return n;
}

/* ------------------------------------------------------------ slugs */

struct MD_SLUGENTRY { char *s; size_t n; unsigned long count; };

void Md_SlugInit(MD_SLUGCTX *ctx)
{
  if (!ctx) return;
  ctx->items = NULL;
  ctx->count = 0;
  ctx->cap = 0;
}

void Md_SlugFree(MD_SLUGCTX *ctx)
{
  size_t i;
  if (!ctx) return;
  for (i = 0; i < ctx->count; i++) free(ctx->items[i].s);
  free(ctx->items);
  Md_SlugInit(ctx);
}

static size_t slug_find(const MD_SLUGCTX *ctx, const char *s, size_t n)
{
  size_t i;
  for (i = 0; i < ctx->count; i++)
    if (ctx->items[i].n == n && memcmp(ctx->items[i].s, s, n) == 0)
      return i;
  return (size_t)-1;
}

static int slug_add(MD_SLUGCTX *ctx, const char *s, size_t n)
{
  char *c;
  if (ctx->count == ctx->cap) {
    size_t cap = ctx->cap ? ctx->cap * 2 : 32;
    MD_SLUGENTRY *nv = (MD_SLUGENTRY *)realloc(ctx->items, cap * sizeof(MD_SLUGENTRY));
    if (!nv) return 0;
    ctx->items = nv;
    ctx->cap = cap;
  }
  c = (char *)malloc(n + 1);
  if (!c) return 0;
  if (n) memcpy(c, s, n);
  c[n] = '\0';
  ctx->items[ctx->count].s = c;
  ctx->items[ctx->count].n = n;
  ctx->items[ctx->count].count = 0;
  ctx->count++;
  return 1;
}

/* Non-ASCII punctuation / symbols / format chars removed by the slugger. */
static int cp_removed(unsigned long cp)
{
  if (cp <= 0x9F) return 1;
  if (cp >= 0xA0 && cp <= 0xBF)
    return !(cp == 0xAA || cp == 0xB2 || cp == 0xB3 || cp == 0xB5 ||
             cp == 0xB9 || cp == 0xBA || (cp >= 0xBC && cp <= 0xBE));
  if (cp == 0xD7 || cp == 0xF7) return 1;
  if (cp >= 0x2000 && cp <= 0x206F) return 1;
  if (cp >= 0x20A0 && cp <= 0x20CF) return 1;
  if (cp >= 0x2190 && cp <= 0x243F) return 1;
  if (cp >= 0x2500 && cp <= 0x2BFF) return 1;
  if (cp >= 0x2E00 && cp <= 0x2E7F) return 1;
  if (cp >= 0x3000 && cp <= 0x303F)
    return !((cp >= 0x3005 && cp <= 0x3007) || (cp >= 0x3021 && cp <= 0x3029) ||
             (cp >= 0x3031 && cp <= 0x3035) || cp == 0x303B || cp == 0x303C);
  if (cp == 0x30FB) return 1;
  if (cp >= 0xFE00 && cp <= 0xFE1F) return 1;
  if (cp >= 0xFE30 && cp <= 0xFE6F) return 1;
  if (cp == 0xFEFF) return 1;
  if ((cp >= 0xFF01 && cp <= 0xFF0F) || (cp >= 0xFF1A && cp <= 0xFF20) ||
      (cp >= 0xFF3B && cp <= 0xFF40) || (cp >= 0xFF5B && cp <= 0xFF65) ||
      (cp >= 0xFFE0 && cp <= 0xFFEE))
    return 1;
  if (cp >= 0x1F000 && cp <= 0x1FAFF) return 1;
  if (cp >= 0xE0000 && cp <= 0xE007F) return 1;
  return 0;
}

/* Simple lowercase for Latin-1, Latin Ext-A, Greek, Cyrillic, fullwidth. */
static unsigned long cp_lower(unsigned long cp)
{
  if (cp >= 0xC0 && cp <= 0xDE && cp != 0xD7) return cp + 0x20;
  if ((cp >= 0x100 && cp <= 0x137) || (cp >= 0x14A && cp <= 0x177))
    return (cp & 1) ? cp : cp + 1;
  if ((cp >= 0x139 && cp <= 0x148) || (cp >= 0x179 && cp <= 0x17E))
    return (cp & 1) ? cp + 1 : cp;
  if (cp == 0x178) return 0xFF;
  if (cp == 0x386) return 0x3AC;
  if (cp >= 0x388 && cp <= 0x38A) return cp + 0x25;
  if (cp == 0x38C) return 0x3CC;
  if (cp == 0x38E || cp == 0x38F) return cp + 0x3F;
  if (cp >= 0x391 && cp <= 0x3A9 && cp != 0x3A2) return cp + 0x20;
  if (cp >= 0x400 && cp <= 0x40F) return cp + 0x50;
  if (cp >= 0x410 && cp <= 0x42F) return cp + 0x20;
  if ((cp >= 0x460 && cp <= 0x481) || (cp >= 0x48A && cp <= 0x4BF))
    return (cp & 1) ? cp : cp + 1;
  if (cp >= 0xFF21 && cp <= 0xFF3A) return cp + 0x20;
  return cp;
}

static void slug_base(const char *s, size_t n, SB *o)
{
  const unsigned char *u = (const unsigned char *)s;
  size_t i = 0, adv;
  while (i < n) {
    unsigned long cp = utf8_dec(u + i, n - i, &adv);
    if (cp < 0x80) {
      char c = (char)cp;
      if (c >= 'A' && c <= 'Z') sb_ch(o, (char)(c + 32));
      else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
               c == '-' || c == '_')
        sb_ch(o, c);
      else if (c == ' ')
        sb_ch(o, '-');
    } else if (cp == 0x130) {
      sb_str(o, "i\xCC\x87");
    } else if (cp != 0xFFFFFFFFUL && !cp_removed(cp)) {
      utf8_enc(o, cp_lower(cp));
    }
    i += adv;
  }
}

size_t Md_Slug(MD_SLUGCTX *ctx, const char *plainText, size_t len,
               char *out, size_t cap)
{
  SB b = { NULL, 0, 0, 0 }, cand = { NULL, 0, 0, 0 };
  const SB *res = &b;
  size_t full;

  if (plainText) slug_base(plainText, len, &b);
  if (!sb_grow(&b, 0)) { copy_out(&b, out, cap); return 0; }

  if (ctx) {
    size_t idx = slug_find(ctx, b.p, b.n);
    if (idx == (size_t)-1) {
      slug_add(ctx, b.p, b.n);
    } else {
      for (;;) {
        char t[24];
        ctx->items[idx].count++;
        cand.n = 0;
        sb_put(&cand, b.p, b.n);
        snprintf(t, sizeof(t), "-%lu", ctx->items[idx].count);
        sb_str(&cand, t);
        if (cand.err) break;
        if (slug_find(ctx, cand.p, cand.n) == (size_t)-1) {
          slug_add(ctx, cand.p, cand.n);
          res = &cand;
          break;
        }
      }
    }
  }
  full = res->err ? 0 : res->n;
  copy_out(res, out, cap);
  free(b.p);
  free(cand.p);
  return full;
}

/* ------------------------------------------------------------ TOC */

static int toc_marker(const char *s, size_t a, size_t b, int closing)
{
  const char *tag = closing ? "<!-- /TOC" : "<!-- TOC";
  size_t tl = strlen(tag), k;
  while (a < b && is_ws(s[a])) a++;
  while (b > a && is_ws(s[b-1])) b--;
  if (b - a < tl + 3) return 0;
  for (k = 0; k < tl; k++) {
    char c = s[a + k];
    if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    if (c != tag[k]) return 0;
  }
  return memcmp(s + b - 3, "-->", 3) == 0;
}

int Md_FindTocBlock(const char *s, size_t len, size_t *start, size_t *end)
{
  size_t pos = 0, e, next, open = (size_t)-1;
  int fence = 0;
  if (!s) return 0;
  while (pos < len) {
    size_t q = pos;
    line_at(s, len, pos, &e, &next);
    while (q < e && s[q] == ' ') q++;
    if (e - q >= 3 && (s[q] == '`' || s[q] == '~')) {
      int run = 0;
      while (q + run < e && s[q + run] == s[q]) run++;
      if (run >= 3) {
        if (fence == 0) fence = run;
        else if (run >= fence) fence = 0;
      }
    } else if (fence == 0) {
      if (open == (size_t)-1) {
        if (toc_marker(s, pos, e, 0)) open = pos;
      } else if (toc_marker(s, pos, e, 1)) {
        if (start) *start = open;
        if (end) *end = e;
        return 1;
      }
    }
    if (next == pos) break;
    pos = next;
  }
  return 0;
}

typedef struct {
  MD_SLUGCTX slugs;
  SB pool;           /* plain\0slug\0 pairs */
  struct TOCENT { int level; size_t plain, slug; } *v;
  size_t n, cap;
  size_t tocStart, tocEnd;
  int hasToc, err;
} TOCCTX;

static void toc_cb(void *ud, int line, int level, const char *text,
                   size_t textLen, size_t lineStart)
{
  TOCCTX *t = (TOCCTX *)ud;
  SB plain = { NULL, 0, 0, 0 };
  size_t plainOff, slugOff, sl;
  int inToc = t->hasToc && lineStart >= t->tocStart && lineStart <= t->tocEnd;
  (void)line;

  plain_text(text, textLen, &plain);
  if (plain.err) { t->err = 1; free(plain.p); return; }
  plainOff = t->pool.n;
  sb_put(&t->pool, plain.p, plain.n);
  sb_ch(&t->pool, '\0');
  slugOff = t->pool.n;
  /* a slug is at most 1.5x the input plus a "-N" suffix */
  sl = plain.n * 2 + 32;
  if (!sb_grow(&t->pool, sl)) { t->err = 1; free(plain.p); return; }
  {
    size_t cap = sl;
    sl = Md_Slug(&t->slugs, plain.p, plain.n, t->pool.p + slugOff, cap);
    if (sl >= cap) sl = strlen(t->pool.p + slugOff);  /* truncated */
  }
  t->pool.n += sl + 1;
  free(plain.p);

  if (inToc || plain.n == 0) return;
  if (t->n == t->cap) {
    size_t cap = t->cap ? t->cap * 2 : 32;
    struct TOCENT *nv = (struct TOCENT *)realloc(t->v, cap * sizeof(*nv));
    if (!nv) { t->err = 1; return; }
    t->v = nv;
    t->cap = cap;
  }
  t->v[t->n].level = level;
  t->v[t->n].plain = plainOff;
  t->v[t->n].slug = slugOff;
  t->n++;
}

char *Md_BuildToc(const char *s, size_t len, size_t *outLen)
{
  TOCCTX t;
  SB o = { NULL, 0, 0, 0 };
  const char *eol;
  size_t i;
  int minLevel = 7;

  if (outLen) *outLen = 0;
  memset(&t, 0, sizeof(t));
  Md_SlugInit(&t.slugs);
  if (!s) len = 0;
  eol = detect_eol(s ? s : "", len);
  t.hasToc = s ? Md_FindTocBlock(s, len, &t.tocStart, &t.tocEnd) : 0;
  if (s) scan_headings(s, len, toc_cb, &t);

  if (t.err) {
    Md_SlugFree(&t.slugs);
    free(t.pool.p);
    free(t.v);
    return NULL;
  }
  for (i = 0; i < t.n; i++)
    if (t.v[i].level < minLevel) minLevel = t.v[i].level;

  sb_str(&o, "<!-- TOC -->");
  sb_str(&o, eol);
  for (i = 0; i < t.n; i++) {
    const char *p = t.pool.p + t.v[i].plain;
    sb_rep(&o, ' ', (size_t)(t.v[i].level - minLevel) * 2);
    sb_str(&o, "- [");
    for (; *p; p++) {
      if (*p == '[' || *p == ']' || *p == '\\' || *p == '`' || *p == '*' || *p == '<')
        sb_ch(&o, '\\');
      sb_ch(&o, *p);
    }
    sb_str(&o, "](#");
    sb_str(&o, t.pool.p + t.v[i].slug);
    sb_ch(&o, ')');
    sb_str(&o, eol);
  }
  sb_str(&o, "<!-- /TOC -->");

  Md_SlugFree(&t.slugs);
  free(t.pool.p);
  free(t.v);
  return sb_finish(&o, outLen);
}

/* ------------------------------------------------------------ CF_HTML */

char *Md_BuildCfHtml(const char *htmlFragment, size_t len, size_t *outLen)
{
  static const char pre[] = "<html><body>\r\n<!--StartFragment-->";
  static const char post[] = "<!--EndFragment-->\r\n</body></html>";
  static const char fmt[] =
    "Version:0.9\r\nStartHTML:%010lu\r\nEndHTML:%010lu\r\n"
    "StartFragment:%010lu\r\nEndFragment:%010lu\r\n";
  char hdr[160];
  int hl;
  unsigned long startHtml, startFrag, endFrag, endHtml;
  SB o = { NULL, 0, 0, 0 };

  if (outLen) *outLen = 0;
  if (!htmlFragment) len = 0;
  hl = snprintf(hdr, sizeof(hdr), fmt, 0UL, 0UL, 0UL, 0UL);
  if (hl <= 0 || (size_t)hl >= sizeof(hdr)) return NULL;
  startHtml = (unsigned long)hl;
  startFrag = startHtml + (unsigned long)(sizeof(pre) - 1);
  endFrag = startFrag + (unsigned long)len;
  endHtml = endFrag + (unsigned long)(sizeof(post) - 1);
  if (snprintf(hdr, sizeof(hdr), fmt, startHtml, endHtml, startFrag, endFrag) != hl)
    return NULL;  /* > 10 digits */

  sb_put(&o, hdr, (size_t)hl);
  sb_put(&o, pre, sizeof(pre) - 1);
  if (len) sb_put(&o, htmlFragment, len);
  sb_put(&o, post, sizeof(post) - 1);
  return sb_finish(&o, outLen);
}
