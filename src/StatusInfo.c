/******************************************************************************
*
* notepad2md
*
* StatusInfo.c
*   Status bar counters, caret character info, invisible characters and
*   invalid UTF-8 navigation. See StatusInfo.h.
*
******************************************************************************/
#include <windows.h>
#include <commctrl.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <shlwapi.h>
#include "scintilla.h"
#include "helpers.h"
#include "resource.h"
#include "TextTools.h"
#include "CodecTools.h"
#include "Encoding.h"
#include "StatusInfo.h"

BOOL SI_IsInvisible(UINT cp)
{
  return cp == 0x00AD || cp == 0x061C || cp == 0x180E ||
         (cp >= 0x200B && cp <= 0x200F) ||
         (cp >= 0x202A && cp <= 0x202E) ||
         (cp >= 0x2060 && cp <= 0x2064) ||
         (cp >= 0x2066 && cp <= 0x206F) ||
         cp == 0xFEFF;
}

static UINT si_TextCP(HWND hwnd)
{
  UINT cp = (UINT)SendMessage(hwnd,SCI_GETCODEPAGE,0,0);
  if (cp == SC_CP_UTF8)
    return CP_UTF8;
  return cp ? cp : CP_ACP;
}

static const BYTE *si_Text(HWND hwnd,int *pLen)
{
  *pLen = (int)SendMessage(hwnd,SCI_GETLENGTH,0,0);
  return (const BYTE *)SendMessage(hwnd,SCI_GETCHARACTERPOINTER,0,0);
}

