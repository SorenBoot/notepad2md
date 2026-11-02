//=============================================================================
//
//  CodecTools.c — see CodecTools.h
//
//=============================================================================

#include "CodecTools.h"

#include <wincrypt.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#ifndef WC_ERR_INVALID_CHARS
#define WC_ERR_INVALID_CHARS 0x00000080
#endif

#define IS_HIGH(c) ((c) >= 0xD800 && (c) <= 0xDBFF)
#define IS_LOW(c)  ((c) >= 0xDC00 && (c) <= 0xDFFF)
#define IS_SURR(c) ((c) >= 0xD800 && (c) <= 0xDFFF)
#define PAIR(h, l) (0x10000 + (((UINT32)(h) - 0xD800) << 10) + ((UINT32)(l) - 0xDC00))

static const char g_hexU[] = "0123456789ABCDEF";
static const char g_hexL[] = "0123456789abcdef";

static void set_err(int *err, int code)
{
  if (err) *err = code;
}

void CT_Free(void *p)
{
  free(p);
}

// Validates (s, len) and resolves len < 0 to wcslen.
static BOOL ct_input(const WCHAR *s, int *len, int *err)
{
  if (!s) {
    if (*len > 0) { set_err(err, CT_ERR_ARG); return FALSE; }
    *len = 0;
    return TRUE;
  }
  if (*len < 0) {
    size_t n = wcslen(s);
    if (n > (size_t)INT_MAX - 1) { set_err(err, CT_ERR_NOMEM); return FALSE; }
    *len = (int)n;
  }
  return TRUE;
}

static int hexv(UINT32 c)
{
  if (c >= '0' && c <= '9') return (int)(c - '0');
  if (c >= 'A' && c <= 'F') return (int)(c - 'A' + 10);
  if (c >= 'a' && c <= 'f') return (int)(c - 'a' + 10);
  return -1;
}

// Reads one code point; a lone surrogate is returned as its own value.
static UINT32 ct_next(const WCHAR *s, int len, int *i)
{
  UINT32 c = s[(*i)++];
  if (IS_HIGH(c) && *i < len && IS_LOW(s[*i]))
    c = PAIR(c, s[(*i)++]);
  return c;
}

//-----------------------------------------------------------------------------
// Growable buffers
//-----------------------------------------------------------------------------

typedef struct {
  WCHAR *p;
  size_t n, cap;
  BOOL bad;
} WBuf;

static BOOL wb_grow(WBuf *b, size_t add)
{
  size_t need, cap;
  WCHAR *q;
  if (b->bad) return FALSE;
  need = b->n + add + 1;
  if (need > (size_t)INT_MAX) { b->bad = TRUE; return FALSE; }
  if (need <= b->cap) return TRUE;
  cap = b->cap ? b->cap : 64;
  while (cap < need) cap *= 2;
  q = (WCHAR *)realloc(b->p, cap * sizeof(WCHAR));
  if (!q) { b->bad = TRUE; return FALSE; }
  b->p = q;
  b->cap = cap;
  return TRUE;
}

static void wb_ch(WBuf *b, UINT32 c)
{
  if (wb_grow(b, 1)) b->p[b->n++] = (WCHAR)c;
}

static void wb_cp(WBuf *b, UINT32 c)
{
  if (c >= 0x10000) {
    c -= 0x10000;
    wb_ch(b, 0xD800 + (c >> 10));
    wb_ch(b, 0xDC00 + (c & 0x3FF));
  } else
    wb_ch(b, c);
}

static void wb_n(WBuf *b, const WCHAR *s, size_t n)
{
  if (n && wb_grow(b, n)) {
    memcpy(b->p + b->n, s, n * sizeof(WCHAR));
    b->n += n;
  }
}

static void wb_a(WBuf *b, const char *a)
{
  while (*a) wb_ch(b, (unsigned char)*a++);
}

static void wb_hex(WBuf *b, UINT32 v, int minDigits)
{
  char t[9];
  int n = 0;
  do { t[n++] = g_hexU[v & 15]; v >>= 4; } while (v && n < 8);
  while (n < minDigits && n < 8) t[n++] = '0';
  while (n) wb_ch(b, (unsigned char)t[--n]);
}

static void wb_dec(WBuf *b, UINT32 v)
{
  char t[11];
  int n = 0;
  do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
  while (n) wb_ch(b, (unsigned char)t[--n]);
}

static WCHAR *wb_done(WBuf *b, int *outLen, int *err)
{
  if (!wb_grow(b, 0)) {
    free(b->p);
    if (outLen) *outLen = 0;
    set_err(err, CT_ERR_NOMEM);
    return NULL;
  }
  b->p[b->n] = 0;
  if (outLen) *outLen = (int)b->n;
  set_err(err, CT_OK);
  return b->p;
}

typedef struct {
  BYTE *p;
  size_t n, cap;
  BOOL bad;
} BBuf;

static BOOL bb_grow(BBuf *b, size_t add)
{
  size_t need, cap;
  BYTE *q;
  if (b->bad) return FALSE;
  need = b->n + add + 1;
  if (need > (size_t)INT_MAX) { b->bad = TRUE; return FALSE; }
  if (need <= b->cap) return TRUE;
  cap = b->cap ? b->cap : 64;
  while (cap < need) cap *= 2;
  q = (BYTE *)realloc(b->p, cap);
  if (!q) { b->bad = TRUE; return FALSE; }
  b->p = q;
  b->cap = cap;
  return TRUE;
}

static void bb_ch(BBuf *b, UINT32 c)
{
  if (bb_grow(b, 1)) b->p[b->n++] = (BYTE)c;
}

static void bb_n(BBuf *b, const BYTE *s, size_t n)
{
  if (n && bb_grow(b, n)) {
    memcpy(b->p + b->n, s, n);
    b->n += n;
  }
}

static BYTE *bb_done(BBuf *b, size_t *cb, int *err)
{
  if (!bb_grow(b, 0)) {
    free(b->p);
    *cb = 0;
    set_err(err, CT_ERR_NOMEM);
    return NULL;
  }
  b->p[b->n] = 0;
  *cb = b->n;
  return b->p;
}

static WCHAR *ct_empty(int *outLen, int *err)
{
  WBuf b = { 0 };
  return wb_done(&b, outLen, err);
}

//-----------------------------------------------------------------------------
// UTF-8 and code page conversion
//-----------------------------------------------------------------------------

static int ct_utf8(UINT32 c, BYTE *o)
{
  if (IS_SURR(c) || c > 0x10FFFF) c = 0xFFFD;
  if (c < 0x80) { o[0] = (BYTE)c; return 1; }
  if (c < 0x800) {
    o[0] = (BYTE)(0xC0 | (c >> 6));
    o[1] = (BYTE)(0x80 | (c & 0x3F));
    return 2;
  }
  if (c < 0x10000) {
    o[0] = (BYTE)(0xE0 | (c >> 12));
    o[1] = (BYTE)(0x80 | ((c >> 6) & 0x3F));
    o[2] = (BYTE)(0x80 | (c & 0x3F));
    return 3;
  }
  o[0] = (BYTE)(0xF0 | (c >> 18));
  o[1] = (BYTE)(0x80 | ((c >> 12) & 0x3F));
  o[2] = (BYTE)(0x80 | ((c >> 6) & 0x3F));
  o[3] = (BYTE)(0x80 | (c & 0x3F));
  return 4;
}

// Strict: no overlongs, no encoded surrogates, nothing above U+10FFFF.
static BOOL ct_utf8_valid(const BYTE *p, size_t n)
{
  size_t i = 0;
  while (i < n) {
    BYTE c = p[i];
    size_t k, j;
    UINT32 cp, min;
    if (c < 0x80) { i++; continue; }
    if (c >= 0xC2 && c <= 0xDF)      { k = 1; cp = c & 0x1F; min = 0x80; }
    else if ((c & 0xF0) == 0xE0)     { k = 2; cp = c & 0x0F; min = 0x800; }
    else if (c >= 0xF0 && c <= 0xF4) { k = 3; cp = c & 0x07; min = 0x10000; }
    else return FALSE;
    if (n - i <= k) return FALSE;
    for (j = 1; j <= k; j++) {
      if ((p[i + j] & 0xC0) != 0x80) return FALSE;
      cp = (cp << 6) | (p[i + j] & 0x3F);
    }
    if (cp < min || cp > 0x10FFFF || IS_SURR(cp)) return FALSE;
    i += k + 1;
  }
  return TRUE;
}

