/******************************************************************************
*
* notepad2md
*
* TextCmd.c
*   Edit-menu glue for the pure text modules TextTools (TT_*) and
*   CodecTools (CT_*): read the selection or document, call the module,
*   write the result back as one undo step. Also the Filter Lines,
*   Repair Mojibake and Digest dialogs.
*
******************************************************************************/
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <commctrl.h>
#include <shlwapi.h>
#include <stdlib.h>
#include <string.h>
#include "scintilla.h"
#include "scilexer.h"
#include "notepad2.h"
#include "edit.h"
#include "dialogs.h"
#include "helpers.h"
#include "resource.h"
#include "TextTools.h"
#include "CodecTools.h"
#include "TextCmd.h"


extern NP2ENCODING mEncoding[];
#include "DocTabs.h"


typedef struct {
  int  iMode;    // function-specific option (case style, form, flag, ...)
  UINT cp;
  BOOL bWhole;   // with no selection, apply to the whole document
  BOOL bTT;      // result comes from TextTools (TT_Free), else CodecTools
  int  err;      // CT_ERR_* reported by the function
} TCCTX;

typedef struct {
  int    iStart, iEnd;   // byte range in the document
  BOOL   bWhole;
  UINT   cp;
  char  *pb;             // raw bytes of the range, cb long
  int    cb;
  WCHAR *pw;
  int    cchW;
} TCTEXT;


static void TC_FreeText(TCTEXT *pt)
{
  if (pt->pb) free(pt->pb);
  if (pt->pw) free(pt->pw);
  pt->pb = NULL;
  pt->pw = NULL;
}


//=============================================================================
//
//  TC_GetText()
//
//  Selection, or the whole document when nothing is selected and bAllowWhole.
//  Returns FALSE when there is nothing to work on (the caller does nothing).
//
static BOOL TC_GetText(HWND hwnd,BOOL bAllowWhole,BOOL bAllowEmpty,TCTEXT *pt)
{
  int iSelStart = (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);
  int iSelEnd   = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0);

  ZeroMemory(pt,sizeof(*pt));
  pt->cp = (UINT)SendMessage(hwnd,SCI_GETCODEPAGE,0,0);

  if (iSelEnd > iSelStart) {
    if (SC_SEL_RECTANGLE == SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0)) {
      MsgBox(MBINFO,IDS_SELRECT);
      return FALSE;
    }
    pt->iStart = iSelStart;
    pt->iEnd   = iSelEnd;
    pt->cb     = iSelEnd - iSelStart;
    pt->pb     = malloc((size_t)pt->cb + 2);
    if (!pt->pb)
      return FALSE;
    SendMessage(hwnd,SCI_GETSELTEXT,0,(LPARAM)pt->pb);
  }
  else {
    if (!bAllowWhole)
      return FALSE;
    pt->bWhole = TRUE;
    pt->iStart = 0;
    pt->iEnd   = (int)SendMessage(hwnd,SCI_GETLENGTH,0,0);
    pt->cb     = pt->iEnd;
    if (pt->cb == 0 && !bAllowEmpty)
      return FALSE;
    pt->pb = malloc((size_t)pt->cb + 2);
    if (!pt->pb)
      return FALSE;
    SendMessage(hwnd,SCI_GETTEXT,(WPARAM)(pt->cb + 1),(LPARAM)pt->pb);
  }
  pt->pb[pt->cb] = 0;

  pt->pw = malloc(((size_t)pt->cb + 1) * sizeof(WCHAR));
  if (!pt->pw) {
    TC_FreeText(pt);
    return FALSE;
  }
  pt->cchW = (pt->cb > 0) ?
    MultiByteToWideChar(pt->cp,0,pt->pb,pt->cb,pt->pw,pt->cb + 1) : 0;
  if (pt->cb > 0 && pt->cchW == 0) {
    TC_FreeText(pt);
    return FALSE;
  }
  pt->pw[pt->cchW] = 0;
  return TRUE;
}


