#include "Encoding.h"
#include "Encoding_tables.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ENC_CTRL_SAMPLE  (64u * 1024u)
#define ENC_SCORE_SAMPLE (256u * 1024u)
#define ENC_COUNT(a)     (sizeof(a) / sizeof((a)[0]))

/* ------------------------------------------------------------ helpers */

static int CmpU16(const void *a, const void *b)
{
  return (int)*(const unsigned short *)a - (int)*(const unsigned short *)b;
}

static BOOL InSet(const unsigned short *set, size_t n, UINT c)
{
  unsigned short k;
  if (c > 0xFFFF)
    return FALSE;
  k = (unsigned short)c;
  return bsearch(&k, set, n, sizeof(*set), CmpU16) != NULL;
}

/* Strict decoder: rejects overlongs, surrogates, > U+10FFFF and truncation. */
static int Utf8Decode(const BYTE *p, size_t avail, UINT *out)
{
  BYTE b = p[0];
  UINT c;
  int n, k;

  if (b < 0x80) { *out = b; return 1; }
  if (b < 0xC2) return 0;
  if (b < 0xE0)      { n = 2; c = b & 0x1F; }
  else if (b < 0xF0) { n = 3; c = b & 0x0F; }
  else if (b < 0xF5) { n = 4; c = b & 0x07; }
  else return 0;

  if (avail < (size_t)n)
    return 0;
  for (k = 1; k < n; k++) {
    if ((p[k] & 0xC0) != 0x80)
      return 0;
    c = (c << 6) | (p[k] & 0x3F);
  }
  if ((n == 3 && c < 0x800) || (n == 4 && (c < 0x10000 || c > 0x10FFFF)) ||
      (c >= 0xD800 && c <= 0xDFFF))
    return 0;
  *out = c;
  return n;
}