static UINT ct_cp(UINT cp)
{
  if (cp == CP_ACP) return GetACP();
  if (cp == CP_OEMCP) return GetOEMCP();
  return cp;
}

static BOOL ct_is_unicode_cp(UINT cp)
{
  return cp == CP_UTF8 || cp == 1200 || cp == 1201 || cp == 12000 || cp == 12001;
}

static WCHAR *ct_from_bytes(const BYTE *p, size_t cb, UINT cp, BOOL strict,
                            int *outLen, int *err);

// Text -> bytes in cp. strict fails with CT_ERR_UNMAPPABLE instead of
// substituting; the result is verified to decode back to exactly the input.
static BYTE *ct_to_bytes(const WCHAR *s, int len, UINT cp, BOOL strict,
                         size_t *cb, int *err)
{
  BBuf b = { 0 };
  int n;
  BOOL used = FALSE, *pUsed = NULL;
  DWORD fl = 0;

  cp = ct_cp(cp);
  *cb = 0;
  if (ct_is_unicode_cp(cp)) {
    int i = 0;
    while (i < len) {
      UINT32 c = ct_next(s, len, &i);
      if (IS_SURR(c)) {
        if (strict) { free(b.p); set_err(err, CT_ERR_UNMAPPABLE); return NULL; }
        c = 0xFFFD;
      }
      if (cp == CP_UTF8) {
        BYTE t[4];
        bb_n(&b, t, (size_t)ct_utf8(c, t));
      } else if (cp == 1200 || cp == 1201) {
        UINT32 u[2];
        int k, m = 1;
        if (c >= 0x10000) {
          u[0] = 0xD800 + ((c - 0x10000) >> 10);
          u[1] = 0xDC00 + ((c - 0x10000) & 0x3FF);
          m = 2;
        } else
          u[0] = c;
        for (k = 0; k < m; k++) {
          if (cp == 1200) { bb_ch(&b, u[k] & 0xFF); bb_ch(&b, u[k] >> 8); }
          else            { bb_ch(&b, u[k] >> 8);   bb_ch(&b, u[k] & 0xFF); }
        }
      } else if (cp == 12000) {
        bb_ch(&b, c & 0xFF); bb_ch(&b, (c >> 8) & 0xFF);
        bb_ch(&b, (c >> 16) & 0xFF); bb_ch(&b, 0);
      } else {
        bb_ch(&b, 0); bb_ch(&b, (c >> 16) & 0xFF);
        bb_ch(&b, (c >> 8) & 0xFF); bb_ch(&b, c & 0xFF);
      }
    }
    return bb_done(&b, cb, err);
  }

  if (!IsValidCodePage(cp)) { set_err(err, CT_ERR_CODEPAGE); return NULL; }
  if (len == 0) return bb_done(&b, cb, err);

  if (strict) {
    if (cp == 54936) fl = WC_ERR_INVALID_CHARS;
    else { fl = WC_NO_BEST_FIT_CHARS; pUsed = &used; }
  }
  n = WideCharToMultiByte(cp, fl, s, len, NULL, 0, NULL, pUsed);
  if (n == 0 && fl && GetLastError() == ERROR_INVALID_FLAGS) {
    fl = 0;
    pUsed = NULL;
    n = WideCharToMultiByte(cp, 0, s, len, NULL, 0, NULL, NULL);
  }
  if (n <= 0) {
    set_err(err, (strict && GetLastError() == ERROR_NO_UNICODE_TRANSLATION)
                 ? CT_ERR_UNMAPPABLE : CT_ERR_CODEPAGE);
    return NULL;
  }
  if (!bb_grow(&b, (size_t)n)) return bb_done(&b, cb, err);
  used = FALSE;
  n = WideCharToMultiByte(cp, fl, s, len, (LPSTR)b.p, n, NULL, pUsed);
  if (n <= 0) { free(b.p); set_err(err, CT_ERR_CODEPAGE); return NULL; }
  b.n = (size_t)n;

  if (strict) {
    int wl = 0;
    WCHAR *w = used ? NULL : ct_from_bytes(b.p, b.n, cp, FALSE, &wl, NULL);
    BOOL same = w && wl == len && memcmp(w, s, (size_t)len * sizeof(WCHAR)) == 0;
    free(w);
    if (!same) { free(b.p); set_err(err, CT_ERR_UNMAPPABLE); return NULL; }
  }
  return bb_done(&b, cb, err);
}

// Bytes in cp -> text. strict fails with CT_ERR_INVALID_SEQ; lenient
// replaces bad sequences with U+FFFD.
static WCHAR *ct_from_bytes(const BYTE *p, size_t cb, UINT cp, BOOL strict,
                            int *outLen, int *err)
{
  WBuf b = { 0 };
  DWORD fl;
  int n;

  cp = ct_cp(cp);
  if (cp == 1200 || cp == 1201) {
    size_t i, units = cb / 2;
    if (strict && (cb & 1)) { set_err(err, CT_ERR_INVALID_SEQ); return NULL; }
    for (i = 0; i < units; i++) {
      UINT32 u = cp == 1200 ? (UINT32)(p[2*i] | (p[2*i+1] << 8)) : (UINT32)((p[2*i] << 8) | p[2*i+1]);
      if (IS_HIGH(u) && i + 1 < units) {
        UINT32 v = cp == 1200 ? (UINT32)(p[2*i+2] | (p[2*i+3] << 8)) : (UINT32)((p[2*i+2] << 8) | p[2*i+3]);
        if (IS_LOW(v)) { wb_ch(&b, u); wb_ch(&b, v); i++; continue; }
      }
      if (IS_SURR(u)) {
        if (strict) { free(b.p); set_err(err, CT_ERR_INVALID_SEQ); return NULL; }
        u = 0xFFFD;
      }
      wb_ch(&b, u);
    }
    if (cb & 1) wb_ch(&b, 0xFFFD);
    return wb_done(&b, outLen, err);
  }
  if (cp == 12000 || cp == 12001) {
    size_t i, units = cb / 4;
    if (strict && (cb & 3)) { set_err(err, CT_ERR_INVALID_SEQ); return NULL; }
    for (i = 0; i < units; i++) {
      const BYTE *q = p + 4 * i;
      UINT32 c = cp == 12000
        ? (UINT32)q[0] | ((UINT32)q[1] << 8) | ((UINT32)q[2] << 16) | ((UINT32)q[3] << 24)
        : (UINT32)q[3] | ((UINT32)q[2] << 8) | ((UINT32)q[1] << 16) | ((UINT32)q[0] << 24);
      if (c > 0x10FFFF || IS_SURR(c)) {
        if (strict) { free(b.p); set_err(err, CT_ERR_INVALID_SEQ); return NULL; }
        c = 0xFFFD;
      }
      wb_cp(&b, c);
    }
    if (cb & 3) wb_ch(&b, 0xFFFD);
    return wb_done(&b, outLen, err);
  }

  if (cb == 0) return wb_done(&b, outLen, err);
  if (cb > (size_t)INT_MAX) { set_err(err, CT_ERR_NOMEM); return NULL; }
  if (cp == CP_UTF8) {
    if (strict && !ct_utf8_valid(p, cb)) { set_err(err, CT_ERR_INVALID_SEQ); return NULL; }
  } else if (!IsValidCodePage(cp)) {
    set_err(err, CT_ERR_CODEPAGE);
    return NULL;
  }

  fl = strict ? MB_ERR_INVALID_CHARS : 0;
  n = MultiByteToWideChar(cp, fl, (LPCSTR)p, (int)cb, NULL, 0);
  if (n == 0 && fl && GetLastError() == ERROR_INVALID_FLAGS) {
    fl = 0;
    n = MultiByteToWideChar(cp, 0, (LPCSTR)p, (int)cb, NULL, 0);
  }
  if (n <= 0) {
    set_err(err, GetLastError() == ERROR_NO_UNICODE_TRANSLATION
                 ? CT_ERR_INVALID_SEQ : CT_ERR_CODEPAGE);
    return NULL;
  }
  if (!wb_grow(&b, (size_t)n)) return wb_done(&b, outLen, err);
  n = MultiByteToWideChar(cp, fl, (LPCSTR)p, (int)cb, b.p, n);
  if (n <= 0) { free(b.p); set_err(err, CT_ERR_CODEPAGE); return NULL; }
  b.n = (size_t)n;
  return wb_done(&b, outLen, err);
}