//=============================================================================
//
//  TC_PutText()
//
//  Replaces the range from TC_GetText() with pw as one undo step. A
//  selection stays selected; for the whole document the caret keeps its
//  line and column. Asks first if an ANSI editor would lose characters.
//
static BOOL TC_PutText(HWND hwnd,const TCTEXT *pt,const WCHAR *pw,int cchW)
{
  BOOL  bLost = FALSE;
  BOOL *pbLost = (pt->cp == SC_CP_UTF8) ? NULL : &bLost;
  char *pb;
  int   cb;

  if (cchW == pt->cchW && memcmp(pw,pt->pw,(size_t)cchW * sizeof(WCHAR)) == 0)
    return FALSE;

  cb = (cchW > 0) ? WideCharToMultiByte(pt->cp,0,pw,cchW,NULL,0,NULL,pbLost) : 0;
  if (cchW > 0 && cb == 0)
    return FALSE;
  if (bLost && MsgBox(MBYESNO,IDS_TC_LOSSY) != IDYES)
    return FALSE;

  pb = malloc((size_t)cb + 1);
  if (!pb)
    return FALSE;
  if (cb > 0)
    WideCharToMultiByte(pt->cp,0,pw,cchW,pb,cb,NULL,NULL);
  pb[cb] = 0;

  if (pt->bWhole) {
    int iCur   = (int)SendMessage(hwnd,SCI_GETCURRENTPOS,0,0);
    int iLine  = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iCur,0);
    int iCol   = (int)SendMessage(hwnd,SCI_GETCOLUMN,(WPARAM)iCur,0);
    int iFirst = (int)SendMessage(hwnd,SCI_GETFIRSTVISIBLELINE,0,0);
    int iLines, iPos;

    SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);
    SendMessage(hwnd,SCI_SETTARGETSTART,0,0);
    SendMessage(hwnd,SCI_SETTARGETEND,(WPARAM)SendMessage(hwnd,SCI_GETLENGTH,0,0),0);
    SendMessage(hwnd,SCI_REPLACETARGET,(WPARAM)cb,(LPARAM)pb);
    iLines = (int)SendMessage(hwnd,SCI_GETLINECOUNT,0,0);
    if (iLine >= iLines)
      iLine = iLines - 1;
    iPos = (int)SendMessage(hwnd,SCI_FINDCOLUMN,(WPARAM)iLine,(LPARAM)iCol);
    SendMessage(hwnd,SCI_SETSEL,(WPARAM)iPos,(LPARAM)iPos);
    SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);
    SendMessage(hwnd,SCI_SETFIRSTVISIBLELINE,(WPARAM)iFirst,0);
  }
  else {
    SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);
    SendMessage(hwnd,SCI_SETTARGETSTART,(WPARAM)pt->iStart,0);
    SendMessage(hwnd,SCI_SETTARGETEND,(WPARAM)pt->iEnd,0);
    SendMessage(hwnd,SCI_REPLACETARGET,(WPARAM)cb,(LPARAM)pb);
    SendMessage(hwnd,SCI_SETSEL,(WPARAM)pt->iStart,(LPARAM)(pt->iStart + cb));
    SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);
    EditEnsureSelectionVisible(hwnd);
  }

  free(pb);
  return TRUE;
}


static void TC_ErrorText(int err,LPWSTR psz,int cch)
{
  if (err < CT_ERR_NOMEM || err > CT_ERR_UNSUPPORTED || !GetString(IDS_TC_ERR_BASE + err,psz,cch))
    wsprintf(psz,L"#%i",err);
}


static void TC_ReportError(int err)
{
  WCHAR wsz[256];
  TC_ErrorText(err,wsz,COUNTOF(wsz));
  MsgBox(MBINFO,IDS_TC_ERROR,wsz);
}


//=============================================================================
//
//  TC_TransformSelection()
//
//  ctx must point to a TCCTX.
//
static BOOL TC_TransformSelection(HWND hwndEdit,WCHAR* (*fn)(const WCHAR*,int,void*,int*),void *ctx)
{
  TCCTX *pc = (TCCTX *)ctx;
  TCTEXT t;
  WCHAR *pr;
  int    cchR = 0;
  BOOL   bDone = FALSE;

  if (!TC_GetText(hwndEdit,pc->bWhole,FALSE,&t))
    return FALSE;

  pc->err = CT_OK;
  pr = fn(t.pw,t.cchW,ctx,&cchR);
  if (pr) {
    bDone = TC_PutText(hwndEdit,&t,pr,cchR);
    if (pc->bTT)
      TT_Free(pr);
    else
      CT_Free(pr);
  }
  else if (pc->err != CT_OK)
    TC_ReportError(pc->err);

  TC_FreeText(&t);
  return bDone;
}


//=============================================================================
//
//  Adapters: (text, length, ctx, outLen) -> module call
//
#define TC_C(c) ((TCCTX *)(c))

