//=============================================================================
//
//  TextTools.c — 选区文本小工具：统计、命名转换、时间戳、中英排版、宽度、简繁
//
//  纯逻辑，只依赖 kernel32（时区转换、LCMapStringEx），
//  tests/run/test_texttools.c 直接编译本文件就能跑。
//
//=============================================================================

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "TextTools.h"

void TT_Free(void *p) {
  free(p);
}

/*=============================================================================
  字符分类
=============================================================================*/

/* 取 i 处的码点；*pn 为占用的 WCHAR 数。孤立代理按单个字符返回。 */
static UINT TT_CpAt(const WCHAR *s, int len, int i, int *pn) {
  WCHAR c = s[i];
  if (c >= 0xD800 && c <= 0xDBFF && i + 1 < len &&
      s[i+1] >= 0xDC00 && s[i+1] <= 0xDFFF) {
    *pn = 2;
    return 0x10000 + (((UINT)c - 0xD800) << 10) + ((UINT)s[i+1] - 0xDC00);
  }
  *pn = 1;
  return c;
}

/* 取 i 之前那个码点（i > 0） */
static UINT TT_CpBefore(const WCHAR *s, int i) {
  WCHAR c = s[i-1];
  if (c >= 0xDC00 && c <= 0xDFFF && i >= 2 &&
      s[i-2] >= 0xD800 && s[i-2] <= 0xDBFF)
    return 0x10000 + (((UINT)s[i-2] - 0xD800) << 10) + ((UINT)c - 0xDC00);
  return c;
}

static BOOL TT_IsDigit(UINT c) {
  return c >= '0' && c <= '9';
}