//-----------------------------------------------------------------------------
// URL
//-----------------------------------------------------------------------------

static BOOL url_unreserved(UINT32 c)
{
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
         c == '-' || c == '_' || c == '.' || c == '~';
}

WCHAR *CT_UrlEncode(const WCHAR *s, int len, BOOL component, int *outLen)
{
  WBuf b = { 0 };
  int i = 0;
  if (!ct_input(s, &len, NULL)) return NULL;
  while (i < len) {
    UINT32 c;
    BYTE t[4];
    int k, n;
    if (!component && s[i] == '%' && i + 2 < len && hexv(s[i+1]) >= 0 && hexv(s[i+2]) >= 0) {
      wb_n(&b, s + i, 3);
      i += 3;
      continue;
    }
    c = ct_next(s, len, &i);
    if (url_unreserved(c) || (!component && c && c < 0x80 && strchr(":/?#[]@!$&'()*+,;=", (int)c))) {
      wb_ch(&b, c);
      continue;
    }
    n = ct_utf8(c, t);
    for (k = 0; k < n; k++) {
      wb_ch(&b, '%');
      wb_ch(&b, (unsigned char)g_hexU[t[k] >> 4]);
      wb_ch(&b, (unsigned char)g_hexU[t[k] & 15]);
    }
  }
  return wb_done(&b, outLen, NULL);
}

WCHAR *CT_UrlDecode(const WCHAR *s, int len, BOOL plusAsSpace, UINT fallbackCP,
                    int *outLen)
{
  WBuf b = { 0 };
  BBuf run = { 0 };
  int i = 0;
  if (!ct_input(s, &len, NULL)) return NULL;
  while (i < len) {
    if (s[i] == '%' && i + 2 < len && hexv(s[i+1]) >= 0 && hexv(s[i+2]) >= 0) {
      int start = i;
      WCHAR *w;
      int wl = 0;
      run.n = 0;
      while (i + 2 < len && s[i] == '%' && hexv(s[i+1]) >= 0 && hexv(s[i+2]) >= 0) {
        bb_ch(&run, (UINT32)(hexv(s[i+1]) * 16 + hexv(s[i+2])));
        i += 3;
      }
      if (run.bad) break;
      w = ct_from_bytes(run.p, run.n,
                        ct_utf8_valid(run.p, run.n) ? CP_UTF8 : fallbackCP,
                        FALSE, &wl, NULL);
      if (w) { wb_n(&b, w, (size_t)wl); free(w); }
      else   wb_n(&b, s + start, (size_t)(i - start));
      continue;
    }
    wb_ch(&b, (plusAsSpace && s[i] == '+') ? ' ' : s[i]);
    i++;
  }
  if (run.bad) b.bad = TRUE;
  free(run.p);
  return wb_done(&b, outLen, NULL);
}

//-----------------------------------------------------------------------------
// Base64
//-----------------------------------------------------------------------------