static WCHAR *fnNaming(const WCHAR *s,int n,void *c,int *o)    { return TT_ConvertNaming(s,n,TC_C(c)->iMode,o); }
static WCHAR *fnTimestamp(const WCHAR *s,int n,void *c,int *o) { (void)c; return TT_ConvertTimestamp(s,n,o); }
static WCHAR *fnCjkSpace(const WCHAR *s,int n,void *c,int *o)  { (void)c; return TT_CjkSpacing(s,n,o); }
static WCHAR *fnPunctZh(const WCHAR *s,int n,void *c,int *o)   { (void)c; return TT_PunctToChinese(s,n,o); }
static WCHAR *fnPunctEn(const WCHAR *s,int n,void *c,int *o)   { (void)c; return TT_PunctToEnglish(s,n,o); }
static WCHAR *fnHalf(const WCHAR *s,int n,void *c,int *o)      { (void)c; return TT_ToHalfWidth(s,n,o); }
static WCHAR *fnFull(const WCHAR *s,int n,void *c,int *o)      { (void)c; return TT_ToFullWidth(s,n,o); }
static WCHAR *fnChinese(const WCHAR *s,int n,void *c,int *o)   { return TT_ChineseConvert(s,n,TC_C(c)->iMode,o); }
static WCHAR *fnNormalize(const WCHAR *s,int n,void *c,int *o) { return CT_Normalize(s,n,TC_C(c)->iMode,o,&TC_C(c)->err); }
static WCHAR *fnUrlEnc(const WCHAR *s,int n,void *c,int *o)    { return CT_UrlEncode(s,n,TC_C(c)->iMode,o); }
static WCHAR *fnUrlDec(const WCHAR *s,int n,void *c,int *o)    { return CT_UrlDecode(s,n,FALSE,TC_C(c)->cp,o); }
static WCHAR *fnB64Enc(const WCHAR *s,int n,void *c,int *o)    { return CT_Base64Encode(s,n,TC_C(c)->cp,TC_C(c)->iMode,0,o); }
static WCHAR *fnB64Dec(const WCHAR *s,int n,void *c,int *o)    { return CT_Base64Decode(s,n,TC_C(c)->cp,o,&TC_C(c)->err); }
static WCHAR *fnUEsc(const WCHAR *s,int n,void *c,int *o)      { return CT_UnicodeEscape(s,n,TC_C(c)->iMode,o); }
static WCHAR *fnUUnesc(const WCHAR *s,int n,void *c,int *o)    { (void)c; return CT_UnicodeUnescape(s,n,o); }
static WCHAR *fnHtmlEnc(const WCHAR *s,int n,void *c,int *o)   { return CT_HtmlEncode(s,n,TC_C(c)->iMode,o); }
static WCHAR *fnHtmlDec(const WCHAR *s,int n,void *c,int *o)   { (void)c; return CT_HtmlDecode(s,n,o); }
static WCHAR *fnCEsc(const WCHAR *s,int n,void *c,int *o)      { (void)c; return CT_CEscape(s,n,o); }
static WCHAR *fnCUnesc(const WCHAR *s,int n,void *c,int *o)    { (void)c; return CT_CUnescape(s,n,o); }
static WCHAR *fnHexEnc(const WCHAR *s,int n,void *c,int *o)    { return CT_TextToHex(s,n,TC_C(c)->cp,TRUE,o); }
static WCHAR *fnHexDec(const WCHAR *s,int n,void *c,int *o)    { return CT_HexToText(s,n,TC_C(c)->cp,o,&TC_C(c)->err); }


//=============================================================================
//
//  Filter Lines
//
static WCHAR s_wszFilter[512];
static BOOL  s_bFilterRegex  = FALSE;
static BOOL  s_bFilterCase   = FALSE;
static BOOL  s_bFilterRemove = FALSE;

static INT_PTR CALLBACK TC_FilterDlgProc(HWND hwnd,UINT umsg,WPARAM wParam,LPARAM lParam)
{
  (void)lParam;
  switch (umsg) {
    case WM_INITDIALOG:
      SendDlgItemMessage(hwnd,IDC_TC_FILTERTEXT,EM_LIMITTEXT,COUNTOF(s_wszFilter) - 1,0);
      SetDlgItemText(hwnd,IDC_TC_FILTERTEXT,s_wszFilter);
      CheckDlgButton(hwnd,IDC_TC_FILTERREGEX,s_bFilterRegex ? BST_CHECKED : BST_UNCHECKED);
      CheckDlgButton(hwnd,IDC_TC_FILTERCASE,s_bFilterCase ? BST_CHECKED : BST_UNCHECKED);
      CheckRadioButton(hwnd,IDC_TC_FILTERKEEP,IDC_TC_FILTERREMOVE,
        s_bFilterRemove ? IDC_TC_FILTERREMOVE : IDC_TC_FILTERKEEP);
      SendDlgItemMessage(hwnd,IDC_TC_FILTERTEXT,EM_SETSEL,0,-1);
      CenterDlgInParent(hwnd);
      return TRUE;

    case WM_COMMAND:
      switch (LOWORD(wParam)) {
        case IDOK: {
            WCHAR wsz[COUNTOF(s_wszFilter)];
            GetDlgItemText(hwnd,IDC_TC_FILTERTEXT,wsz,COUNTOF(wsz));
            if (!wsz[0]) {
              MessageBeep(MB_OK);
              SetFocus(GetDlgItem(hwnd,IDC_TC_FILTERTEXT));
              break;
            }
            lstrcpyn(s_wszFilter,wsz,COUNTOF(s_wszFilter));
            s_bFilterRegex  = IsDlgButtonChecked(hwnd,IDC_TC_FILTERREGEX) == BST_CHECKED;
            s_bFilterCase   = IsDlgButtonChecked(hwnd,IDC_TC_FILTERCASE) == BST_CHECKED;
            s_bFilterRemove = IsDlgButtonChecked(hwnd,IDC_TC_FILTERREMOVE) == BST_CHECKED;
            EndDialog(hwnd,IDOK);
          }
          break;
        case IDCANCEL:
          EndDialog(hwnd,IDCANCEL);
          break;
      }
      return TRUE;
  }
  return FALSE;
}