static BOOL TT_IsAsciiAlpha(UINT c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static BOOL TT_IsAsciiAlnum(UINT c) {
  return TT_IsAsciiAlpha(c) || TT_IsDigit(c);
}

static BOOL TT_IsSpace(UINT c) {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' ||
         c == '\f' || c == 0x85 || c == 0xA0 || c == 0x1680 ||
         (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 ||
         c == 0x202F || c == 0x205F || c == 0x3000;
}

/* 汉字、假名、谚文。不含 CJK 标点（3000-303F 只收 々 〇）和全/半角形式。 */
static BOOL TT_IsCjk(UINT c) {
  if (c < 0x1100) return FALSE;
  return (c <= 0x11FF) ||                         /* 谚文字母 */
         c == 0x3005 || c == 0x3007 ||
         (c >= 0x3041 && c <= 0x309F) ||          /* 平假名 */
         (c >= 0x30A1 && c <= 0x30FA) ||          /* 片假名（不含 ゠ ・） */
         (c >= 0x30FC && c <= 0x30FF) ||
         (c >= 0x3130 && c <= 0x318F) ||          /* 谚文兼容字母 */
         (c >= 0x31F0 && c <= 0x31FF) ||
         (c >= 0x3400 && c <= 0x4DBF) ||          /* 扩展 A */
         (c >= 0x4E00 && c <= 0x9FFF) ||
         (c >= 0xA960 && c <= 0xA97F) ||
         (c >= 0xAC00 && c <= 0xD7FF) ||          /* 谚文音节 + 扩展 B */
         (c >= 0xF900 && c <= 0xFAFF) ||          /* 兼容汉字 */
         (c >= 0x20000 && c <= 0x3FFFF);          /* 扩展 B 及以后 */
}

/* 组成「单词」的字母数字：ASCII、拉丁扩展、希腊、西里尔 */
static BOOL TT_IsWordLetter(UINT c) {
  if (c < 0x80) return TT_IsAsciiAlnum(c);
  return (c >= 0xC0 && c <= 0x24F && c != 0xD7 && c != 0xF7) ||
         (c >= 0x300 && c <= 0x36F) ||            /* 组合附加符 */
         (c >= 0x370 && c <= 0x3FF && c != 0x37E && c != 0x387) ||
         (c >= 0x400 && c <= 0x52F) ||
         (c >= 0x1E00 && c <= 0x1EFF);
}

/* 数字不能紧贴的「标识符」字符 */
static BOOL TT_IsIdentChar(UINT c) {
  return c == '_' || TT_IsWordLetter(c);
}

/*=============================================================================
  输出缓冲
=============================================================================*/

typedef struct {
  WCHAR *p;
  int    n;
  int    cap;
  BOOL   bad;
} TTBUF;

static void TB_Init(TTBUF *b, int hint) {
  b->n = 0;
  b->cap = (hint > 0 ? hint : 16);
  b->p = (WCHAR *)malloc(((size_t)b->cap + 1) * sizeof(WCHAR));
  b->bad = (b->p == NULL);
}

static void TB_Put(TTBUF *b, const WCHAR *src, int cch) {
  if (b->bad || cch <= 0) return;
  if (b->n + cch > b->cap) {
    int cap = b->cap;
    WCHAR *p;
    while (cap < b->n + cch) {
      if (cap > 0x3FFFFFFF) { b->bad = TRUE; return; }
      cap *= 2;
    }
    p = (WCHAR *)realloc(b->p, ((size_t)cap + 1) * sizeof(WCHAR));
    if (!p) { b->bad = TRUE; return; }
    b->p = p;
    b->cap = cap;
  }
  memcpy(b->p + b->n, src, (size_t)cch * sizeof(WCHAR));
  b->n += cch;
}

static void TB_PutC(TTBUF *b, WCHAR c) {
  TB_Put(b, &c, 1);
}

/* 出错或与原文相同返回 NULL */
static WCHAR *TB_Finish(TTBUF *b, const WCHAR *s, int len, int *outLen) {
  if (outLen) *outLen = 0;
  if (b->bad || (b->n == len &&
      memcmp(b->p, s, (size_t)len * sizeof(WCHAR)) == 0)) {
    free(b->p);
    return NULL;
  }
  b->p[b->n] = 0;
  if (outLen) *outLen = b->n;
  return b->p;
}

static WCHAR *TT_Dup(const WCHAR *src, int cch, int *outLen) {
  WCHAR *p = (WCHAR *)malloc(((size_t)cch + 1) * sizeof(WCHAR));
  if (outLen) *outLen = 0;
  if (!p) return NULL;
  memcpy(p, src, (size_t)cch * sizeof(WCHAR));
  p[cch] = 0;
  if (outLen) *outLen = cch;
  return p;
}

/*=============================================================================
  受保护区：同一行内的 `代码` 与 http(s):// 开头直到空白的 URL
  返回每个 WCHAR 所属区号（0 = 不受保护），调用方 free。
=============================================================================*/

static BOOL TT_IsUrlAt(const WCHAR *s, int len, int i) {
  static const char *const prefixes[] = { "http://", "https://" };
  int k;
  if (i > 0 && TT_IsAsciiAlnum(s[i-1])) return FALSE;
  for (k = 0; k < 2; k++) {
    const char *p = prefixes[k];
    int j = 0;
    while (p[j] && i + j < len) {
      WCHAR c = s[i+j];
      if (c >= 'A' && c <= 'Z') c = (WCHAR)(c - 'A' + 'a');
      if (c != (WCHAR)p[j]) break;
      j++;
    }
    if (p[j] == 0) return TRUE;
  }
  return FALSE;
}

static int *TT_Protect(const WCHAR *s, int len) {
  int *prot = (int *)calloc((size_t)len + 1, sizeof(int));
  int id = 0, i = 0;
  if (!prot) return NULL;

  while (i < len) {
    if (s[i] == '`') {
      int n = 0, j, close = -1;
      while (i + n < len && s[i+n] == '`') n++;
      /* 找同一行内长度相同的反引号串 */
      for (j = i + n; j < len && s[j] != '\r' && s[j] != '\n'; ) {
        if (s[j] == '`') {
          int m = 0;
          while (j + m < len && s[j+m] == '`') m++;
          if (m == n) { close = j; break; }
          j += m;
        } else
          j++;
      }
      if (close >= 0) {
        int k;
        id++;
        for (k = i; k < close + n; k++) prot[k] = id;
        i = close + n;
      } else
        i += n;
      continue;
    }
    if ((s[i] == 'h' || s[i] == 'H') && TT_IsUrlAt(s, len, i)) {
      id++;
      while (i < len && !TT_IsSpace(s[i])) prot[i++] = id;
      continue;
    }
    i++;
  }
  return prot;
}

/*=============================================================================
  字数统计
=============================================================================*/

void TT_CountText(const WCHAR *s, int len, TT_COUNTS *pc) {
  int i = 0, n, breaks = 0;
  BOOL inWord = FALSE, endsWithBreak = FALSE;
  UINT prev = 0;

  memset(pc, 0, sizeof(*pc));
  if (!s || len <= 0) return;

  while (i < len) {
    UINT c = TT_CpAt(s, len, i, &n);

    if (c == '\r' || c == '\n') {
      if (c == '\r' && i + 1 < len && s[i+1] == '\n') n = 2;
      breaks++;
      endsWithBreak = TRUE;
      inWord = FALSE;
      prev = c;
      i += n;
      continue;
    }
    endsWithBreak = FALSE;

    pc->chars++;
    if (!TT_IsSpace(c)) pc->charsNoSpace++;

    if (TT_IsCjk(c)) {
      pc->cjk++;
      inWord = FALSE;
    } else if (TT_IsWordLetter(c)) {
      if (!inWord) pc->words++;
      inWord = TRUE;
    } else if (inWord) {
      /* 词内连接符：don't、well-known、snake_case、3.14、1,000 */
      UINT next = 0;
      int n2;
      if (i + n < len) next = TT_CpAt(s, len, i + n, &n2);
      if (c == '\'' || c == 0x2019 || c == '-' || c == 0x2010 || c == '_')
        inWord = TT_IsWordLetter(next);
      else if (c == '.' || c == ',')
        inWord = TT_IsDigit(prev) && TT_IsDigit(next);
      else
        inWord = FALSE;
    }
    prev = c;
    i += n;
  }

  pc->wordsTotal = pc->cjk + pc->words;
  pc->lines = breaks + (endsWithBreak ? 0 : 1);
}

/*=============================================================================
  数字统计
=============================================================================*/

static BOOL TT_DigitsAt(const WCHAR *s, int len, int i, int cnt) {
  int k;
  for (k = 0; k < cnt; k++)
    if (i + k >= len || !TT_IsDigit(s[i+k])) return FALSE;
  return TRUE;
}

/* 跳过标识符串，连带其中的 ".数字"（v1.2.3） */
static int TT_SkipIdentRun(const WCHAR *s, int len, int i) {
  int n;
  while (i < len) {
    if (TT_IsIdentChar(TT_CpAt(s, len, i, &n)))
      i += n;
    else if (s[i] == '.' && i + 1 < len && TT_IsDigit(s[i+1]))
      i++;
    else
      break;
  }
  return i;
}

void TT_NumberStats(const WCHAR *s, int len, TT_NUMSTATS *pn) {
  int i = 0;

  memset(pn, 0, sizeof(*pn));
  if (!s || len <= 0) return;

  while (i < len) {
    BOOL neg = FALSE;
    int j, k, n, fracDigits = 0;
    double mant = 0, scale = 1, v;
    BOOL frac = FALSE;
    UINT c = TT_CpAt(s, len, i, &n);
    BOOL afterIdent = (i > 0 && TT_IsIdentChar(TT_CpBefore(s, i)));

    if (c == '-' && i + 1 < len && TT_IsDigit(s[i+1]) && !afterIdent) {
      neg = TRUE;
      j = i + 1;
    } else if (TT_IsDigit(c) && !afterIdent) {
      j = i;
    } else {
      if (TT_IsIdentChar(c))
        i = TT_SkipIdentRun(s, len, i);
      else
        i += n;
      continue;
    }

    /* 整数部分 + 千分位（首段 1~3 位，之后每段恰好 3 位） */
    k = j;
    while (k < len && TT_IsDigit(s[k])) k++;
    if (k - j <= 3)
      while (k + 3 < len && s[k] == ',' && TT_DigitsAt(s, len, k + 1, 3) &&
             !(k + 4 < len && TT_IsDigit(s[k+4])))
        k += 4;

    /* 小数部分 */
    if (k + 1 < len && s[k] == '.' && TT_IsDigit(s[k+1])) {
      k++;
      while (k < len && TT_IsDigit(s[k])) k++;
    }

    /* 紧贴标识符字符（12px、0x1F）或 "1.2.3" 这类连串：整体跳过 */
    if (k < len && (TT_IsIdentChar(TT_CpAt(s, len, k, &n)) ||
                    (s[k] == '.' && k + 1 < len && TT_IsDigit(s[k+1])))) {
      i = TT_SkipIdentRun(s, len, k);
      continue;
    }

    for (; j < k; j++) {
      if (s[j] == ',') continue;
      if (s[j] == '.') { frac = TRUE; continue; }
      mant = mant * 10 + (s[j] - '0');
      if (frac) fracDigits++;
    }
    while (fracDigits-- > 0) scale *= 10;
    v = mant / scale;
    if (neg) v = -v;

    if (pn->count == 0 || v < pn->min) pn->min = v;
    if (pn->count == 0 || v > pn->max) pn->max = v;
    pn->sum += v;
    pn->count += 1;
    i = k;
  }

  if (pn->count > 0) pn->avg = pn->sum / pn->count;
}

/*=============================================================================
  命名风格转换
=============================================================================*/

static BOOL TT_IsNameChar(WCHAR c) {
  return TT_IsAsciiAlnum(c) || c == '_' || c == '-';
}

static BOOL TT_IsNameSep(WCHAR c) {
  return c == '_' || c == '-';
}

static BOOL TT_IsUpper(WCHAR c) { return c >= 'A' && c <= 'Z'; }
static BOOL TT_IsLower(WCHAR c) { return c >= 'a' && c <= 'z'; }
static WCHAR TT_Lower(WCHAR c) { return TT_IsUpper(c) ? (WCHAR)(c + 32) : c; }
static WCHAR TT_Upper(WCHAR c) { return TT_IsLower(c) ? (WCHAR)(c - 32) : c; }

static void TT_EmitWord(TTBUF *b, const WCHAR *w, int cch, int idx, int mode) {
  int k;
  if (idx > 0) {
    if (mode == TT_CASE_SNAKE || mode == TT_CASE_CONSTANT) TB_PutC(b, '_');
    else if (mode == TT_CASE_KEBAB) TB_PutC(b, '-');
  }
  for (k = 0; k < cch; k++) {
    WCHAR c;
    if (mode == TT_CASE_CONSTANT)
      c = TT_Upper(w[k]);
    else if (k == 0 && (mode == TT_CASE_PASCAL ||
                        (mode == TT_CASE_CAMEL && idx > 0)))
      c = TT_Upper(w[k]);
    else
      c = TT_Lower(w[k]);
    TB_PutC(b, c);
  }
}

/* 标识符中间段 [a, b) 按词输出 */
static void TT_ConvertToken(TTBUF *b, const WCHAR *s, int a, int e, int mode) {
  int p, ws = -1, idx = 0;
  for (p = a; p < e; p++) {
    WCHAR c = s[p];
    if (TT_IsNameSep(c)) {
      if (ws >= 0) TT_EmitWord(b, s + ws, p - ws, idx++, mode);
      ws = -1;
      continue;
    }
    if (ws >= 0) {
      WCHAR prev = s[p-1];
      BOOL brk = (TT_IsUpper(c) && (TT_IsLower(prev) || TT_IsDigit(prev))) ||
                 (TT_IsUpper(c) && TT_IsUpper(prev) && p + 1 < e &&
                  TT_IsLower(s[p+1]));
      if (brk) {
        TT_EmitWord(b, s + ws, p - ws, idx++, mode);
        ws = p;
      }
    } else
      ws = p;
  }
  if (ws >= 0) TT_EmitWord(b, s + ws, e - ws, idx, mode);
}

WCHAR *TT_ConvertNaming(const WCHAR *s, int len, int mode, int *outLen) {
  TTBUF b;
  int i = 0;

  if (outLen) *outLen = 0;
  if (!s || len <= 0 || mode < TT_CASE_CAMEL || mode > TT_CASE_CONSTANT)
    return NULL;

  TB_Init(&b, len + len / 4 + 16);
  while (i < len) {
    int e, a, z, k;
    BOOL hasAlpha = FALSE;

    if (!TT_IsNameChar(s[i])) {
      TB_PutC(&b, s[i++]);
      continue;
    }
    e = i;
    while (e < len && TT_IsNameChar(s[e])) e++;

    a = i;
    while (a < e && TT_IsNameSep(s[a])) a++;
    z = e;
    while (z > a && TT_IsNameSep(s[z-1])) z--;
    for (k = a; k < z; k++)
      if (TT_IsAsciiAlpha(s[k])) { hasAlpha = TRUE; break; }

    if (!hasAlpha) {
      TB_Put(&b, s + i, e - i);
    } else {
      TB_Put(&b, s + i, a - i);
      TT_ConvertToken(&b, s, a, z, mode);
      TB_Put(&b, s + z, e - z);
    }
    i = e;
  }
  return TB_Finish(&b, s, len, outLen);
}

/*=============================================================================
  时间戳（公历推算用 Howard Hinnant 的 days_from_civil）
=============================================================================*/

typedef struct {
  int y, mo, d, h, mi, s;
} TT_DT;

static long long TT_FloorDiv(long long a, long long b) {
  long long q = a / b;
  if ((a % b != 0) && ((a < 0) != (b < 0))) q--;
  return q;
}

static long long TT_DaysFromCivil(int y, int m, int d) {
  long long era, yoe, doy, doe;
  y -= (m <= 2);
  era = TT_FloorDiv(y, 400);
  yoe = y - era * 400;
  doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

static void TT_CivilFromDays(long long z, TT_DT *dt) {
  long long era, doe, yoe, y, doy, mp;
  z += 719468;
  era = TT_FloorDiv(z, 146097);
  doe = z - era * 146097;
  yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  y = yoe + era * 400;
  doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  mp = (5 * doy + 2) / 153;
  dt->d = (int)(doy - (153 * mp + 2) / 5 + 1);
  dt->mo = (int)(mp < 10 ? mp + 3 : mp - 9);
  dt->y = (int)(y + (dt->mo <= 2));
}

/* 纪元秒 → 年月日时分秒；年份限定 1..9999 */
static BOOL TT_SecondsToDT(long long sec, TT_DT *dt) {
  long long days, rem;
  /* 0001-01-01 .. 9999-12-31 */
  if (sec < -62135596800LL || sec > 253402300799LL) return FALSE;
  days = TT_FloorDiv(sec, 86400);
  rem = sec - days * 86400;
  TT_CivilFromDays(days, dt);
  dt->h = (int)(rem / 3600);
  dt->mi = (int)(rem / 60 % 60);
  dt->s = (int)(rem % 60);
  return TRUE;
}

static long long TT_DTToSeconds(const TT_DT *dt) {
  return TT_DaysFromCivil(dt->y, dt->mo, dt->d) * 86400 +
         dt->h * 3600 + dt->mi * 60 + dt->s;
}

static BOOL TT_IsLeap(int y) {
  return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

static int TT_DaysInMonth(int y, int m) {
  static const int days[12] = { 31,28,31,30,31,30,31,31,30,31,30,31 };
  return (m == 2 && TT_IsLeap(y)) ? 29 : days[m-1];
}

static void TT_Put0(WCHAR **pp, int v, int width) {
  int k;
  for (k = width - 1; k >= 0; k--) {
    (*pp)[k] = (WCHAR)('0' + v % 10);
    v /= 10;
  }
  *pp += width;
}

static void TT_FormatDT(const TT_DT *dt, int ms, WCHAR out[64]) {
  WCHAR *p = out;
  TT_Put0(&p, dt->y, 4);  *p++ = '-';
  TT_Put0(&p, dt->mo, 2); *p++ = '-';
  TT_Put0(&p, dt->d, 2);  *p++ = ' ';
  TT_Put0(&p, dt->h, 2);  *p++ = ':';
  TT_Put0(&p, dt->mi, 2); *p++ = ':';
  TT_Put0(&p, dt->s, 2);
  if (ms >= 0) {
    *p++ = '.';
    TT_Put0(&p, ms, 3);
  }
  *p = 0;
}

BOOL TT_EpochToText(long long v, BOOL ms, int biasMinutes, WCHAR out[64]) {
  long long sec = v;
  int msPart = -1;
  TT_DT dt;

  out[0] = 0;
  if (ms) {
    sec = TT_FloorDiv(v, 1000);
    msPart = (int)(v - sec * 1000);
  }
  if (sec < -70000000000LL || sec > 260000000000LL) return FALSE;
  if (biasMinutes < -24 * 60 || biasMinutes > 24 * 60) return FALSE;
  if (!TT_SecondsToDT(sec + (long long)biasMinutes * 60, &dt)) return FALSE;
  TT_FormatDT(&dt, msPart, out);
  return TRUE;
}

static void TT_Trim(const WCHAR *s, int len, int *pa, int *pb) {
  int a = 0, b = len;
  while (a < b && TT_IsSpace(s[a])) a++;
  while (b > a && TT_IsSpace(s[b-1])) b--;
  *pa = a;
  *pb = b;
}

/* 读 [minD, maxD] 位数字 */
static BOOL TT_ReadNum(const WCHAR *s, int e, int *pi, int minD, int maxD,
                       int *pv) {
  int i = *pi, v = 0, n = 0;
  while (i < e && n < maxD && TT_IsDigit(s[i])) {
    v = v * 10 + (s[i] - '0');
    i++;
    n++;
  }
  if (n < minD || (i < e && TT_IsDigit(s[i]))) return FALSE;
  *pi = i;
  *pv = v;
  return TRUE;
}

static BOOL TT_ParseDT(const WCHAR *s, int len, TT_DT *dt) {
  int i, e;
  WCHAR sep;

  if (!s || len <= 0) return FALSE;
  TT_Trim(s, len, &i, &e);
  memset(dt, 0, sizeof(*dt));

  if (!TT_ReadNum(s, e, &i, 4, 4, &dt->y)) return FALSE;
  if (i >= e || (s[i] != '-' && s[i] != '/')) return FALSE;
  sep = s[i++];
  if (!TT_ReadNum(s, e, &i, 1, 2, &dt->mo)) return FALSE;
  if (i >= e || s[i] != sep) return FALSE;
  i++;
  if (!TT_ReadNum(s, e, &i, 1, 2, &dt->d)) return FALSE;

  if (i < e) {
    if (s[i] == 'T' || s[i] == 't')
      i++;
    else if (s[i] == ' ' || s[i] == '\t') {
      while (i < e && (s[i] == ' ' || s[i] == '\t')) i++;
    } else
      return FALSE;
    if (!TT_ReadNum(s, e, &i, 1, 2, &dt->h)) return FALSE;
    if (i >= e || s[i] != ':') return FALSE;
    i++;
    if (!TT_ReadNum(s, e, &i, 2, 2, &dt->mi)) return FALSE;
    if (i < e && s[i] == ':') {
      i++;
      if (!TT_ReadNum(s, e, &i, 2, 2, &dt->s)) return FALSE;
      if (i < e && s[i] == '.') {
        i++;
        if (i >= e || !TT_IsDigit(s[i])) return FALSE;
        while (i < e && TT_IsDigit(s[i])) i++;
      }
    }
    if (i != e) return FALSE;
  }

  if (dt->y < 1 || dt->mo < 1 || dt->mo > 12 || dt->d < 1 ||
      dt->d > TT_DaysInMonth(dt->y, dt->mo) ||
      dt->h > 23 || dt->mi > 59 || dt->s > 59)
    return FALSE;
  return TRUE;
}

BOOL TT_TextToEpoch(const WCHAR *s, int len, int biasMinutes,
                    long long *outSeconds) {
  TT_DT dt;
  if (!TT_ParseDT(s, len, &dt)) return FALSE;
  *outSeconds = TT_DTToSeconds(&dt) - (long long)biasMinutes * 60;
  return TRUE;
}

static void TT_DTToSystemTime(const TT_DT *dt, int ms, SYSTEMTIME *st) {
  st->wYear = (WORD)dt->y;
  st->wMonth = (WORD)dt->mo;
  st->wDay = (WORD)dt->d;
  st->wHour = (WORD)dt->h;
  st->wMinute = (WORD)dt->mi;
  st->wSecond = (WORD)dt->s;
  st->wMilliseconds = (WORD)ms;
  /* 1970-01-01 是星期四 */
  st->wDayOfWeek = (WORD)((TT_DaysFromCivil(dt->y, dt->mo, dt->d) % 7 + 11) % 7);
}

WCHAR *TT_ConvertTimestamp(const WCHAR *s, int len, int *outLen) {
  int a, b, k;
  BOOL allDigits = TRUE;
  TT_DT dt;
  SYSTEMTIME ut, lt;

  if (outLen) *outLen = 0;
  if (!s || len <= 0) return NULL;
  TT_Trim(s, len, &a, &b);

  for (k = a; k < b; k++)
    if (!TT_IsDigit(s[k])) { allDigits = FALSE; break; }

  if (allDigits && (b - a == 10 || b - a == 13)) {
    long long v = 0, sec;
    int ms = -1;
    WCHAR out[64];
    for (k = a; k < b; k++) v = v * 10 + (s[k] - '0');
    sec = v;
    if (b - a == 13) {
      sec = v / 1000;
      ms = (int)(v % 1000);
    }
    if (!TT_SecondsToDT(sec, &dt)) return NULL;
    TT_DTToSystemTime(&dt, ms < 0 ? 0 : ms, &ut);
    if (!SystemTimeToTzSpecificLocalTime(NULL, &ut, &lt)) return NULL;
    dt.y = lt.wYear; dt.mo = lt.wMonth; dt.d = lt.wDay;
    dt.h = lt.wHour; dt.mi = lt.wMinute; dt.s = lt.wSecond;
    TT_FormatDT(&dt, ms, out);
    return TT_Dup(out, (int)wcslen(out), outLen);
  }

  if (TT_ParseDT(s + a, b - a, &dt)) {
    long long sec;
    WCHAR out[32], *p = out + 31;
    BOOL neg;
    if (dt.y < 1601) return NULL;   /* SYSTEMTIME 下限 */
    TT_DTToSystemTime(&dt, 0, &lt);
    if (!TzSpecificLocalTimeToSystemTime(NULL, &lt, &ut)) return NULL;
    dt.y = ut.wYear; dt.mo = ut.wMonth; dt.d = ut.wDay;
    dt.h = ut.wHour; dt.mi = ut.wMinute; dt.s = ut.wSecond;
    sec = TT_DTToSeconds(&dt);
    neg = (sec < 0);
    if (neg) sec = -sec;
    *p = 0;
    do {
      *--p = (WCHAR)('0' + sec % 10);
      sec /= 10;
    } while (sec > 0);
    if (neg) *--p = '-';
    return TT_Dup(p, (int)(out + 31 - p), outLen);
  }
  return NULL;
}

/*=============================================================================
  中英文之间加空格
=============================================================================*/

WCHAR *TT_CjkSpacing(const WCHAR *s, int len, int *outLen) {
  TTBUF b;
  int *prot;
  int i = 0, n, prevIdx = -1;
  UINT prev = 0;

  if (outLen) *outLen = 0;
  if (!s || len <= 0) return NULL;
  prot = TT_Protect(s, len);
  if (!prot) return NULL;

  TB_Init(&b, len + len / 4 + 16);
  while (i < len) {
    UINT c = TT_CpAt(s, len, i, &n);
    if (prevIdx >= 0 &&
        ((TT_IsCjk(prev) && TT_IsAsciiAlnum(c)) ||
         (TT_IsAsciiAlnum(prev) && TT_IsCjk(c))) &&
        !(prot[i] != 0 && prot[i] == prot[prevIdx]))
      TB_PutC(&b, ' ');
    TB_Put(&b, s + i, n);
    prev = c;
    prevIdx = i;
    i += n;
  }
  free(prot);
  return TB_Finish(&b, s, len, outLen);
}

/*=============================================================================
  标点统一
=============================================================================*/

static const WCHAR TT_ASCII_PUNCT[] = L",.?!:;()";
static const WCHAR TT_CJK_PUNCT[] = {
  0xFF0C, 0x3002, 0xFF1F, 0xFF01, 0xFF1A, 0xFF1B, 0xFF08, 0xFF09, 0
};

static int TT_IndexOf(const WCHAR *set, UINT c) {
  int k;
  for (k = 0; set[k]; k++)
    if ((UINT)set[k] == c) return k;
  return -1;
}

/* 输出缓冲里同一行内最后一个非空白码点 */
static UINT TT_PrevNonSpace(const TTBUF *b) {
  int k = b->n;
  while (k > 0 && (b->p[k-1] == ' ' || b->p[k-1] == '\t')) k--;
  if (k == 0 || b->p[k-1] == '\r' || b->p[k-1] == '\n') return 0;
  return TT_CpBefore(b->p, k);
}

#define TT_PAREN_MAX 256

WCHAR *TT_PunctToChinese(const WCHAR *s, int len, int *outLen) {
  TTBUF b;
  int *prot;
  int i = 0, n, depth = 0;
  unsigned char stk[TT_PAREN_MAX];

  if (outLen) *outLen = 0;
  if (!s || len <= 0) return NULL;
  prot = TT_Protect(s, len);
  if (!prot) return NULL;

  TB_Init(&b, len + 16);
  while (i < len) {
    UINT c = TT_CpAt(s, len, i, &n);
    int idx = (n == 1 && !prot[i]) ? TT_IndexOf(TT_ASCII_PUNCT, c) : -1;
    BOOL conv;

    if (idx < 0) {
      TB_Put(&b, s + i, n);
      i += n;
      continue;
    }

    {
      UINT p = TT_PrevNonSpace(&b);
      conv = TT_IsCjk(p) || TT_IndexOf(TT_CJK_PUNCT, p) >= 0;
    }
    if (c == '.') {
      WCHAR pc = (i > 0) ? s[i-1] : 0;
      WCHAR nc = (i + 1 < len) ? s[i+1] : 0;
      if (pc == '.' || nc == '.' || TT_IsAsciiAlnum(nc) ||
          (TT_IsDigit(pc) && TT_IsDigit(nc)))
        conv = FALSE;
    } else if (c == '(') {
      if (depth < TT_PAREN_MAX) stk[depth] = (unsigned char)conv;
      depth++;
    } else if (c == ')' && depth > 0) {
      depth--;
      if (depth < TT_PAREN_MAX) conv = stk[depth];
    }

    if (conv) {
      TB_PutC(&b, TT_CJK_PUNCT[idx]);
      if (i + 1 < len && s[i+1] == ' ' && !prot[i+1] &&
          !(i + 2 < len && s[i+2] == ' '))
        i++;
    } else
      TB_PutC(&b, (WCHAR)c);
    i++;
  }
  free(prot);
  return TB_Finish(&b, s, len, outLen);
}

/* 中文标点 → 英文；返回 0 表示不是可转换的标点 */
static WCHAR TT_ToEnglishPunct(UINT c) {
  switch (c) {
    case 0xFF0C: case 0x3001: return ',';
    case 0x3002: return '.';
    case 0xFF1F: return '?';
    case 0xFF01: return '!';
    case 0xFF1A: return ':';
    case 0xFF1B: return ';';
    case 0xFF08: return '(';
    case 0xFF09: return ')';
    case 0x201C: case 0x201D: return '"';
    case 0x2018: case 0x2019: return '\'';
  }
  return 0;
}

/* 后面不该补空格的字符：收尾标点和句读标点 */
static BOOL TT_NoSpaceBefore(UINT c) {
  static const WCHAR set[] = {
    ')', ']', '}', '>', '"', '\'', ',', '.', '?', '!', ':', ';',
    0xFF09, 0x201D, 0x2019, 0x300D, 0x300F, 0x3011, 0x300B, 0x3009,
    0xFF3D, 0xFF5D, 0xFF0C, 0x3001, 0x3002, 0xFF1F, 0xFF01, 0xFF1A,
    0xFF1B, 0x2026, 0
  };
  return TT_IndexOf(set, c) >= 0;
}

WCHAR *TT_PunctToEnglish(const WCHAR *s, int len, int *outLen) {
  TTBUF b;
  int *prot;
  int i = 0, n;

  if (outLen) *outLen = 0;
  if (!s || len <= 0) return NULL;
  prot = TT_Protect(s, len);
  if (!prot) return NULL;

  TB_Init(&b, len + len / 4 + 16);
  while (i < len) {
    UINT c = TT_CpAt(s, len, i, &n);
    WCHAR m = prot[i] ? 0 : TT_ToEnglishPunct(c);
    if (!m) {
      TB_Put(&b, s + i, n);
      i += n;
      continue;
    }
    TB_PutC(&b, m);
    i += n;
    if (i < len && wcschr(L",.?!:;", m)) {
      int n2;
      UINT next = TT_CpAt(s, len, i, &n2);
      if (!TT_IsSpace(next) && !TT_NoSpaceBefore(next))
        TB_PutC(&b, ' ');
    }
  }
  free(prot);
  return TB_Finish(&b, s, len, outLen);
}

/*=============================================================================
  全角 / 半角
=============================================================================*/

WCHAR *TT_ToHalfWidth(const WCHAR *s, int len, int *outLen) {
  TTBUF b;
  int i;
  if (outLen) *outLen = 0;
  if (!s || len <= 0) return NULL;
  TB_Init(&b, len);
  for (i = 0; i < len; i++) {
    WCHAR c = s[i];
    if (c >= 0xFF01 && c <= 0xFF5E) c = (WCHAR)(c - 0xFEE0);
    else if (c == 0x3000) c = ' ';
    TB_PutC(&b, c);
  }
  return TB_Finish(&b, s, len, outLen);
}

WCHAR *TT_ToFullWidth(const WCHAR *s, int len, int *outLen) {
  TTBUF b;
  int i;
  if (outLen) *outLen = 0;
  if (!s || len <= 0) return NULL;
  TB_Init(&b, len);
  for (i = 0; i < len; i++) {
    WCHAR c = s[i];
    if (c >= 0x21 && c <= 0x7E) c = (WCHAR)(c + 0xFEE0);
    else if (c == ' ') c = 0x3000;
    TB_PutC(&b, c);
  }
  return TB_Finish(&b, s, len, outLen);
}

/*=============================================================================
  简繁转换
=============================================================================*/

WCHAR *TT_ChineseConvert(const WCHAR *s, int len, BOOL toTraditional,
                         int *outLen) {
  DWORD flags = toTraditional ? LCMAP_TRADITIONAL_CHINESE
                              : LCMAP_SIMPLIFIED_CHINESE;
  int cch;
  WCHAR *p;

  if (outLen) *outLen = 0;
  if (!s || len <= 0) return NULL;

  cch = LCMapStringEx(L"zh-CN", flags, s, len, NULL, 0, NULL, NULL, 0);
  if (cch <= 0) return NULL;
  p = (WCHAR *)malloc(((size_t)cch + 1) * sizeof(WCHAR));
  if (!p) return NULL;
  cch = LCMapStringEx(L"zh-CN", flags, s, len, p, cch, NULL, NULL, 0);
  if (cch <= 0 || (cch == len &&
      memcmp(p, s, (size_t)len * sizeof(WCHAR)) == 0)) {
    free(p);
    return NULL;
  }
  p[cch] = 0;
  if (outLen) *outLen = cch;
  return p;
}