WCHAR *CT_Base64Encode(const WCHAR *s, int len, UINT cp, BOOL urlSafe,
                       int wrapCols, int *outLen)
{
  static const char std[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  static const char url[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  const char *al = urlSafe ? url : std;
  WBuf b = { 0 };
  BYTE *p;
  size_t cb, i;
  int col = 0;
  char q[4];
  int nq, k;

  if (!ct_input(s, &len, NULL)) return NULL;
  p = ct_to_bytes(s, len, cp, FALSE, &cb, NULL);
  if (!p) return NULL;
  for (i = 0; i < cb; i += 3) {
    UINT32 v = (UINT32)p[i] << 16;
    size_t rem = cb - i;
    if (rem > 1) v |= (UINT32)p[i+1] << 8;
    if (rem > 2) v |= p[i+2];
    q[0] = al[(v >> 18) & 63];
    q[1] = al[(v >> 12) & 63];
    q[2] = rem > 1 ? al[(v >> 6) & 63] : '=';
    q[3] = rem > 2 ? al[v & 63] : '=';
    nq = 4;
    if (urlSafe) while (nq > 2 && q[nq-1] == '=') nq--;
    for (k = 0; k < nq; k++) {
      if (wrapCols > 0 && col == wrapCols) { wb_ch(&b, '\r'); wb_ch(&b, '\n'); col = 0; }
      wb_ch(&b, (unsigned char)q[k]);
      col++;
    }
  }
  free(p);
  return wb_done(&b, outLen, NULL);
}

static int b64v(WCHAR c)
{
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+' || c == '-') return 62;
  if (c == '/' || c == '_') return 63;
  return -1;
}

static BOOL is_ws(WCHAR c)
{
  return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v';
}

static BOOL ctl_bad(UINT32 c)
{
  return (c < 0x20 && c != '\t' && c != '\n' && c != '\r' && c != '\f' && c != '\v' && c != 0x1B) ||
         c == 0x7F;
}

static BOOL looks_binary(const BYTE *p, size_t n)
{
  size_t i, ctl = 0;
  for (i = 0; i < n; i++) {
    if (p[i] == 0) return TRUE;
    if (ctl_bad(p[i])) ctl++;
  }
  return ctl * 10 > n;
}

static BOOL looks_binary_w(const WCHAR *p, int n)
{
  int i, ctl = 0;
  for (i = 0; i < n; i++) {
    if (p[i] == 0) return TRUE;
    if (ctl_bad(p[i])) ctl++;
  }
  return ctl * 10 > n;
}

WCHAR *CT_Base64Decode(const WCHAR *s, int len, UINT preferCP, int *outLen,
                       int *err)
{
  BBuf b = { 0 };
  UINT32 acc = 0;
  int bits = 0, i;
  size_t nData = 0, nPad = 0, cb;
  BYTE *p;
  WCHAR *w = NULL;
  int wl = 0;

  if (outLen) *outLen = 0;
  if (!ct_input(s, &len, err)) return NULL;
  for (i = 0; i < len; i++) {
    WCHAR c = s[i];
    int v;
    if (is_ws(c)) continue;
    if (c == '=') { nPad++; continue; }
    v = b64v(c);
    if (v < 0 || nPad) { free(b.p); set_err(err, CT_ERR_BAD_BASE64); return NULL; }
    acc = (acc << 6) | (UINT32)v;
    bits += 6;
    nData++;
    if (bits >= 8) {
      bits -= 8;
      bb_ch(&b, (acc >> bits) & 0xFF);
      acc &= (1u << bits) - 1;
    }
  }
  if (nData % 4 == 1 || nPad > 2 || (nPad && (nData + nPad) % 4 != 0)) {
    free(b.p);
    set_err(err, CT_ERR_BAD_BASE64);
    return NULL;
  }
  p = bb_done(&b, &cb, err);
  if (!p) return NULL;

  preferCP = ct_cp(preferCP);
  if (cb >= 3 && p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF)
    w = ct_from_bytes(p + 3, cb - 3, CP_UTF8, FALSE, &wl, err);
  else if (cb >= 2 && p[0] == 0xFF && p[1] == 0xFE)
    w = ct_from_bytes(p + 2, cb - 2, 1200, FALSE, &wl, err);
  else if (cb >= 2 && p[0] == 0xFE && p[1] == 0xFF)
    w = ct_from_bytes(p + 2, cb - 2, 1201, FALSE, &wl, err);
  else if (preferCP == 1200 || preferCP == 1201 || preferCP == 12000 || preferCP == 12001) {
    w = ct_from_bytes(p, cb, preferCP, TRUE, &wl, NULL);
    if (w && looks_binary_w(w, wl)) { free(w); w = NULL; }
  }
  if (w) {
    free(p);
    if (looks_binary_w(w, wl)) { free(w); set_err(err, CT_ERR_BINARY); return NULL; }
    if (outLen) *outLen = wl;
    set_err(err, CT_OK);
    return w;
  }
  if (looks_binary(p, cb)) { free(p); set_err(err, CT_ERR_BINARY); return NULL; }
  if (ct_utf8_valid(p, cb))
    w = ct_from_bytes(p, cb, CP_UTF8, FALSE, outLen, err);
  else
    w = ct_from_bytes(p, cb, ct_is_unicode_cp(preferCP) ? CP_UTF8 : preferCP, FALSE, outLen, err);
  free(p);
  return w;
}

//-----------------------------------------------------------------------------
// Unicode escapes
//-----------------------------------------------------------------------------

WCHAR *CT_UnicodeEscape(const WCHAR *s, int len, int style, int *outLen)
{
  WBuf b = { 0 };
  int i = 0;
  if (!ct_input(s, &len, NULL)) return NULL;
  if (style < CT_UESC_JS || style > CT_UESC_HTMLDEC) return NULL;
  while (i < len) {
    UINT32 c = ct_next(s, len, &i);
    if (c < 0x80) { wb_ch(&b, c); continue; }
    switch (style) {
    case CT_UESC_JS:
      if (c >= 0x10000) {
        wb_a(&b, "\\u"); wb_hex(&b, 0xD800 + ((c - 0x10000) >> 10), 4);
        wb_a(&b, "\\u"); wb_hex(&b, 0xDC00 + ((c - 0x10000) & 0x3FF), 4);
      } else {
        wb_a(&b, "\\u"); wb_hex(&b, c, 4);
      }
      break;
    case CT_UESC_ES6:
      wb_a(&b, "\\u{"); wb_hex(&b, c, 1); wb_ch(&b, '}');
      break;
    case CT_UESC_PY:
      if (c >= 0x10000) { wb_a(&b, "\\U"); wb_hex(&b, c, 8); }
      else              { wb_a(&b, "\\u"); wb_hex(&b, c, 4); }
      break;
    case CT_UESC_HTMLHEX:
      wb_a(&b, "&#x"); wb_hex(&b, c, 1); wb_ch(&b, ';');
      break;
    default:
      wb_a(&b, "&#"); wb_dec(&b, c); wb_ch(&b, ';');
      break;
    }
  }
  return wb_done(&b, outLen, NULL);
}

// &#DEC; / &#xHEX; at s[i]. Values above U+10FFFF saturate to 0x110000.
static BOOL ent_num(const WCHAR *s, int len, int i, UINT32 *cp, int *end)
{
  int j = i + 2, nd = 0;
  BOOL hex;
  UINT32 v = 0;
  if (j >= len || s[i] != '&' || s[i+1] != '#') return FALSE;
  hex = s[j] == 'x' || s[j] == 'X';
  if (hex) j++;
  while (j < len) {
    int d = hex ? hexv(s[j]) : (s[j] >= '0' && s[j] <= '9' ? s[j] - '0' : -1);
    if (d < 0) break;
    v = v * (hex ? 16 : 10) + (UINT32)d;
    if (v > 0x10FFFF) v = 0x110000;
    j++;
    nd++;
  }
  if (!nd || j >= len || s[j] != ';') return FALSE;
  *cp = v;
  *end = j + 1;
  return TRUE;
}

// Fixed-width hex escape (\uXXXX, \UXXXXXXXX) at s[i].
static BOOL esc_fixed(const WCHAR *s, int len, int i, int nd, UINT32 *cp, int *end)
{
  int k;
  UINT32 v = 0;
  if (i + 2 + nd > len) return FALSE;
  for (k = 0; k < nd; k++) {
    int h = hexv(s[i + 2 + k]);
    if (h < 0) return FALSE;
    v = v * 16 + (UINT32)h;
  }
  if (v > 0x10FFFF) return FALSE;
  *cp = v;
  *end = i + 2 + nd;
  return TRUE;
}

// Any escape accepted by CT_UnicodeUnescape at s[i]; *cp may be a surrogate.
static BOOL ue_parse(const WCHAR *s, int len, int i, BOOL braces, UINT32 *cp, int *end)
{
  if (s[i] == '\\' && i + 1 < len) {
    if (s[i+1] == 'u' && braces && i + 2 < len && s[i+2] == '{') {
      int j = i + 3, nd = 0;
      UINT32 v = 0;
      while (j < len && nd < 8 && hexv(s[j]) >= 0) { v = v * 16 + (UINT32)hexv(s[j]); j++; nd++; }
      if (!nd || j >= len || s[j] != '}' || v > 0x10FFFF) return FALSE;
      *cp = v;
      *end = j + 1;
      return TRUE;
    }
    if (s[i+1] == 'u') return esc_fixed(s, len, i, 4, cp, end);
    if (s[i+1] == 'U') return esc_fixed(s, len, i, 8, cp, end);
    return FALSE;
  }
  if (s[i] == '&' && braces) return ent_num(s, len, i, cp, end);
  return FALSE;
}

// Decodes the escape at s[i], pairing a high-surrogate escape with a
// following low-surrogate escape. Returns FALSE for lone surrogates.
static BOOL ue_take(const WCHAR *s, int len, int i, BOOL braces, BOOL allowNul,
                    UINT32 *cp, int *end)
{
  UINT32 c, lo;
  int e, e2;
  if (!ue_parse(s, len, i, braces, &c, &e)) return FALSE;
  if (IS_HIGH(c)) {
    if (e < len && ue_parse(s, len, e, braces, &lo, &e2) && IS_LOW(lo)) {
      *cp = PAIR(c, lo);
      *end = e2;
      return TRUE;
    }
    return FALSE;
  }
  if (IS_SURR(c) || c > 0x10FFFF || (c == 0 && !allowNul)) return FALSE;
  *cp = c;
  *end = e;
  return TRUE;
}

WCHAR *CT_UnicodeUnescape(const WCHAR *s, int len, int *outLen)
{
  WBuf b = { 0 };
  int i = 0;
  if (!ct_input(s, &len, NULL)) return NULL;
  while (i < len) {
    UINT32 c;
    int e;
    if ((s[i] == '\\' || s[i] == '&') && ue_take(s, len, i, TRUE, FALSE, &c, &e)) {
      wb_cp(&b, c);
      i = e;
      continue;
    }
    if (s[i] == '\\' && i + 1 < len && s[i+1] == '\\') {
      wb_n(&b, s + i, 2);
      i += 2;
      continue;
    }
    wb_ch(&b, s[i++]);
  }
  return wb_done(&b, outLen, NULL);
}

//-----------------------------------------------------------------------------
// HTML entities
//-----------------------------------------------------------------------------

typedef struct { const char *name; unsigned short cp; } CT_ENTITY;

// HTML 4 named entities plus apos, sorted by strcmp (byte order).
static const CT_ENTITY g_ent[] = {
  {"AElig",198}, {"Aacute",193}, {"Acirc",194}, {"Agrave",192}, {"Alpha",913},
  {"Aring",197}, {"Atilde",195}, {"Auml",196}, {"Beta",914}, {"Ccedil",199},
  {"Chi",935}, {"Dagger",8225}, {"Delta",916}, {"ETH",208}, {"Eacute",201},
  {"Ecirc",202}, {"Egrave",200}, {"Epsilon",917}, {"Eta",919}, {"Euml",203},
  {"Gamma",915}, {"Iacute",205}, {"Icirc",206}, {"Igrave",204}, {"Iota",921},
  {"Iuml",207}, {"Kappa",922}, {"Lambda",923}, {"Mu",924}, {"Ntilde",209},
  {"Nu",925}, {"OElig",338}, {"Oacute",211}, {"Ocirc",212}, {"Ograve",210},
  {"Omega",937}, {"Omicron",927}, {"Oslash",216}, {"Otilde",213},
  {"Ouml",214}, {"Phi",934}, {"Pi",928}, {"Prime",8243}, {"Psi",936},
  {"Rho",929}, {"Scaron",352}, {"Sigma",931}, {"THORN",222}, {"Tau",932},
  {"Theta",920}, {"Uacute",218}, {"Ucirc",219}, {"Ugrave",217},
  {"Upsilon",933}, {"Uuml",220}, {"Xi",926}, {"Yacute",221}, {"Yuml",376},
  {"Zeta",918}, {"aacute",225}, {"acirc",226}, {"acute",180}, {"aelig",230},
  {"agrave",224}, {"alefsym",8501}, {"alpha",945}, {"amp",38}, {"and",8743},
  {"ang",8736}, {"apos",39}, {"aring",229}, {"asymp",8776}, {"atilde",227},
  {"auml",228}, {"bdquo",8222}, {"beta",946}, {"brvbar",166}, {"bull",8226},
  {"cap",8745}, {"ccedil",231}, {"cedil",184}, {"cent",162}, {"chi",967},
  {"circ",710}, {"clubs",9827}, {"cong",8773}, {"copy",169}, {"crarr",8629},
  {"cup",8746}, {"curren",164}, {"dArr",8659}, {"dagger",8224}, {"darr",8595},
  {"deg",176}, {"delta",948}, {"diams",9830}, {"divide",247}, {"eacute",233},
  {"ecirc",234}, {"egrave",232}, {"empty",8709}, {"emsp",8195}, {"ensp",8194},
  {"epsilon",949}, {"equiv",8801}, {"eta",951}, {"eth",240}, {"euml",235},
  {"euro",8364}, {"exist",8707}, {"fnof",402}, {"forall",8704},
  {"frac12",189}, {"frac14",188}, {"frac34",190}, {"frasl",8260},
  {"gamma",947}, {"ge",8805}, {"gt",62}, {"hArr",8660}, {"harr",8596},
  {"hearts",9829}, {"hellip",8230}, {"iacute",237}, {"icirc",238},
  {"iexcl",161}, {"igrave",236}, {"image",8465}, {"infin",8734}, {"int",8747},
  {"iota",953}, {"iquest",191}, {"isin",8712}, {"iuml",239}, {"kappa",954},
  {"lArr",8656}, {"lambda",955}, {"lang",9001}, {"laquo",171}, {"larr",8592},
  {"lceil",8968}, {"ldquo",8220}, {"le",8804}, {"lfloor",8970},
  {"lowast",8727}, {"loz",9674}, {"lrm",8206}, {"lsaquo",8249},
  {"lsquo",8216}, {"lt",60}, {"macr",175}, {"mdash",8212}, {"micro",181},
  {"middot",183}, {"minus",8722}, {"mu",956}, {"nabla",8711}, {"nbsp",160},
  {"ndash",8211}, {"ne",8800}, {"ni",8715}, {"not",172}, {"notin",8713},
  {"nsub",8836}, {"ntilde",241}, {"nu",957}, {"oacute",243}, {"ocirc",244},
  {"oelig",339}, {"ograve",242}, {"oline",8254}, {"omega",969},
  {"omicron",959}, {"oplus",8853}, {"or",8744}, {"ordf",170}, {"ordm",186},
  {"oslash",248}, {"otilde",245}, {"otimes",8855}, {"ouml",246}, {"para",182},
  {"part",8706}, {"permil",8240}, {"perp",8869}, {"phi",966}, {"pi",960},
  {"piv",982}, {"plusmn",177}, {"pound",163}, {"prime",8242}, {"prod",8719},
  {"prop",8733}, {"psi",968}, {"quot",34}, {"rArr",8658}, {"radic",8730},
  {"rang",9002}, {"raquo",187}, {"rarr",8594}, {"rceil",8969}, {"rdquo",8221},
  {"real",8476}, {"reg",174}, {"rfloor",8971}, {"rho",961}, {"rlm",8207},
  {"rsaquo",8250}, {"rsquo",8217}, {"sbquo",8218}, {"scaron",353},
  {"sdot",8901}, {"sect",167}, {"shy",173}, {"sigma",963}, {"sigmaf",962},
  {"sim",8764}, {"spades",9824}, {"sub",8834}, {"sube",8838}, {"sum",8721},
  {"sup",8835}, {"sup1",185}, {"sup2",178}, {"sup3",179}, {"supe",8839},
  {"szlig",223}, {"tau",964}, {"there4",8756}, {"theta",952},
  {"thetasym",977}, {"thinsp",8201}, {"thorn",254}, {"tilde",732},
  {"times",215}, {"trade",8482}, {"uArr",8657}, {"uacute",250}, {"uarr",8593},
  {"ucirc",251}, {"ugrave",249}, {"uml",168}, {"upsih",978}, {"upsilon",965},
  {"uuml",252}, {"weierp",8472}, {"xi",958}, {"yacute",253}, {"yen",165},
  {"yuml",255}, {"zeta",950}, {"zwj",8205}, {"zwnj",8204},
};

// windows-1252 meaning of &#128;..&#159; (HTML5 numeric reference rule).
static const unsigned short g_c1[32] = {
  0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
  0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
  0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
  0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178,
};

static int ent_lookup(const char *name)
{
  int lo = 0, hi = (int)(sizeof(g_ent) / sizeof(g_ent[0])) - 1;
  while (lo <= hi) {
    int mid = (lo + hi) / 2;
    int r = strcmp(name, g_ent[mid].name);
    if (r == 0) return g_ent[mid].cp;
    if (r < 0) hi = mid - 1; else lo = mid + 1;
  }
  return -1;
}

WCHAR *CT_HtmlEncode(const WCHAR *s, int len, BOOL nonAsciiToo, int *outLen)
{
  WBuf b = { 0 };
  int i = 0;
  if (!ct_input(s, &len, NULL)) return NULL;
  while (i < len) {
    int start = i;
    UINT32 c = ct_next(s, len, &i);
    switch (c) {
    case '&':  wb_a(&b, "&amp;");  break;
    case '<':  wb_a(&b, "&lt;");   break;
    case '>':  wb_a(&b, "&gt;");   break;
    case '"':  wb_a(&b, "&quot;"); break;
    case '\'': wb_a(&b, "&#39;");  break;
    default:
      if (nonAsciiToo && c >= 0x80 && !IS_SURR(c)) {
        wb_a(&b, "&#x"); wb_hex(&b, c, 1); wb_ch(&b, ';');
      } else
        wb_n(&b, s + start, (size_t)(i - start));
      break;
    }
  }
  return wb_done(&b, outLen, NULL);
}

WCHAR *CT_HtmlDecode(const WCHAR *s, int len, int *outLen)
{
  WBuf b = { 0 };
  int i = 0;
  if (!ct_input(s, &len, NULL)) return NULL;
  while (i < len) {
    if (s[i] == '&' && i + 1 < len) {
      UINT32 c;
      int e;
      if (s[i+1] == '#') {
        if (ue_take(s, len, i, TRUE, FALSE, &c, &e)) {
          if (c >= 0x80 && c <= 0x9F) c = g_c1[c - 0x80];
          wb_cp(&b, c);
          i = e;
          continue;
        }
      } else {
        char name[16];
        int j = i + 1, n = 0;
        while (j < len && n < (int)sizeof(name) - 1 &&
               ((s[j] >= 'a' && s[j] <= 'z') || (s[j] >= 'A' && s[j] <= 'Z') ||
                (s[j] >= '0' && s[j] <= '9')))
          name[n++] = (char)s[j++];
        name[n] = 0;
        if (n && j < len && s[j] == ';') {
          int v = ent_lookup(name);
          if (v >= 0) {
            wb_ch(&b, (UINT32)v);
            i = j + 1;
            continue;
          }
        }
      }
    }
    wb_ch(&b, s[i++]);
  }
  return wb_done(&b, outLen, NULL);
}

//-----------------------------------------------------------------------------
// C escapes
//-----------------------------------------------------------------------------

WCHAR *CT_CEscape(const WCHAR *s, int len, int *outLen)
{
  WBuf b = { 0 };
  int i;
  if (!ct_input(s, &len, NULL)) return NULL;
  for (i = 0; i < len; i++) {
    WCHAR c = s[i];
    WCHAR next = i + 1 < len ? s[i+1] : 0;
    switch (c) {
    case '\\': wb_a(&b, "\\\\"); continue;
    case '"':  wb_a(&b, "\\\""); continue;
    case '\'': wb_a(&b, "\\'");  continue;
    case '\n': wb_a(&b, "\\n");  continue;
    case '\r': wb_a(&b, "\\r");  continue;
    case '\t': wb_a(&b, "\\t");  continue;
    case 7:    wb_a(&b, "\\a");  continue;
    case 8:    wb_a(&b, "\\b");  continue;
    case 12:   wb_a(&b, "\\f");  continue;
    case 11:   wb_a(&b, "\\v");  continue;
    case 0:    wb_a(&b, (next >= '0' && next <= '7') ? "\\000" : "\\0"); continue;
    }
    if (c < 0x20 || c == 0x7F) {
      // \xNN would swallow a following hex digit in C, so use octal there.
      if (hexv(next) >= 0) {
        wb_ch(&b, '\\');
        wb_ch(&b, '0' + ((c >> 6) & 7));
        wb_ch(&b, '0' + ((c >> 3) & 7));
        wb_ch(&b, '0' + (c & 7));
      } else {
        wb_a(&b, "\\x");
        wb_hex(&b, c, 2);
      }
      continue;
    }
    wb_ch(&b, c);
  }
  return wb_done(&b, outLen, NULL);
}

WCHAR *CT_CUnescape(const WCHAR *s, int len, int *outLen)
{
  WBuf b = { 0 };
  int i = 0;
  if (!ct_input(s, &len, NULL)) return NULL;
  while (i < len) {
    WCHAR c;
    UINT32 v;
    int e;
    if (s[i] != '\\' || i + 1 >= len) { wb_ch(&b, s[i++]); continue; }
    c = s[i+1];
    switch (c) {
    case '\\': case '"': case '\'': case '?': wb_ch(&b, c); i += 2; continue;
    case 'n': wb_ch(&b, '\n'); i += 2; continue;
    case 'r': wb_ch(&b, '\r'); i += 2; continue;
    case 't': wb_ch(&b, '\t'); i += 2; continue;
    case 'a': wb_ch(&b, 7);    i += 2; continue;
    case 'b': wb_ch(&b, 8);    i += 2; continue;
    case 'f': wb_ch(&b, 12);   i += 2; continue;
    case 'v': wb_ch(&b, 11);   i += 2; continue;
    case 'e': wb_ch(&b, 27);   i += 2; continue;
    case 'x': {
      int j = i + 2, nd = 0;
      v = 0;
      while (nd < 2 && j < len && hexv(s[j]) >= 0) { v = v * 16 + (UINT32)hexv(s[j]); j++; nd++; }
      if (nd) { wb_ch(&b, v); i = j; continue; }
      break;
    }
    case 'u': case 'U':
      if (ue_take(s, len, i, FALSE, TRUE, &v, &e)) { wb_cp(&b, v); i = e; continue; }
      break;
    default:
      if (c >= '0' && c <= '7') {
        int j = i + 1, nd = 0;
        v = 0;
        while (nd < 3 && j < len && s[j] >= '0' && s[j] <= '7') { v = v * 8 + (UINT32)(s[j] - '0'); j++; nd++; }
        wb_ch(&b, v);
        i = j;
        continue;
      }
      break;
    }
    wb_n(&b, s + i, 2);
    i += 2;
  }
  return wb_done(&b, outLen, NULL);
}

//-----------------------------------------------------------------------------
// Hex bytes
//-----------------------------------------------------------------------------

WCHAR *CT_TextToHex(const WCHAR *s, int len, UINT cp, BOOL spaced, int *outLen)
{
  WBuf b = { 0 };
  BYTE *p;
  size_t cb, i;
  if (!ct_input(s, &len, NULL)) return NULL;
  p = ct_to_bytes(s, len, cp, FALSE, &cb, NULL);
  if (!p) return NULL;
  for (i = 0; i < cb; i++) {
    if (spaced && i) wb_ch(&b, ' ');
    wb_ch(&b, (unsigned char)g_hexU[p[i] >> 4]);
    wb_ch(&b, (unsigned char)g_hexU[p[i] & 15]);
  }
  free(p);
  return wb_done(&b, outLen, NULL);
}

WCHAR *CT_HexToText(const WCHAR *s, int len, UINT cp, int *outLen, int *err)
{
  BBuf b = { 0 };
  BYTE *p;
  size_t cb;
  int i = 0;
  WCHAR *w;

  if (outLen) *outLen = 0;
  if (!ct_input(s, &len, err)) return NULL;
  // Tokens: optional 0x / \x prefix, then an even run of hex digits, ended by
  // a separator, the end, or the backslash of the next "\x".
  while (i < len) {
    int nd = 0, hi = 0, code = CT_OK;
    if (is_ws(s[i]) || s[i] == ',' || s[i] == ';') { i++; continue; }
    if (i + 1 < len && (s[i] == '0' || s[i] == '\\') && (s[i+1] == 'x' || s[i+1] == 'X'))
      i += 2;
    while (i < len && hexv(s[i]) >= 0) {
      if (nd % 2 == 0) hi = hexv(s[i]);
      else bb_ch(&b, (UINT32)(hi * 16 + hexv(s[i])));
      nd++;
      i++;
    }
    if (nd == 0 || (i < len && !is_ws(s[i]) && s[i] != ',' && s[i] != ';' && s[i] != '\\'))
      code = CT_ERR_BAD_HEX;
    else if (nd % 2)
      code = CT_ERR_ODD_HEX;
    if (code) { free(b.p); set_err(err, code); return NULL; }
  }
  p = bb_done(&b, &cb, err);
  if (!p) return NULL;
  w = ct_from_bytes(p, cb, cp, FALSE, outLen, err);
  free(p);
  return w;
}

//-----------------------------------------------------------------------------
// Character info
//-----------------------------------------------------------------------------

static const char *const g_c0names[32] = {
  "NUL", "SOH", "STX", "ETX", "EOT", "ENQ", "ACK", "BEL",
  "BS",  "TAB", "LF",  "VT",  "FF",  "CR",  "SO",  "SI",
  "DLE", "DC1", "DC2", "DC3", "DC4", "NAK", "SYN", "ETB",
  "CAN", "EM",  "SUB", "ESC", "FS",  "GS",  "RS",  "US",
};

static const char *const g_c1names[32] = {
  "PAD", "HOP", "BPH", "NBH", "IND", "NEL", "SSA", "ESA",
  "HTS", "HTJ", "VTS", "PLD", "PLU", "RI",  "SS2", "SS3",
  "DCS", "PU1", "PU2", "STS", "CCH", "MW",  "SPA", "EPA",
  "SOS", "SGC", "SCI", "CSI", "ST",  "OSC", "PM",  "APC",
};

static const struct { UINT32 cp; const char *name; } g_special[] = {
  { 0x0020, "SPACE" }, { 0x007F, "DEL" }, { 0x00A0, "NBSP" }, { 0x00AD, "SHY" },
  { 0x034F, "CGJ" }, { 0x061C, "ALM" }, { 0x180E, "MVS" },
  { 0x2000, "NQSP" }, { 0x2001, "MQSP" }, { 0x2002, "ENSP" }, { 0x2003, "EMSP" },
  { 0x2004, "3/MSP" }, { 0x2005, "4/MSP" }, { 0x2006, "6/MSP" }, { 0x2007, "FSP" },
  { 0x2008, "PSP" }, { 0x2009, "THSP" }, { 0x200A, "HSP" }, { 0x200B, "ZWSP" },
  { 0x200C, "ZWNJ" }, { 0x200D, "ZWJ" }, { 0x200E, "LRM" }, { 0x200F, "RLM" },
  { 0x2028, "LSEP" }, { 0x2029, "PSEP" }, { 0x202A, "LRE" }, { 0x202B, "RLE" },
  { 0x202C, "PDF" }, { 0x202D, "LRO" }, { 0x202E, "RLO" }, { 0x202F, "NNBSP" },
  { 0x205F, "MMSP" }, { 0x2060, "WJ" }, { 0x2066, "LRI" }, { 0x2067, "RLI" },
  { 0x2068, "FSI" }, { 0x2069, "PDI" }, { 0x3000, "IDSP" }, { 0xFEFF, "BOM/ZWNBSP" },
};

static const char *ci_name(UINT32 c)
{
  size_t k;
  if (c < 0x20) return g_c0names[c];
  if (c >= 0x80 && c <= 0x9F) return g_c1names[c - 0x80];
  for (k = 0; k < sizeof(g_special) / sizeof(g_special[0]); k++)
    if (g_special[k].cp == c) return g_special[k].name;
  return NULL;
}

static const char *ci_cpname(UINT cp, char *buf)
{
  switch (cp) {
  case 936:   return "GBK";
  case 950:   return "Big5";
  case 932:   return "Shift-JIS";
  case 949:   return "EUC-KR";
  case 54936: return "GB18030";
  }
  {
    char t[12];
    int n = 0, k = 2;
    do { t[n++] = (char)('0' + cp % 10); cp /= 10; } while (cp);
    buf[0] = 'C';
    buf[1] = 'P';
    while (n) buf[k++] = t[--n];
    buf[k] = 0;
  }
  return buf;
}

static void wb_bytes(WBuf *b, const BYTE *p, size_t n)
{
  size_t i;
  for (i = 0; i < n; i++) {
    if (i) wb_ch(b, ' ');
    wb_ch(b, (unsigned char)g_hexU[p[i] >> 4]);
    wb_ch(b, (unsigned char)g_hexU[p[i] & 15]);
  }
}

int CT_CharInfo(UINT32 codepoint, UINT legacyCP, WCHAR out[128])
{
  WBuf b = { 0 };
  WCHAR w[2];
  int wn, n;
  const char *name;

  wb_a(&b, "U+");
  wb_hex(&b, codepoint, 4);
  wb_a(&b, "  ");
  if (codepoint > 0x10FFFF) wb_a(&b, "invalid");
  else if (IS_SURR(codepoint)) wb_a(&b, "surrogate");
  else {
    BYTE u8[4];
    if (codepoint >= 0x10000) {
      w[0] = (WCHAR)(0xD800 + ((codepoint - 0x10000) >> 10));
      w[1] = (WCHAR)(0xDC00 + ((codepoint - 0x10000) & 0x3FF));
      wn = 2;
    } else {
      w[0] = (WCHAR)codepoint;
      wn = 1;
    }
    name = ci_name(codepoint);
    if (name)
      wb_a(&b, name);
    else {
      WORD t = 0;
      // Show combining marks on a dotted circle so they stay visible.
      if (wn == 1 && GetStringTypeW(CT_CTYPE3, w, 1, &t) && (t & C3_NONSPACING) && !(t & C3_ALPHA))
        wb_ch(&b, 0x25CC);
      wb_n(&b, w, (size_t)wn);
    }
    wb_a(&b, "  UTF-8: ");
    wb_bytes(&b, u8, (size_t)ct_utf8(codepoint, u8));

    legacyCP = ct_cp(legacyCP);
    if (!ct_is_unicode_cp(legacyCP) && legacyCP != 65000) {
      size_t cb;
      BYTE *p = ct_to_bytes(w, wn, legacyCP, TRUE, &cb, NULL);
      if (p && cb) {
        char nb[16];
        wb_a(&b, "  ");
        wb_a(&b, ci_cpname(legacyCP, nb));
        wb_a(&b, ": ");
        wb_bytes(&b, p, cb);
      }
      free(p);
    }
  }
  if (b.bad || !b.p) { free(b.p); out[0] = 0; return 0; }
  n = b.n > 127 ? 127 : (int)b.n;
  memcpy(out, b.p, (size_t)n * sizeof(WCHAR));
  out[n] = 0;
  free(b.p);
  return n;
}

//-----------------------------------------------------------------------------
// Mojibake repair
//-----------------------------------------------------------------------------

WCHAR *CT_RepairMojibake(const WCHAR *s, int len, UINT wrongCP, UINT rightCP,
                         int *outLen, int *err)
{
  BYTE *p;
  size_t cb;
  WCHAR *w;
  if (outLen) *outLen = 0;
  if (!ct_input(s, &len, err)) return NULL;
  p = ct_to_bytes(s, len, wrongCP, TRUE, &cb, err);
  if (!p) return NULL;
  w = ct_from_bytes(p, cb, rightCP, TRUE, outLen, err);
  free(p);
  return w;
}

// 0 = not computed, 1 = rare, 2 = common.
static BYTE g_hanCache[0xA000 - 0x4E00];

static BOOL dbcs_code(UINT cp, WCHAR c, UINT *code)
{
  BYTE t[4];
  BOOL used = FALSE;
  int n = WideCharToMultiByte(cp, WC_NO_BEST_FIT_CHARS, &c, 1, (LPSTR)t, sizeof(t), NULL, &used);
  if (n != 2 || used) return FALSE;
  *code = ((UINT)t[0] << 8) | t[1];
  return TRUE;
}

// Frequent Han: GB2312 level 1, Big5 frequently-used block or JIS level 1.
static BOOL han_common(UINT32 c)
{
  BYTE *e = &g_hanCache[c - 0x4E00];
  if (!*e) {
    UINT k;
    BOOL common =
      (dbcs_code(936, (WCHAR)c, &k) && k >= 0xB0A1 && k <= 0xD7F9 && (k & 0xFF) >= 0xA1) ||
      (dbcs_code(950, (WCHAR)c, &k) && k >= 0xA440 && k <= 0xC67E) ||
      (dbcs_code(932, (WCHAR)c, &k) && k >= 0x889F && k <= 0x9872);
    *e = common ? 2 : 1;
  }
  return *e == 2;
}

enum { SC_NONE, SC_LATIN, SC_GREEK, SC_CYRILLIC, SC_CJK };

static int script_of(UINT32 c)
{
  if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
      (c >= 0xC0 && c <= 0x24F && c != 0xD7 && c != 0xF7))
    return SC_LATIN;
  if (c >= 0x370 && c <= 0x3FF) return SC_GREEK;
  if (c >= 0x400 && c <= 0x4FF) return SC_CYRILLIC;
  if ((c >= 0x3040 && c <= 0x30FF) || (c >= 0x3400 && c <= 0x9FFF) ||
      (c >= 0xAC00 && c <= 0xD7A3))
    return SC_CJK;
  return SC_NONE;
}

// What windows-1252 shows for a UTF-8 continuation byte (0x80-0xBF).
static BOOL is_cont_look(UINT32 c)
{
  int k;
  if (c >= 0xA0 && c <= 0xBF) return TRUE;
  for (k = 0; k < 32; k++)
    if (g_c1[k] == c && c >= 0x100) return TRUE;
  return FALSE;
}

// Per-char plausibility in tenths; *bad counts chars that never appear in
// clean text (C0/C1 controls, PUA, U+FFFD, lone surrogates).
static int char_score(UINT32 c, int *bad)
{
  if (c < 0x20) {
    if (c == '\t' || c == '\n' || c == '\r') return 5;
    (*bad)++;
    return -30;
  }
  if (c < 0x7F) {
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) return 10;
    return 5;
  }
  if (c <= 0x9F) { (*bad)++; return -30; }
  if (c <= 0xBF) return -10;
  if (c <= 0xFF) return (c == 0xD7 || c == 0xF7) ? -10 : 10;
  if (c <= 0x24F) return 5;
  if (c <= 0x36F) return -5;
  if (c <= 0x3FF) return 20;
  if (c <= 0x4FF) return 20;
  if (c < 0x2000) return 0;
  if (c <= 0x206F) {
    switch (c) {
    case 0x2002: case 0x2003: case 0x2009: case 0x2013: case 0x2014:
    case 0x2018: case 0x2019: case 0x201C: case 0x201D: case 0x2026:
      return 0;
    }
    return -10;
  }
  if (c == 0x20AC) return 0;
  if (c >= 0x2300 && c <= 0x23FF) return -15;
  if (c >= 0x2500 && c <= 0x259F) return -10;
  if (c < 0x2E80) return -5;
  if (c < 0x3000) return -10;
  if (c <= 0x303F) return 10;
  if (c <= 0x30FF) return 20;
  if (c < 0x3400) return -5;
  if (c < 0x4E00) return -10;
  if (c <= 0x9FFF) return han_common(c) ? 20 : -5;
  if (c < 0xAC00) return -10;
  if (c <= 0xD7A3) return 20;
  if (c < 0xF900) { (*bad)++; return -30; }
  if (c < 0xFF00) return -10;
  if (c <= 0xFF5E) return 8;
  if (c == 0xFFFD) { (*bad)++; return -30; }
  if (c <= 0xFFFF) return -10;
  if (c >= 0x1F000 && c <= 0x1FAFF) return 5;
  return -10;
}