// Keeps or removes the lines covering the selection (all lines if nothing is
// selected) that contain the last filter pattern. Returns removed line count.
static int TC_FilterLines(HWND hwnd)
{
  UINT  cp = (UINT)SendMessage(hwnd,SCI_GETCODEPAGE,0,0);
  int   iSelStart = (int)SendMessage(hwnd,SCI_GETSELECTIONSTART,0,0);
  int   iSelEnd   = (int)SendMessage(hwnd,SCI_GETSELECTIONEND,0,0);
  int   iLines    = (int)SendMessage(hwnd,SCI_GETLINECOUNT,0,0);
  int   iLen      = (int)SendMessage(hwnd,SCI_GETLENGTH,0,0);
  BOOL  bSel      = iSelEnd > iSelStart;
  int   l0, l1, l, iRangeStart, iRangeEnd, cbOut = 0, nRemoved = 0;
  int   fuFlags;
  char  szPat[COUNTOF(s_wszFilter) * 4];
  char *pOut;

  if (bSel && SC_SEL_RECTANGLE == SendMessage(hwnd,SCI_GETSELECTIONMODE,0,0)) {
    MsgBox(MBINFO,IDS_SELRECT);
    return -1;
  }

  if (!WideCharToMultiByte(cp,0,s_wszFilter,-1,szPat,sizeof(szPat),NULL,NULL) || !szPat[0])
    return -1;

  if (bSel) {
    l0 = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelStart,0);
    l1 = (int)SendMessage(hwnd,SCI_LINEFROMPOSITION,(WPARAM)iSelEnd,0);
    // a selection ending at column 0 does not include that line
    if (l1 > l0 && iSelEnd == (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)l1,0))
      l1--;
  }
  else {
    l0 = 0;
    l1 = iLines - 1;
    // the empty "line" after a final line break is not a line
    if (l1 > 0 && (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)l1,0) == iLen)
      l1--;
  }

  iRangeStart = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)l0,0);
  iRangeEnd   = (l1 + 1 < iLines) ? (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)(l1 + 1),0) : iLen;

  pOut = malloc((size_t)(iRangeEnd - iRangeStart) + 2);
  if (!pOut)
    return -1;

  fuFlags = (s_bFilterCase ? SCFIND_MATCHCASE : 0) |
            (s_bFilterRegex ? (SCFIND_REGEXP | SCFIND_POSIX) : 0);

  for (l = l0; l <= l1; l++) {
    int iLineStart = (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)l,0);
    int iLineEnd   = (int)SendMessage(hwnd,SCI_GETLINEENDPOSITION,(WPARAM)l,0);
    int iNext      = (l + 1 < iLines) ? (int)SendMessage(hwnd,SCI_POSITIONFROMLINE,(WPARAM)(l + 1),0) : iLen;
    struct TextToFind ttf;
    BOOL bMatch;

    ttf.chrg.cpMin = iLineStart;
    ttf.chrg.cpMax = iLineEnd;
    ttf.lpstrText  = szPat;
    bMatch = SendMessage(hwnd,SCI_FINDTEXT,(WPARAM)fuFlags,(LPARAM)&ttf) >= 0;

    if (bMatch != s_bFilterRemove) {
      struct TextRange tr;
      tr.chrg.cpMin = iLineStart;
      tr.chrg.cpMax = iNext;
      tr.lpstrText  = pOut + cbOut;
      if (iNext > iLineStart)
        SendMessage(hwnd,SCI_GETTEXTRANGE,0,(LPARAM)&tr);
      cbOut += iNext - iLineStart;
    }
    else
      nRemoved++;
  }

  if (nRemoved > 0) {
    SendMessage(hwnd,SCI_BEGINUNDOACTION,0,0);
    SendMessage(hwnd,SCI_SETTARGETSTART,(WPARAM)iRangeStart,0);
    SendMessage(hwnd,SCI_SETTARGETEND,(WPARAM)iRangeEnd,0);
    SendMessage(hwnd,SCI_REPLACETARGET,(WPARAM)cbOut,(LPARAM)pOut);
    if (bSel)
      SendMessage(hwnd,SCI_SETSEL,(WPARAM)iRangeStart,(LPARAM)(iRangeStart + cbOut));
    else
      SendMessage(hwnd,SCI_SETSEL,(WPARAM)iRangeStart,(LPARAM)iRangeStart);
    SendMessage(hwnd,SCI_ENDUNDOACTION,0,0);
    EditEnsureSelectionVisible(hwnd);
  }

  free(pOut);
  return nRemoved;
}