static BOOL IsAsciiLetter(UINT c)
{
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

static BOOL IsControlByte(BYTE b)
{
  if (b == 0x7F)
    return TRUE;
  if (b == 0 || b >= 0x20)
    return FALSE;
  return !(b == '\t' || b == '\n' || b == '\v' || b == '\f' || b == '\r' || b == 0x1B);
}

/* Decode strictly; the sample may end mid-character, so trim up to 3 bytes. */
static int DecodeCp(UINT cp, const BYTE *d, size_t n, WCHAR *w, int cchMax)
{
  int trim;
  for (trim = 0; trim <= 3 && (size_t)trim < n; trim++) {
    int cb = (int)(n - trim);
    int r = MultiByteToWideChar(cp, MB_ERR_INVALID_CHARS, (LPCSTR)d, cb, w, cchMax);
    if (r <= 0 && GetLastError() == ERROR_INVALID_FLAGS)
      r = MultiByteToWideChar(cp, 0, (LPCSTR)d, cb, w, cchMax);
    if (r > 0)
      return r;
  }
  return 0;
}

static void SetResult(ENC_RESULT *r, ENC_KIND kind, UINT cp, int confidence)
{
  r->kind = kind;
  r->codePage = cp;
  r->confidence = confidence;
}

/* ------------------------------------------------------------ NUL-bearing data */

static BOOL LooksUtf32(const BYTE *d, size_t n, BOOL be)
{
  size_t units = n / 4, i, valid = 0, zero = 0;
  if (units == 0)
    return FALSE;
  for (i = 0; i < units; i++) {
    const BYTE *p = d + i * 4;
    UINT c = be ? ((UINT)p[0] << 24 | (UINT)p[1] << 16 | (UINT)p[2] << 8 | p[3])
                : ((UINT)p[3] << 24 | (UINT)p[2] << 16 | (UINT)p[1] << 8 | p[0]);
    if (c == 0)
      zero++;
    else if (c <= 0x10FFFF && !(c >= 0xD800 && c <= 0xDFFF))
      valid++;
  }
  return valid * 10 >= units * 9 && zero * 10 < units;
}

static BOOL LooksUtf16(const BYTE *d, size_t n, BOOL be)
{
  size_t units = n / 2, i, good = 0;
  for (i = 0; i < units; i++) {
    UINT c = be ? ((UINT)d[2 * i] << 8 | d[2 * i + 1]) : ((UINT)d[2 * i + 1] << 8 | d[2 * i]);
    if (c >= 0xD800 && c <= 0xDBFF) {
      UINT c2;
      if (i + 1 >= units)
        break; /* sample may end inside a pair */
      c2 = be ? ((UINT)d[2 * i + 2] << 8 | d[2 * i + 3]) : ((UINT)d[2 * i + 3] << 8 | d[2 * i + 2]);
      if (c2 < 0xDC00 || c2 > 0xDFFF)
        return FALSE;
      good += 2;
      i++;
      continue;
    }
    if (c >= 0xDC00 && c <= 0xDFFF)
      return FALSE;
    if (c == '\t' || c == '\n' || c == '\r' || c == '\f' ||
        (c >= 0x20 && c != 0x7F && !(c >= 0x80 && c <= 0x9F) && c != 0xFFFE && c != 0xFFFF))
      good++;
  }
  return units > 0 && good * 10 >= units * 9;
}

/* ------------------------------------------------------------ scoring */

enum { FAM_CJK, FAM_CYR, FAM_LAT };

typedef struct {
  UINT   cp;       /* candidate as listed */
  UINT   usedCp;   /* actual decode code page (54936 may replace 936) */
  int    family;
  BOOL   ok;
  double sum;
  long   nonAscii;
  long   lower, upper;
} ENC_CAND;

static BOOL IsCyrLower(UINT c) { return (c >= 0x430 && c <= 0x45F); }
static BOOL IsCyrUpper(UINT c) { return (c >= 0x400 && c <= 0x42F); }

static BOOL IsLatinLower(UINT c)
{
  return (c >= 'a' && c <= 'z') || (c >= 0xDF && c <= 0xFF && c != 0xF7) ||
         (c >= 0x100 && c <= 0x17F && (c & 1));
}

static BOOL IsLatinUpper(UINT c)
{
  return (c >= 0xC0 && c <= 0xDE && c != 0xD7);
}

static double ScoreCjk(UINT cp, UINT c)
{
  if (c >= 0x80 && c <= 0x9F) return -2;
  if (c >= 0xE000 && c <= 0xF8FF) return -5;
  if (c >= 0xFF61 && c <= 0xFF9F) return -3;
  if (c >= 0x3040 && c <= 0x30FF) return cp == 932 ? 3 : 0;
  if (c >= 0xAC00 && c <= 0xD7A3) {
    if (cp != 949) return 0;
    if (InSet(g_encFreqHangul, ENC_COUNT(g_encFreqHangul), c)) return 3;
    return InSet(g_encKsxHangul, ENC_COUNT(g_encKsxHangul), c) ? 2 : -1;
  }
  if (c >= 0x4E00 && c <= 0x9FFF) {
    if ((cp == 936 || cp == 54936) && InSet(g_encFreqSimp, ENC_COUNT(g_encFreqSimp), c)) return 3;
    if (cp == 950 && InSet(g_encFreqTrad, ENC_COUNT(g_encFreqTrad), c)) return 3;
    return 1;
  }
  if (c >= 0x20000 && c <= 0x2FFFF) return 1;
  if ((c >= 0x3000 && c <= 0x303F) || (c >= 0xFF00 && c <= 0xFFEF)) return 1;
  if (c >= 0x2500 && c <= 0x259F) return -2;
  return 0;
}

static double ScoreCyr(ENC_CAND *k, UINT c, UINT prev, UINT next)
{
  if (c >= 0x400 && c <= 0x4FF) {
    if (IsAsciiLetter(prev) || IsAsciiLetter(next))
      return -1;
    if (IsCyrLower(c)) { k->lower++; return 3; }
    if (IsCyrUpper(c)) {
      k->upper++;
      return IsCyrLower(prev) ? -1 : 2; /* real text has no "abC" case flips */
    }
    return 2;
  }
  if (c == 0xA0 || c == 0xAB || c == 0xBB || c == 0x2116 || (c >= 0x2010 && c <= 0x2026))
    return 0;
  return -1;
}

static double ScoreLat(UINT c, UINT prev)
{
  static const WCHAR common[] = L"\x00E9\x00E8\x00E0\x00FC\x00F6\x00E4\x00F1\x00E7\x00ED"
                                L"\x00F3\x00E1\x00EA\x00DF\x00F4\x00FB\x00E2\x00EE\x00EF\x00EB";
  static const WCHAR okSym[] = L"\x00A0\x00A1\x00A3\x00A7\x00A9\x00AA\x00AB\x00AE\x00B0"
                               L"\x00B1\x00B4\x00B5\x00B7\x00BA\x00BB\x00BF";
  if (c >= 0x80 && c <= 0x9F) return -2;
  if (wcschr(common, (WCHAR)c)) return 2;
  if (c >= 0xC0 && c <= 0x24F && c != 0xD7 && c != 0xF7) {
    if (IsLatinUpper(c) && IsLatinLower(prev))
      return -1;
    return 1.5;
  }
  if ((c >= 0x2000 && c <= 0x206F) || c == 0x20AC || c == 0x2122) return 0;
  if (c >= 0xA0 && c <= 0xBF) return wcschr(okSym, (WCHAR)c) ? 0 : -2;
  return -2;
}

static void ScoreText(ENC_CAND *k, const WCHAR *w, int n)
{
  int i;
  for (i = 0; i < n; i++) {
    UINT c = w[i], prev = i > 0 ? w[i - 1] : 0, next;
    double s;
    if (c < 0x80)
      continue;
    if (c >= 0xD800 && c <= 0xDBFF && i + 1 < n && w[i + 1] >= 0xDC00 && w[i + 1] <= 0xDFFF) {
      c = 0x10000 + ((c - 0xD800) << 10) + (w[i + 1] - 0xDC00);
      i++;
    }
    next = i + 1 < n ? w[i + 1] : 0;
    if (k->family == FAM_CJK)      s = ScoreCjk(k->usedCp, c);
    else if (k->family == FAM_CYR) s = ScoreCyr(k, c, prev, next);
    else                           s = ScoreLat(c, prev);
    k->sum += s;
    k->nonAscii++;
  }
}

static BOOL HasGb18030FourByte(const BYTE *d, size_t n)
{
  size_t i;
  for (i = 0; i + 3 < n; i++) {
    if (d[i] >= 0x81 && d[i] <= 0xFE) {
      if (d[i + 1] >= 0x30 && d[i + 1] <= 0x39 && d[i + 2] >= 0x81 && d[i + 2] <= 0xFE &&
          d[i + 3] >= 0x30 && d[i + 3] <= 0x39)
        return TRUE;
      i++; /* skip the trail byte of a 2-byte character */
    }
  }
  return FALSE;
}

static BOOL AllFrequentSimplified(const BYTE *d, size_t n)
{
  WCHAR buf[256];
  int cch, i, hits = 0;
  if (n > ENC_COUNT(buf))
    return FALSE;
  cch = MultiByteToWideChar(936, MB_ERR_INVALID_CHARS, (LPCSTR)d, (int)n, buf, (int)ENC_COUNT(buf));
  if (cch <= 0)
    return FALSE;
  for (i = 0; i < cch; i++) {
    if (buf[i] < 0x80)
      continue;
    if (!InSet(g_encFreqSimp, ENC_COUNT(g_encFreqSimp), buf[i]))
      return FALSE;
    hits++;
  }
  return hits > 0;
}

static void DetectCodePage(const BYTE *data, size_t len, ENC_RESULT *r)
{
  static const UINT cands[] = { 936, 950, 932, 949, 1251, 20866, 1250, 1252 };
  ENC_CAND k[ENC_COUNT(cands)];
  const BYTE *s = data;
  size_t n, i, first = 0;
  WCHAR *w;
  BOOL has4;
  int best = -1, second = -1;
  double bestAvg = 0, secondAvg = 0;

  /* Start the window at the line holding the first non-ASCII byte. */
  while (first < len && data[first] < 0x80)
    first++;
  while (first > 0 && data[first - 1] != '\n')
    first--;
  s = data + first;
  n = len - first;
  if (n > ENC_SCORE_SAMPLE)
    n = ENC_SCORE_SAMPLE;

  w = (WCHAR *)HeapAlloc(GetProcessHeap(), 0, (n + 1) * sizeof(WCHAR));
  if (!w) {
    SetResult(r, ENC_KIND_CODEPAGE, GetACP(), 20);
    return;
  }
  has4 = HasGb18030FourByte(s, n);

  for (i = 0; i < ENC_COUNT(cands); i++) {
    int cch;
    memset(&k[i], 0, sizeof(k[i]));
    k[i].cp = k[i].usedCp = cands[i];
    k[i].family = (cands[i] == 1251 || cands[i] == 20866) ? FAM_CYR
                : (cands[i] == 1250 || cands[i] == 1252)  ? FAM_LAT : FAM_CJK;
    cch = 0;
    if (cands[i] == 936 && has4) {
      cch = DecodeCp(54936, s, n, w, (int)n);
      if (cch > 0)
        k[i].usedCp = 54936;
    }
    if (cch <= 0)
      cch = DecodeCp(cands[i], s, n, w, (int)n);
    if (cch <= 0)
      continue;
    k[i].ok = TRUE;
    ScoreText(&k[i], w, cch);
  }
  HeapFree(GetProcessHeap(), 0, w);

  for (i = 0; i < ENC_COUNT(cands); i++) {
    double avg;
    if (!k[i].ok || k[i].nonAscii == 0)
      continue;
    avg = k[i].sum / (double)k[i].nonAscii;
    if (best < 0 || avg > bestAvg) {
      second = best; secondAvg = bestAvg;
      best = (int)i; bestAvg = avg;
    } else if (second < 0 || avg > secondAvg) {
      second = (int)i; secondAvg = avg;
    }
  }

  /* 1251 vs KOI8-R: real Russian text is mostly lowercase. */
  if (best >= 0 && k[best].family == FAM_CYR) {
    int other = (k[best].cp == 1251) ? 5 : 4;
    if (k[other].ok && k[other].lower > k[best].lower) {
      int t = best; best = other; bestAvg = k[other].sum / (double)k[other].nonAscii;
      if (second == other) { second = t; secondAvg = k[t].sum / (double)k[t].nonAscii; }
    }
  }

  if (best < 0 || bestAvg < 0.5) {
    UINT acp = GetACP();
    SetResult(r, acp == 65001 ? ENC_KIND_UTF8 : ENC_KIND_CODEPAGE, acp, 20);
    return;
  }
  {
    double conf = 50 + (bestAvg - (second >= 0 ? secondAvg : 0)) * 15;
    if (conf < 30) conf = 30;
    if (conf > 95) conf = 95;
    SetResult(r, ENC_KIND_CODEPAGE, k[best].usedCp, (int)conf);
  }
}

/* ------------------------------------------------------------ public API */

int Enc_FindInvalidUtf8(const BYTE *data, size_t len, size_t start)
{
  size_t i = start;
  while (i < len) {
    UINT c;
    int n;
    if (data[i] < 0x80) { i++; continue; }
    n = Utf8Decode(data + i, len - i, &c);
    if (n == 0)
      return (int)i;
    i += (size_t)n;
  }
  return -1;
}

void Enc_CountEol(const BYTE *data, size_t len, size_t *crlf, size_t *lf, size_t *cr)
{
  size_t i, a = 0, b = 0, c = 0;
  for (i = 0; i < len; i++) {
    if (data[i] == '\r') {
      if (i + 1 < len && data[i + 1] == '\n') { a++; i++; }
      else c++;
    } else if (data[i] == '\n') {
      b++;
    }
  }
  if (crlf) *crlf = a;
  if (lf) *lf = b;
  if (cr) *cr = c;
}

BOOL Enc_ExtensionHonorsTags(LPCWSTR ext)
{
  static const char *const list[] = {
    "html", "htm", "xhtml", "shtml", "xml", "xsl", "xslt", "svg", "php", "asp",
    "aspx", "jsp", "py", "pyw", "rb", "pl", "pm", "el", "css"
  };
  size_t i;
  if (!ext)
    return FALSE;
  if (*ext == L'.')
    ext++;
  for (i = 0; i < ENC_COUNT(list); i++) {
    const char *p = list[i];
    LPCWSTR q = ext;
    while (*p && *q) {
      WCHAR c = *q;
      if (c >= L'A' && c <= L'Z')
        c = (WCHAR)(c + 32);
      if (c != (WCHAR)*p)
        break;
      p++; q++;
    }
    if (!*p && !*q)
      return TRUE;
  }
  return FALSE;
}

LPCWSTR Enc_KindName(const ENC_RESULT *r)
{
  static WCHAR buf[16];
  if (!r)
    return L"";
  switch (r->kind) {
    case ENC_KIND_UTF8:    return L"UTF-8";
    case ENC_KIND_UTF16LE: return L"UTF-16LE";
    case ENC_KIND_UTF16BE: return L"UTF-16BE";
    case ENC_KIND_UTF32LE: return L"UTF-32LE";
    case ENC_KIND_UTF32BE: return L"UTF-32BE";
    case ENC_KIND_BINARY:  return L"Binary";
    default: break;
  }
  switch (r->codePage) {
    case 65001: return L"UTF-8";
    case 936:   return L"GBK";
    case 54936: return L"GB18030";
    case 950:   return L"Big5";
    case 932:   return L"Shift-JIS";
    case 949:   return L"EUC-KR";
    case 1251:  return L"Windows-1251";
    case 20866: return L"KOI8-R";
    case 1250:  return L"Windows-1250";
    case 1252:  return L"Windows-1252";
    default: break;
  }
  swprintf(buf, ENC_COUNT(buf), L"CP%u", r->codePage);
  return buf;
}

void Enc_Detect(const BYTE *data, size_t len, ENC_RESULT *r)
{
  size_t ctrlN, i, nul = 0, ctrl = 0, sampleN;

  if (!r)
    return;
  memset(r, 0, sizeof(*r));
  SetResult(r, ENC_KIND_UTF8, 65001, 100);
  if (!data || len == 0) {
    r->pureAscii = TRUE;
    return;
  }

  /* 1. BOM */
  if (len >= 4 && data[0] == 0xFF && data[1] == 0xFE && data[2] == 0 && data[3] == 0) {
    SetResult(r, ENC_KIND_UTF32LE, 12000, 100); r->hasBom = TRUE; r->bomLen = 4; return;
  }
  if (len >= 2 && data[0] == 0xFF && data[1] == 0xFE) {
    SetResult(r, ENC_KIND_UTF16LE, 1200, 100); r->hasBom = TRUE; r->bomLen = 2; return;
  }
  if (len >= 4 && data[0] == 0 && data[1] == 0 && data[2] == 0xFE && data[3] == 0xFF) {
    SetResult(r, ENC_KIND_UTF32BE, 12001, 100); r->hasBom = TRUE; r->bomLen = 4; return;
  }
  if (len >= 2 && data[0] == 0xFE && data[1] == 0xFF) {
    SetResult(r, ENC_KIND_UTF16BE, 1201, 100); r->hasBom = TRUE; r->bomLen = 2; return;
  }
  if (len >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF) {
    SetResult(r, ENC_KIND_UTF8, 65001, 100); r->hasBom = TRUE; r->bomLen = 3; return;
  }

  /* 2. NUL bytes: BOM-less UTF-32 / UTF-16, else binary */
  sampleN = len < ENC_CTRL_SAMPLE ? len : ENC_CTRL_SAMPLE;
  if (memchr(data, 0, len)) {
    size_t even = 0, odd = 0;
    if (LooksUtf32(data, sampleN, FALSE)) { SetResult(r, ENC_KIND_UTF32LE, 12000, 80); return; }
    if (LooksUtf32(data, sampleN, TRUE))  { SetResult(r, ENC_KIND_UTF32BE, 12001, 80); return; }
    for (i = 0; i < sampleN; i++) {
      if (data[i] == 0) {
        nul++;
        if (i & 1) odd++; else even++;
      }
    }
    if (nul * 10 >= sampleN) {
      if (odd * 10 >= nul * 7 && LooksUtf16(data, sampleN, FALSE)) {
        SetResult(r, ENC_KIND_UTF16LE, 1200, 80); return;
      }
      if (even * 10 >= nul * 7 && LooksUtf16(data, sampleN, TRUE)) {
        SetResult(r, ENC_KIND_UTF16BE, 1201, 80); return;
      }
    }
    SetResult(r, ENC_KIND_BINARY, 0, 90);
    return;
  }

  /* 3. control bytes */
  ctrlN = sampleN;
  for (i = 0; i < ctrlN; i++)
    if (IsControlByte(data[i]))
      ctrl++;
  if (ctrl * 10 > ctrlN) {
    SetResult(r, ENC_KIND_BINARY, 0, 80);
    return;
  }

  /* 4. pure ASCII */
  for (i = 0; i < len && data[i] < 0x80; i++)
    ;
  if (i == len) {
    r->pureAscii = TRUE;
    return;
  }

  /* 5. strict UTF-8 */
  {
    size_t p = i, mb = 0;
    BOOL valid = TRUE, common = FALSE;
    while (p < len) {
      UINT c;
      int n;
      if (data[p] < 0x80) { p++; continue; }
      n = Utf8Decode(data + p, len - p, &c);
      if (n == 0) { valid = FALSE; break; }
      mb++;
      if ((c >= 0xC0 && c <= 0xFF) || (c >= 0x370 && c <= 0x4FF) || c >= 0x2000)
        common = TRUE;
      p += (size_t)n;
    }
    if (valid) {
      if (mb < 16 && !common && AllFrequentSimplified(data, len)) {
        SetResult(r, ENC_KIND_CODEPAGE, 936, 60);
        return;
      }
      SetResult(r, ENC_KIND_UTF8, 65001, 95);
      return;
    }
  }

  /* 6. legacy code pages */
  DetectCodePage(data, len, r);
}