// Average plausibility in tenths per code point. Adjacent-pair penalties
// catch the usual mojibake shapes: "Ã©" / "â€™" (UTF-8 seen as 1252), a
// lowercase letter followed by an accented capital, and letters of
// different scripts glued together ("caf茅", "cafй").
static int plausibility(const WCHAR *s, int len, int *bad)
{
  int i = 0, n = 0, prev = SC_NONE;
  UINT32 pc = 0;
  long total = 0;
  *bad = 0;
  while (i < len) {
    UINT32 c = ct_next(s, len, &i);
    int sc = script_of(c);
    if (IS_SURR(c)) { (*bad)++; total -= 30; }
    else total += char_score(c, bad);
    if (sc != SC_NONE && prev != SC_NONE && sc != prev)
      total -= (sc == SC_CJK || prev == SC_CJK) ? 40 : 20;
    if (is_cont_look(c) && ((pc >= 0xC2 && pc <= 0xF4) || is_cont_look(pc)))
      total -= 15;
    if (c >= 0xC0 && c <= 0xDE && c != 0xD7 &&
        ((pc >= 'a' && pc <= 'z') || (pc >= 0xDF && pc <= 0xFF && pc != 0xF7)))
      total -= 15;
    prev = sc;
    pc = c;
    n++;
  }
  return n ? (int)(total / n) : 0;
}