static void TC_FilterLinesCmd(HWND hwndParent,HWND hwnd)
{
  int n;

  if (IDOK != ThemedDialogBoxParam(g_hInstance,MAKEINTRESOURCE(IDD_FILTERLINES),
                hwndParent,TC_FilterDlgProc,0))
    return;

  BeginWaitCursor();
  n = TC_FilterLines(hwnd);
  EndWaitCursor();

  if (n >= 0)
    InfoBox(0,L"MsgFilterLinesCount",IDS_TC_FILTERCOUNT,n);
}


//=============================================================================
//
//  Repair Mojibake
//
static const struct { UINT cp; LPCWSTR name; } s_mojiCP[] = {
  { 936,   L"GBK (936)" },
  { 65001, L"UTF-8 (65001)" },
  { 1252,  L"Windows-1252" },
  { 950,   L"Big5 (950)" },
  { 932,   L"Shift-JIS (932)" },
  { 949,   L"EUC-KR (949)" },
  { 1251,  L"Windows-1251" },
  { 437,   L"OEM 437" },
};

typedef struct {
  const TCTEXT *pt;
  WCHAR *pResult;
  int    cchResult;
} TCMOJI;

#define TC_PREVIEW_CHARS 500

static UINT TC_ComboCP(HWND hwnd,int id)
{
  LRESULT i = SendDlgItemMessage(hwnd,id,CB_GETCURSEL,0,0);
  if (i == CB_ERR)
    return 0;
  return (UINT)SendDlgItemMessage(hwnd,id,CB_GETITEMDATA,(WPARAM)i,0);
}

static void TC_ComboSelectCP(HWND hwnd,int id,UINT cp)
{
  int i;
  for (i = 0; i < (int)COUNTOF(s_mojiCP); i++) {
    if (s_mojiCP[i].cp == cp) {
      SendDlgItemMessage(hwnd,id,CB_SETCURSEL,(WPARAM)i,0);
      return;
    }
  }
}

static void TC_MojiUpdate(HWND hwnd,TCMOJI *pm)
{
  int err = CT_OK;
  UINT cpWrong = TC_ComboCP(hwnd,IDC_TC_MOJIWRONG);
  UINT cpRight = TC_ComboCP(hwnd,IDC_TC_MOJIRIGHT);

  if (pm->pResult) {
    CT_Free(pm->pResult);
    pm->pResult = NULL;
  }
  pm->cchResult = 0;

  if (cpWrong && cpRight && cpWrong != cpRight)
    pm->pResult = CT_RepairMojibake(pm->pt->pw,pm->pt->cchW,cpWrong,cpRight,&pm->cchResult,&err);
  else
    err = CT_ERR_ARG;

  if (pm->pResult) {
    // edit controls need CRLF to break lines
    WCHAR wsz[TC_PREVIEW_CHARS * 2 + 8];
    int i, j = 0;
    for (i = 0; i < pm->cchResult && i < TC_PREVIEW_CHARS; i++) {
      WCHAR c = pm->pResult[i];
      if (c == L'\n' && (i == 0 || pm->pResult[i-1] != L'\r'))
        wsz[j++] = L'\r';
      else if (c == L'\0')
        c = L' ';
      wsz[j++] = c;
      if (c == L'\r' && (i + 1 >= pm->cchResult || pm->pResult[i+1] != L'\n'))
        wsz[j++] = L'\n';
    }
    if (i < pm->cchResult) {
      wsz[j++] = L'.';
      wsz[j++] = L'.';
      wsz[j++] = L'.';
    }
    wsz[j] = 0;
    SetDlgItemText(hwnd,IDC_TC_MOJIPREVIEW,wsz);
  }
  else {
    WCHAR wsz[256];
    TC_ErrorText(err,wsz,COUNTOF(wsz));
    SetDlgItemText(hwnd,IDC_TC_MOJIPREVIEW,wsz);
  }
  EnableWindow(GetDlgItem(hwnd,IDOK),pm->pResult != NULL);
}