// Returns the byte length of an invisible character encoded at p, or 0.
static int si_InvisibleAt(const BYTE *p,int n)
{
  UINT c;
  if (n >= 2 && (p[0] == 0xC2 || p[0] == 0xD8) && (p[1] & 0xC0) == 0x80) {
    c = ((p[0] & 0x1F) << 6) | (p[1] & 0x3F);
    return SI_IsInvisible(c) ? 2 : 0;
  }
  if (n >= 3 && (p[0] == 0xE1 || p[0] == 0xE2 || p[0] == 0xEF) &&
      (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) {
    c = ((p[0] & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F);
    return SI_IsInvisible(c) ? 3 : 0;
  }
  return 0;
}

static int si_WideSpaceAt(const BYTE *p,int n);

static void si_AddCounts(TT_COUNTS *sum,const BYTE *p,int cb,UINT cp)
{
  TT_COUNTS c;
  WCHAR *w;
  int cw;
  if (cb <= 0)
    return;
  cw = MultiByteToWideChar(cp,0,(LPCSTR)p,cb,NULL,0);
  if (cw <= 0)
    return;
  w = (WCHAR *)malloc((size_t)cw * sizeof(WCHAR));
  if (!w)
    return;
  MultiByteToWideChar(cp,0,(LPCSTR)p,cb,w,cw);
  TT_CountText(w,cw,&c);
  free(w);
  sum->cjk += c.cjk;
  sum->words += c.words;
  sum->wordsTotal += c.wordsTotal;
  sum->chars += c.chars;
  sum->charsNoSpace += c.charsNoSpace;
  sum->lines += c.lines;
}

BOOL SI_CountText(HWND hwnd,BOOL *pbSel,TT_COUNTS *pc)
{
  int len, i, n, total = 0;
  const BYTE *p;
  UINT cp = si_TextCP(hwnd);

  memset(pc,0,sizeof(*pc));
  n = (int)SendMessage(hwnd,SCI_GETSELECTIONS,0,0);
  for (i = 0; i < n; i++)
    total += (int)SendMessage(hwnd,SCI_GETSELECTIONNEND,i,0) -
             (int)SendMessage(hwnd,SCI_GETSELECTIONNSTART,i,0);
  *pbSel = (total > 0);

  p = si_Text(hwnd,&len);
  if ((*pbSel ? total : len) > SI_COUNT_LIMIT || !p)
    return FALSE;

  if (!*pbSel) {
    si_AddCounts(pc,p,len,cp);
    return TRUE;
  }
  for (i = 0; i < n; i++) {
    int a = (int)SendMessage(hwnd,SCI_GETSELECTIONNSTART,i,0);
    int b = (int)SendMessage(hwnd,SCI_GETSELECTIONNEND,i,0);
    if (a >= 0 && b <= len && b > a)
      si_AddCounts(pc,p + a,b - a,cp);
  }
  return TRUE;
}

BOOL SI_NumberStats(HWND hwnd,TT_NUMSTATS *pn)
{
  int a, b, cw;
  const BYTE *p;
  int len;
  WCHAR *w;
  UINT cp = si_TextCP(hwnd);

  memset(pn,0,sizeof(*pn));
  if (SendMessage(hwnd,SCI_GETSELECTIONS,0,0) != 1)
    return FALSE;
  a = (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);
  b = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0);
  if (b <= a || b - a > SI_NUMSTATS_LIMIT)
    return FALSE;
  p = si_Text(hwnd,&len);
  if (!p || b > len)
    return FALSE;
  cw = MultiByteToWideChar(cp,0,(LPCSTR)p + a,b - a,NULL,0);
  if (cw <= 0)
    return FALSE;
  w = (WCHAR *)malloc((size_t)cw * sizeof(WCHAR));
  if (!w)
    return FALSE;
  MultiByteToWideChar(cp,0,(LPCSTR)p + a,b - a,w,cw);
  TT_NumberStats(w,cw,pn);
  free(w);
  return TRUE;
}

// Up to 6 significant digits, no trailing zeros (wsprintf has no %g).
void SI_FormatNumber(double v,WCHAR *out,int cch)
{
  char buf[64];
  WCHAR *pw;
  _snprintf(buf,sizeof(buf),"%.6g",v);
  buf[sizeof(buf) - 1] = 0;
  MultiByteToWideChar(CP_ACP,0,buf,-1,out,cch);
  pw = out;
  if (*pw == L'-')
    pw++;
  if (!StrChrW(pw,L'e') && !StrChrW(pw,L'.'))
    FormatNumberStr(pw);
}

void SI_CountEol(HWND hwnd,size_t *crlf,size_t *lf,size_t *cr)
{
  int len;
  const BYTE *p = si_Text(hwnd,&len);
  if (!p || len <= 0) {
    *crlf = *lf = *cr = 0;
    return;
  }
  Enc_CountEol(p,(size_t)len,crlf,lf,cr);
}

// Uses SCI_GETCHARAT instead of SCI_GETCHARACTERPOINTER: this runs on every
// caret move, and the pointer call moves the gap buffer.
void SI_CharInfo(HWND hwnd,int iPos,UINT legacyCP,WCHAR out[128])
{
  int len, iNext, cb, k;
  UINT cp = si_TextCP(hwnd);
  char b[4];
  WCHAR w[4];
  int cw;
  UINT c;

  out[0] = 0;
  len = (int)SendMessage(hwnd,SCI_GETLENGTH,0,0);
  if (iPos < 0 || iPos >= len)
    return;

  b[0] = (char)SendMessage(hwnd,SCI_GETCHARAT,iPos,0);
  // CR+LF is one Scintilla position step; describe the CR only.
  if (b[0] == '\r' || b[0] == '\n') {
    CT_CharInfo((BYTE)b[0],legacyCP,out);
    return;
  }

  iNext = (int)SendMessage(hwnd,SCI_POSITIONAFTER,iPos,0);
  cb = iNext - iPos;
  if (cb <= 0 || cb > 4)
    cb = 1;
  for (k = 1; k < cb; k++)
    b[k] = (char)SendMessage(hwnd,SCI_GETCHARAT,iPos + k,0);

  cw = MultiByteToWideChar(cp,MB_ERR_INVALID_CHARS,b,cb,w,COUNTOF(w));
  if (cw <= 0) {
    WCHAR tch[96];
    GetString(IDS_SI_INVALIDBYTE,tch,COUNTOF(tch));
    wsprintf(out,L"0x%02X  ",(BYTE)b[0]);
    StrCatBuff(out,tch,128);
    return;
  }
  c = w[0];
  if (cw >= 2 && w[0] >= 0xD800 && w[0] <= 0xDBFF && w[1] >= 0xDC00 && w[1] <= 0xDFFF)
    c = 0x10000 + ((w[0] - 0xD800) << 10) + (w[1] - 0xDC00);
  CT_CharInfo(c,legacyCP,out);
}

void SI_MarkInvisible(HWND hwnd,BOOL bOn)
{
  int len, i;
  const BYTE *p;

  SendMessage(hwnd,SCI_INDICSETSTYLE,SI_INVISIBLE_INDICATOR,INDIC_BOX);
  SendMessage(hwnd,SCI_INDICSETFORE,SI_INVISIBLE_INDICATOR,(LPARAM)RGB(230,0,0));
  SendMessage(hwnd,SCI_SETINDICATORCURRENT,SI_INVISIBLE_INDICATOR,0);
  SendMessage(hwnd,SCI_SETINDICATORVALUE,1,0);

  p = si_Text(hwnd,&len);
  SendMessage(hwnd,SCI_INDICATORCLEARRANGE,0,len);
  if (!bOn || !p || len > SI_COUNT_LIMIT ||
      SendMessage(hwnd,SCI_GETCODEPAGE,0,0) != SC_CP_UTF8)
    return;

  // Fill calls do not move the gap, so p stays valid during the loop.
  for (i = 0; i < len; ) {
    int k = 0;
    if (p[i] >= 0xC2) {
      k = si_InvisibleAt(p + i,len - i);
      if (!k)
        k = si_WideSpaceAt(p + i,len - i);
    }
    if (k) {
      SendMessage(hwnd,SCI_INDICATORFILLRANGE,i,k);
      i += k;
    }
    else
      i++;
  }
}

// NBSP (C2 A0) or ideographic space (E3 80 80): returns byte length, or 0.
static int si_WideSpaceAt(const BYTE *p,int n)
{
  if (n >= 2 && p[0] == 0xC2 && p[1] == 0xA0)
    return 2;
  if (n >= 3 && p[0] == 0xE3 && p[1] == 0x80 && p[2] == 0x80)
    return 3;
  return 0;
}

static int si_Rewrite(HWND hwnd,BOOL bSpaces);

int SI_RemoveInvisible(HWND hwnd)
{
  return si_Rewrite(hwnd,FALSE);
}

int SI_NbspToSpace(HWND hwnd)
{
  return si_Rewrite(hwnd,TRUE);
}

BOOL SI_CopyToClipboard(HWND hwnd,LPCWSTR text)
{
  HGLOBAL h;
  WCHAR *p;
  size_t cb = (lstrlen(text) + 1) * sizeof(WCHAR);
  if (!OpenClipboard(hwnd))
    return FALSE;
  EmptyClipboard();
  h = GlobalAlloc(GMEM_MOVEABLE,cb);
  if (h && (p = (WCHAR *)GlobalLock(h)) != NULL) {
    CopyMemory(p,text,cb);
    GlobalUnlock(h);
    if (!SetClipboardData(CF_UNICODETEXT,h))
      GlobalFree(h);
  }
  else if (h)
    GlobalFree(h);
  CloseClipboard();
  return TRUE;
}

// bSpaces=FALSE: drop invisible characters (a BOM at offset 0 is kept);
// bSpaces=TRUE: NBSP / U+3000 become an ASCII space.
static int si_Rewrite(HWND hwnd,BOOL bSpaces)
{
  int len, iStart, iEnd, iCur, iAnchor, i, o, removed = 0, beforeCur = 0, beforeAnchor = 0;
  BOOL bSel;
  const BYTE *p;
  char *buf;

  if (SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0) == SC_SEL_RECTANGLE)
    return -1;
  if (SendMessage(hwnd,SCI_GETCODEPAGE,0,0) != SC_CP_UTF8)
    return 0;

  iStart = (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);
  iEnd = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0);
  iCur = (int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0);
  iAnchor = (int)SendMessage(hwnd,SCI_GETANCHOR,0,0);
  p = si_Text(hwnd,&len);
  bSel = (iEnd > iStart);
  if (!bSel) {
    iStart = 0;
    iEnd = len;
  }
  if (!p || iEnd <= iStart)
    return 0;

  buf = (char *)malloc((size_t)(iEnd - iStart) + 1);
  if (!buf)
    return 0;
  for (i = iStart, o = 0; i < iEnd; ) {
    int k = 0;
    if (p[i] >= 0xC2)
      k = bSpaces ? si_WideSpaceAt(p + i,iEnd - i) : si_InvisibleAt(p + i,iEnd - i);
    if (k && !bSpaces && i == 0 && p[0] == 0xEF)
      k = 0;  // leading BOM
    if (k && i + k <= iEnd) {
      int d = bSpaces ? k - 1 : k;
      removed++;
      if (i < iCur) beforeCur += d;
      if (i < iAnchor) beforeAnchor += d;
      if (bSpaces)
        buf[o++] = ' ';
      i += k;
    }
    else
      buf[o++] = (char)p[i++];
  }
  buf[o] = 0;

  if (removed) {
    SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);
    SendMessage(hwnd,SCI_SETTARGETSTART,iStart,0);
    SendMessage(hwnd,SCI_SETTARGETEND,iEnd,0);
    SendMessage(hwnd,SCI_REPLACETARGET,o,(LPARAM)buf);
    SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);
    if (bSel)
      SendMessage(hwnd,SCI_SETSEL,iStart,iStart + o);
    else
      SendMessage(hwnd,SCI_SETSEL,iAnchor - beforeAnchor,iCur - beforeCur);
  }
  free(buf);
  return removed;
}

int SI_NextInvalidUtf8(HWND hwnd)
{
  int len, from, at;
  const BYTE *p;

  if (SendMessage(hwnd,SCI_GETCODEPAGE,0,0) != SC_CP_UTF8)
    return -1;
  p = si_Text(hwnd,&len);
  if (!p || len <= 0)
    return 0;
  from = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0);
  at = (from < len) ? Enc_FindInvalidUtf8(p,(size_t)len,(size_t)from) : -1;
  if (at < 0 && from > 0)
    at = Enc_FindInvalidUtf8(p,(size_t)len,0);
  if (at < 0)
    return 0;
  SendMessage(hwnd,SCI_SETSEL,at,at + 1);
  SendMessage(hwnd,SCI_SCROLLCARET,0,0);
  return 1;
}