BOOL CT_SuggestMojibakeRepair(const WCHAR *s, int len, UINT *wrongCP,
                              UINT *rightCP)
{
  static const UINT pairs[][2] = {
    { 936, 65001 }, { 65001, 936 }, { 1252, 65001 }, { 1252, 936 },
    { 950, 65001 }, { 932, 65001 }, { 936, 950 }, { 1252, 1251 },
    { 437, 65001 },
  };
  int k, inScore, inBad, best = INT_MIN, i;
  BOOL found = FALSE, nonAscii = FALSE;

  if (!ct_input(s, &len, NULL) || len == 0) return FALSE;
  // U+FFFD means bytes were already lost; no pair can restore them.
  for (i = 0; i < len; i++) {
    if (s[i] == 0xFFFD) return FALSE;
    if (s[i] >= 0x80) nonAscii = TRUE;
  }
  if (!nonAscii) return FALSE;

  // Judge a prefix of long texts, cut before an ASCII char so no multi-byte
  // sequence is split.
  if (len > 8192) {
    int cut = 8192;
    while (cut > 4096 && s[cut] >= 0x80) cut--;
    if (cut > 4096) len = cut;
  }

  inScore = plausibility(s, len, &inBad);
  for (k = 0; k < (int)(sizeof(pairs) / sizeof(pairs[0])); k++) {
    int wl = 0, sc, bad;
    WCHAR *w = CT_RepairMojibake(s, len, pairs[k][0], pairs[k][1], &wl, NULL);
    if (!w) continue;
    if (wl == len && memcmp(w, s, (size_t)len * sizeof(WCHAR)) == 0) { free(w); continue; }
    sc = plausibility(w, wl, &bad);
    free(w);
    // Must beat the input by a margin and be plausible on its own.
    if (bad > inBad || sc < inScore + 5 || sc < 5) continue;
    if (sc > best) {
      best = sc;
      found = TRUE;
      if (wrongCP) *wrongCP = pairs[k][0];
      if (rightCP) *rightCP = pairs[k][1];
    }
  }
  return found;
}