static INT_PTR CALLBACK TC_MojiDlgProc(HWND hwnd,UINT umsg,WPARAM wParam,LPARAM lParam)
{
  TCMOJI *pm = (TCMOJI *)GetWindowLongPtr(hwnd,DWLP_USER);

  switch (umsg) {
    case WM_INITDIALOG: {
        UINT cpWrong = 936, cpRight = 65001;
        int i;
        pm = (TCMOJI *)lParam;
        SetWindowLongPtr(hwnd,DWLP_USER,(LONG_PTR)pm);
        for (i = 0; i < (int)COUNTOF(s_mojiCP); i++) {
          SendDlgItemMessage(hwnd,IDC_TC_MOJIWRONG,CB_ADDSTRING,0,(LPARAM)s_mojiCP[i].name);
          SendDlgItemMessage(hwnd,IDC_TC_MOJIWRONG,CB_SETITEMDATA,(WPARAM)i,(LPARAM)s_mojiCP[i].cp);
          SendDlgItemMessage(hwnd,IDC_TC_MOJIRIGHT,CB_ADDSTRING,0,(LPARAM)s_mojiCP[i].name);
          SendDlgItemMessage(hwnd,IDC_TC_MOJIRIGHT,CB_SETITEMDATA,(WPARAM)i,(LPARAM)s_mojiCP[i].cp);
        }
        if (!CT_SuggestMojibakeRepair(pm->pt->pw,pm->pt->cchW,&cpWrong,&cpRight)) {
          cpWrong = 936;
          cpRight = 65001;
        }
        TC_ComboSelectCP(hwnd,IDC_TC_MOJIWRONG,cpWrong);
        TC_ComboSelectCP(hwnd,IDC_TC_MOJIRIGHT,cpRight);
        TC_MojiUpdate(hwnd,pm);
        CenterDlgInParent(hwnd);
      }
      return TRUE;

    case WM_COMMAND:
      switch (LOWORD(wParam)) {
        case IDC_TC_MOJIWRONG:
        case IDC_TC_MOJIRIGHT:
          if (HIWORD(wParam) == CBN_SELCHANGE)
            TC_MojiUpdate(hwnd,pm);
          break;
        case IDOK:
          if (pm->pResult)
            EndDialog(hwnd,IDOK);
          break;
        case IDCANCEL:
          EndDialog(hwnd,IDCANCEL);
          break;
      }
      return TRUE;
  }
  return FALSE;
}

static void TC_MojibakeCmd(HWND hwndParent,HWND hwnd)
{
  TCTEXT t;
  TCMOJI m;

  if (!TC_GetText(hwnd,TRUE,FALSE,&t))
    return;

  m.pt = &t;
  m.pResult = NULL;
  m.cchResult = 0;

  if (IDOK == ThemedDialogBoxParam(g_hInstance,MAKEINTRESOURCE(IDD_MOJIBAKE),
                hwndParent,TC_MojiDlgProc,(LPARAM)&m) && m.pResult)
    TC_PutText(hwnd,&t,m.pResult,m.cchResult);

  if (m.pResult)
    CT_Free(m.pResult);
  TC_FreeText(&t);
}


//=============================================================================
//
//  Digest
//
enum { TC_DIG_ASSAVED = 0, TC_DIG_UTF8, TC_DIG_ANSI, TC_DIG_UTF16LE };

static void TC_DigestUpdate(HWND hwnd,const TCTEXT *pt)
{
  static const int idEdit[3] = { IDC_TC_MD5, IDC_TC_SHA1, IDC_TC_SHA256 };
  int  iSrc = (int)SendDlgItemMessage(hwnd,IDC_TC_DIGESTCP,CB_GETCURSEL,0,0);
  UINT cp = 0;
  BOOL bRaw = FALSE;
  int  alg;

  switch (iSrc) {
    case TC_DIG_UTF8:    cp = CP_UTF8; break;
    case TC_DIG_ANSI:    cp = GetACP(); break;
    case TC_DIG_UTF16LE: cp = 1200; break;
    default: {
        UINT uFlags = mEncoding[boundDoc->encoding].uFlags;
        if (uFlags & NCP_UNICODE)
          cp = (uFlags & NCP_UNICODE_REVERSE) ? 1201 : 1200;
        else if (uFlags & NCP_8BIT)
          cp = mEncoding[boundDoc->encoding].uCodePage;
        else
          bRaw = TRUE;   // UTF-8 or ANSI: the editor buffer is what gets saved
      }
      break;
  }

  for (alg = CT_MD5; alg <= CT_SHA256; alg++) {
    char  hex[65];
    WCHAR whex[65];
    BOOL  ok = bRaw ? CT_Digest((const BYTE *)pt->pb,(size_t)pt->cb,alg,hex)
                    : CT_DigestText(pt->pw,pt->cchW,cp,alg,hex);
    if (ok)
      MultiByteToWideChar(CP_ACP,0,hex,-1,whex,COUNTOF(whex));
    else
      lstrcpy(whex,L"-");
    SetDlgItemText(hwnd,idEdit[alg],whex);
  }
}