//-----------------------------------------------------------------------------
// Normalization
//-----------------------------------------------------------------------------

typedef int (WINAPI *PFN_NormalizeString)(int, LPCWSTR, int, LPWSTR, int);

static PFN_NormalizeString ct_norm_fn(void)
{
  static PFN_NormalizeString fn;
  static volatile LONG tried;
  if (!tried) {
    HMODULE h = GetModuleHandleW(L"kernel32.dll");
    FARPROC p = h ? GetProcAddress(h, "NormalizeString") : NULL;
    if (!p) {
      // Full system path: never load Normaliz.dll from the current directory.
      WCHAR path[MAX_PATH + 16];
      UINT n = GetSystemDirectoryW(path, MAX_PATH);
      if (n && n < MAX_PATH) {
        wcscat(path, L"\\Normaliz.dll");
        h = LoadLibraryW(path);
        if (h) p = GetProcAddress(h, "NormalizeString");
      }
    }
    fn = (PFN_NormalizeString)(void (*)(void))p;
    InterlockedExchange(&tried, 1);
  }
  return fn;
}

WCHAR *CT_Normalize(const WCHAR *s, int len, int form, int *outLen, int *err)
{
  PFN_NormalizeString fn;
  int est, tries;

  if (outLen) *outLen = 0;
  if (form != CT_NFC && form != CT_NFD && form != CT_NFKC && form != CT_NFKD) {
    set_err(err, CT_ERR_ARG);
    return NULL;
  }
  if (!ct_input(s, &len, err)) return NULL;
  fn = ct_norm_fn();
  if (!fn) { set_err(err, CT_ERR_UNSUPPORTED); return NULL; }
  if (len == 0) return ct_empty(outLen, err);

  est = fn(form, s, len, NULL, 0);
  for (tries = 0; tries < 10 && est > 0; tries++) {
    WCHAR *buf = (WCHAR *)malloc(((size_t)est + 1) * sizeof(WCHAR));
    int n;
    DWORD e;
    if (!buf) { set_err(err, CT_ERR_NOMEM); return NULL; }
    n = fn(form, s, len, buf, est);
    if (n > 0) {
      buf[n] = 0;
      if (outLen) *outLen = n;
      set_err(err, CT_OK);
      return buf;
    }
    e = GetLastError();
    free(buf);
    if (e != ERROR_INSUFFICIENT_BUFFER) { est = 0; break; }
    est = (-n > est) ? -n : est * 2;
  }
  set_err(err, GetLastError() == ERROR_NO_UNICODE_TRANSLATION ? CT_ERR_INVALID_SEQ : CT_ERR_ARG);
  return NULL;
}

//-----------------------------------------------------------------------------
// Digests
//-----------------------------------------------------------------------------

BOOL CT_Digest(const BYTE *data, size_t len, int alg, char hexOut[65])
{
  HCRYPTPROV prov = 0;
  HCRYPTHASH hash = 0;
  ALG_ID id;
  DWORD want, cb, k;
  BYTE h[32];
  BOOL ok = FALSE;

  hexOut[0] = 0;
  switch (alg) {
  case CT_MD5:    id = CALG_MD5;     want = 16; break;
  case CT_SHA1:   id = CALG_SHA1;    want = 20; break;
  case CT_SHA256: id = CALG_SHA_256; want = 32; break;
  default: return FALSE;
  }
  if (!data && len) return FALSE;
  if (!CryptAcquireContextW(&prov, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT))
    return FALSE;
  if (CryptCreateHash(prov, id, 0, 0, &hash)) {
    ok = TRUE;
    while (ok && len) {
      DWORD chunk = len > 0x40000000 ? 0x40000000 : (DWORD)len;
      ok = CryptHashData(hash, data, chunk, 0);
      data += chunk;
      len -= chunk;
    }
    cb = sizeof(h);
    if (ok) ok = CryptGetHashParam(hash, HP_HASHVAL, h, &cb, 0) && cb == want;
    if (ok) {
      for (k = 0; k < cb; k++) {
        hexOut[2*k]     = g_hexL[h[k] >> 4];
        hexOut[2*k + 1] = g_hexL[h[k] & 15];
      }
      hexOut[2*cb] = 0;
    }
    CryptDestroyHash(hash);
  }
  CryptReleaseContext(prov, 0);
  return ok;
}

BOOL CT_DigestText(const WCHAR *s, int len, UINT cp, int alg, char hexOut[65])
{
  size_t cb;
  BYTE *p;
  BOOL ok;
  hexOut[0] = 0;
  if (!ct_input(s, &len, NULL)) return FALSE;
  p = ct_to_bytes(s, len, cp, FALSE, &cb, NULL);
  if (!p) return FALSE;
  ok = CT_Digest(p, cb, alg, hexOut);
  free(p);
  return ok;
}