static void TC_CopyEdit(HWND hwnd,int id)
{
  SendDlgItemMessage(hwnd,id,EM_SETSEL,0,-1);
  SendDlgItemMessage(hwnd,id,WM_COPY,0,0);
}

static INT_PTR CALLBACK TC_DigestDlgProc(HWND hwnd,UINT umsg,WPARAM wParam,LPARAM lParam)
{
  const TCTEXT *pt = (const TCTEXT *)GetWindowLongPtr(hwnd,DWLP_USER);

  switch (umsg) {
    case WM_INITDIALOG: {
        WCHAR wsz[128];
        pt = (const TCTEXT *)lParam;
        SetWindowLongPtr(hwnd,DWLP_USER,(LONG_PTR)pt);
        if (!GetString(IDS_TC_DIGEST_ASSAVED,wsz,COUNTOF(wsz)))
          lstrcpy(wsz,L"Document bytes as saved");
        SendDlgItemMessage(hwnd,IDC_TC_DIGESTCP,CB_ADDSTRING,0,(LPARAM)wsz);
        SendDlgItemMessage(hwnd,IDC_TC_DIGESTCP,CB_ADDSTRING,0,(LPARAM)L"UTF-8");
        wsprintf(wsz,L"ANSI (%u)",GetACP());
        SendDlgItemMessage(hwnd,IDC_TC_DIGESTCP,CB_ADDSTRING,0,(LPARAM)wsz);
        SendDlgItemMessage(hwnd,IDC_TC_DIGESTCP,CB_ADDSTRING,0,(LPARAM)L"UTF-16LE");
        SendDlgItemMessage(hwnd,IDC_TC_DIGESTCP,CB_SETCURSEL,TC_DIG_ASSAVED,0);
        TC_DigestUpdate(hwnd,pt);
        CenterDlgInParent(hwnd);
      }
      return TRUE;

    case WM_COMMAND:
      switch (LOWORD(wParam)) {
        case IDC_TC_DIGESTCP:
          if (HIWORD(wParam) == CBN_SELCHANGE)
            TC_DigestUpdate(hwnd,pt);
          break;
        case IDC_TC_COPYMD5:    TC_CopyEdit(hwnd,IDC_TC_MD5);    break;
        case IDC_TC_COPYSHA1:   TC_CopyEdit(hwnd,IDC_TC_SHA1);   break;
        case IDC_TC_COPYSHA256: TC_CopyEdit(hwnd,IDC_TC_SHA256); break;
        case IDOK:
        case IDCANCEL:
          EndDialog(hwnd,IDCANCEL);
          break;
      }
      return TRUE;
  }
  return FALSE;
}

static void TC_DigestCmd(HWND hwndParent,HWND hwnd)
{
  TCTEXT t;

  if (!TC_GetText(hwnd,TRUE,TRUE,&t))
    return;

  ThemedDialogBoxParam(g_hInstance,MAKEINTRESOURCE(IDD_DIGEST),
    hwndParent,TC_DigestDlgProc,(LPARAM)&t);

  TC_FreeText(&t);
}


//=============================================================================
//
//  TextCmd_Run()
//
void TextCmd_Run(HWND hwndParent,HWND hwndEdit,int iCmd)
{
  TCCTX c;
  WCHAR *(*fn)(const WCHAR*,int,void*,int*) = NULL;

  ZeroMemory(&c,sizeof(c));

  switch (iCmd) {
    case IDM_EDIT_CASE_CAMEL:    fn = fnNaming; c.bTT = TRUE; c.iMode = TT_CASE_CAMEL;    break;
    case IDM_EDIT_CASE_PASCAL:   fn = fnNaming; c.bTT = TRUE; c.iMode = TT_CASE_PASCAL;   break;
    case IDM_EDIT_CASE_SNAKE:    fn = fnNaming; c.bTT = TRUE; c.iMode = TT_CASE_SNAKE;    break;
    case IDM_EDIT_CASE_KEBAB:    fn = fnNaming; c.bTT = TRUE; c.iMode = TT_CASE_KEBAB;    break;
    case IDM_EDIT_CASE_CONSTANT: fn = fnNaming; c.bTT = TRUE; c.iMode = TT_CASE_CONSTANT; break;
    case IDM_EDIT_TIMESTAMP:     fn = fnTimestamp; c.bTT = TRUE; break;

    case IDM_EDIT_TOHALFWIDTH:   fn = fnHalf;     c.bTT = TRUE; c.bWhole = TRUE; break;
    case IDM_EDIT_TOFULLWIDTH:   fn = fnFull;     c.bTT = TRUE; c.bWhole = TRUE; break;
    case IDM_EDIT_TOTRADITIONAL: fn = fnChinese;  c.bTT = TRUE; c.bWhole = TRUE; c.iMode = TRUE;  break;
    case IDM_EDIT_TOSIMPLIFIED:  fn = fnChinese;  c.bTT = TRUE; c.bWhole = TRUE; c.iMode = FALSE; break;
    case IDM_EDIT_CJKSPACING:    fn = fnCjkSpace; c.bTT = TRUE; c.bWhole = TRUE; break;
    case IDM_EDIT_PUNCT_ZH:      fn = fnPunctZh;  c.bTT = TRUE; c.bWhole = TRUE; break;
    case IDM_EDIT_PUNCT_EN:      fn = fnPunctEn;  c.bTT = TRUE; c.bWhole = TRUE; break;

    case IDM_EDIT_NORM_NFC:      fn = fnNormalize; c.bWhole = TRUE; c.iMode = CT_NFC;  break;
    case IDM_EDIT_NORM_NFD:      fn = fnNormalize; c.bWhole = TRUE; c.iMode = CT_NFD;  break;
    case IDM_EDIT_NORM_NFKC:     fn = fnNormalize; c.bWhole = TRUE; c.iMode = CT_NFKC; break;
    case IDM_EDIT_NORM_NFKD:     fn = fnNormalize; c.bWhole = TRUE; c.iMode = CT_NFKD; break;

    case IDM_EDIT_URLENCODE:     fn = fnUrlEnc; c.iMode = TRUE;  break;
    case IDM_EDIT_URLENCODEFULL: fn = fnUrlEnc; c.iMode = FALSE; break;
    case IDM_EDIT_URLDECODE:     fn = fnUrlDec; c.cp = GetACP(); break;

    case IDM_EDIT_BASE64ENC_UTF8: fn = fnB64Enc; c.cp = CP_UTF8;  break;
    case IDM_EDIT_BASE64ENC_ANSI: fn = fnB64Enc; c.cp = GetACP(); break;
    case IDM_EDIT_BASE64ENC_URL:  fn = fnB64Enc; c.cp = CP_UTF8; c.iMode = TRUE; break;
    case IDM_EDIT_BASE64DEC:      fn = fnB64Dec; c.cp = GetACP(); break;

    case IDM_EDIT_UESC_JS:       fn = fnUEsc; c.iMode = CT_UESC_JS;      break;
    case IDM_EDIT_UESC_ES6:      fn = fnUEsc; c.iMode = CT_UESC_ES6;     break;
    case IDM_EDIT_UESC_PY:       fn = fnUEsc; c.iMode = CT_UESC_PY;      break;
    case IDM_EDIT_UESC_HTML:     fn = fnUEsc; c.iMode = CT_UESC_HTMLHEX; break;
    case IDM_EDIT_UUNESCAPE:     fn = fnUUnesc; break;

    case IDM_EDIT_HTMLENC:       fn = fnHtmlEnc; c.iMode = FALSE; break;
    case IDM_EDIT_HTMLENC_ALL:   fn = fnHtmlEnc; c.iMode = TRUE;  break;
    case IDM_EDIT_HTMLDEC:       fn = fnHtmlDec; break;

    case IDM_EDIT_ESCAPECCHARS:   fn = fnCEsc;   break;
    case IDM_EDIT_UNESCAPECCHARS: fn = fnCUnesc; break;

    case IDM_EDIT_HEXENC_UTF8:   fn = fnHexEnc; c.cp = CP_UTF8;  break;
    case IDM_EDIT_HEXENC_ANSI:   fn = fnHexEnc; c.cp = GetACP(); break;
    case IDM_EDIT_HEXENC_UTF16:  fn = fnHexEnc; c.cp = 1200;     break;
    case IDM_EDIT_HEXDEC_UTF8:   fn = fnHexDec; c.cp = CP_UTF8;  break;
    case IDM_EDIT_HEXDEC_ANSI:   fn = fnHexDec; c.cp = GetACP(); break;
    case IDM_EDIT_HEXDEC_UTF16:  fn = fnHexDec; c.cp = 1200;     break;

    case IDM_EDIT_FILTERLINES:   TC_FilterLinesCmd(hwndParent,hwndEdit); return;
    case IDM_EDIT_MOJIBAKE:      TC_MojibakeCmd(hwndParent,hwndEdit);    return;
    case IDM_EDIT_DIGEST:        TC_DigestCmd(hwndParent,hwndEdit);      return;
  }

  if (fn) {
    BeginWaitCursor();
    TC_TransformSelection(hwndEdit,fn,&c);
    EndWaitCursor();
  }
}

// End of TextCmd.c
