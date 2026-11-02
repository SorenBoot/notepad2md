// Markdown editing commands: wires MdTools into the Scintilla buffer.
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shlwapi.h>
#include <wincodec.h>
#include <string.h>
#include "scintilla.h"
#include "notepad2.h"
#include "edit.h"
#include "dialogs.h"
#include "helpers.h"
#include "resource.h"
#include "MdTools.h"
#include "Markdown.h"
#include "MdCmd.h"

BOOL bMdListContinue = TRUE;

// --------------------------------------------------------------- buffer I/O

static BOOL Md_IsUtf8Buffer(HWND hwndEdit)
{
  return SendMessage(hwndEdit,SCI_GETCODEPAGE,0,0) == SC_CP_UTF8;
}

// Converts between the editor buffer code page and UTF-8. Returns a malloc'ed
// NUL-terminated buffer (free with LocalFree) or NULL.
static char* Md_Recode(const char *src,int cb,UINT cpFrom,UINT cpTo,int *pcbOut)
{
  int cchW = MultiByteToWideChar(cpFrom,0,src,cb,NULL,0);
  LPWSTR w;
  char *out;
  int n;
  if (cb == 0) {
    out = LocalAlloc(LPTR,1);
    *pcbOut = 0;
    return out;
  }
  if (cchW <= 0)
    return NULL;
  w = LocalAlloc(LPTR,(cchW + 1) * sizeof(WCHAR));
  if (!w)
    return NULL;
  MultiByteToWideChar(cpFrom,0,src,cb,w,cchW);
  n = WideCharToMultiByte(cpTo,0,w,cchW,NULL,0,NULL,NULL);
  out = LocalAlloc(LPTR,n + 1);
  if (out)
    WideCharToMultiByte(cpTo,0,w,cchW,out,n,NULL,NULL);
  LocalFree(w);
  *pcbOut = n;
  return out;
}

// Reads [start,end) as UTF-8. *pcb gets the UTF-8 length.
static char* Md_GetRangeUtf8(HWND hwndEdit,int start,int end,int *pcb)
{
  struct TextRange tr;
  char *raw = LocalAlloc(LPTR,end - start + 1);
  if (!raw)
    return NULL;
  tr.chrg.cpMin = start;
  tr.chrg.cpMax = end;
  tr.lpstrText = raw;
  SendMessage(hwndEdit,SCI_GETTEXTRANGE,0,(LPARAM)&tr);
  if (Md_IsUtf8Buffer(hwndEdit)) {
    *pcb = end - start;
    return raw;
  }
  else {
    char *u = Md_Recode(raw,end - start,CP_ACP,CP_UTF8,pcb);
    LocalFree(raw);
    return u;
  }
}

// Replaces [start,end) with UTF-8 text as one undo step; selects the result
// when bSelect, otherwise puts the caret at its end.
static void Md_ReplaceRangeUtf8(HWND hwndEdit,int start,int end,const char *u8,int cb,BOOL bSelect)
{
  char *conv = NULL;
  const char *p = u8;
  int n = cb;
  if (!Md_IsUtf8Buffer(hwndEdit)) {
    conv = Md_Recode(u8,cb,CP_UTF8,CP_ACP,&n);
    if (!conv)
      return;
    p = conv;
  }
  SendMessage(hwndEdit,SCI_BEGINUNDOACTION,0,0);
  SendMessage(hwndEdit,SCI_SETTARGETSTART,start,0);
  SendMessage(hwndEdit,SCI_SETTARGETEND,end,0);
  SendMessage(hwndEdit,SCI_REPLACETARGET,n,(LPARAM)p);
  SendMessage(hwndEdit,SCI_ENDUNDOACTION,0,0);
  if (bSelect)
    SendMessage(hwndEdit,SCI_SETSEL,start,start + n);
  else
    SendMessage(hwndEdit,SCI_GOTOPOS,start + n,0);
  if (conv)
    LocalFree(conv);
}

// Byte offset in the editor buffer of a UTF-8 offset into a buffer read with
// Md_GetRangeUtf8(…, 0, len): identity for UTF-8 buffers.
static int Md_BufPosFromUtf8(HWND hwndEdit,const char *u8,int off)
{
  int cch, n;
  LPWSTR w;
  if (Md_IsUtf8Buffer(hwndEdit) || off <= 0)
    return off;
  cch = MultiByteToWideChar(CP_UTF8,0,u8,off,NULL,0);
  w = LocalAlloc(LPTR,(cch + 1) * sizeof(WCHAR));
  if (!w)
    return off;
  MultiByteToWideChar(CP_UTF8,0,u8,off,w,cch);
  n = WideCharToMultiByte(CP_ACP,0,w,cch,NULL,0,NULL,NULL);
  LocalFree(w);
  return n;
}

static int Md_Utf8PosFromBuf(HWND hwndEdit,int pos)
{
  int cb = 0;
  char *u;
  if (Md_IsUtf8Buffer(hwndEdit) || pos <= 0)
    return pos;
  u = Md_GetRangeUtf8(hwndEdit,0,pos,&cb);
  if (u)
    LocalFree(u);
  return cb;
}

// TRUE if line iLine lies inside a ``` / ~~~ fenced code block.
static BOOL Md_LineInFence(HWND hwndEdit,int iLine)
{
  int i;
  BOOL bIn = FALSE;
  char fence = 0;
  for (i = 0; i < iLine; i++) {
    char buf[8];
    int s = (int)SendMessage(hwndEdit,SCI_GETLINEINDENTPOSITION,i,0);
    int e = (int)SendMessage(hwndEdit,SCI_GETLINEENDPOSITION,i,0);
    struct TextRange tr;
    if (e - s < 3)
      continue;
    tr.chrg.cpMin = s;
    tr.chrg.cpMax = s + 3;
    tr.lpstrText = buf;
    SendMessage(hwndEdit,SCI_GETTEXTRANGE,0,(LPARAM)&tr);
    if ((buf[0] == '`' || buf[0] == '~') && buf[1] == buf[0] && buf[2] == buf[0]) {
      if (!bIn) { bIn = TRUE; fence = buf[0]; }
      else if (buf[0] == fence) bIn = FALSE;
    }
  }
  return bIn;
}

static void Md_Status(HWND hwndParent,UINT ids)
{
  MsgBox(MBINFO,ids);
  (void)hwndParent;
}

// --------------------------------------------------------------- commands

static void MdCmd_AlignTable(HWND hwndParent,HWND hwndEdit)
{
  int len = (int)SendMessage(hwndEdit,SCI_GETLENGTH,0,0);
  int cb = 0;
  char *u = Md_GetRangeUtf8(hwndEdit,0,len,&cb);
  size_t s, e, outLen;
  int caret;
  char *t;
  if (!u)
    return;
  caret = Md_Utf8PosFromBuf(hwndEdit,(int)SendMessage(hwndEdit,SCI_GETCURRENTPOS,0,0));
  if (!Md_FindTableBlock(u,cb,caret,&s,&e) ||
      Md_LineInFence(hwndEdit,(int)SendMessage(hwndEdit,SCI_LINEFROMPOSITION,
                       Md_BufPosFromUtf8(hwndEdit,u,(int)s),0))) {
    LocalFree(u);
    Md_Status(hwndParent,IDS_MD_NOTABLE);
    return;
  }
  t = Md_AlignTable(u + s,e - s,&outLen);
  if (!t) {
    LocalFree(u);
    Md_Status(hwndParent,IDS_MD_NOTABLE);
    return;
  }
  if (outLen != e - s || memcmp(t,u + s,outLen) != 0) {
    int bs = Md_BufPosFromUtf8(hwndEdit,u,(int)s);
    int be = Md_BufPosFromUtf8(hwndEdit,u,(int)e);
    int line = (int)SendMessage(hwndEdit,SCI_LINEFROMPOSITION,
                                SendMessage(hwndEdit,SCI_GETCURRENTPOS,0,0),0);
    int col = (int)SendMessage(hwndEdit,SCI_GETCOLUMN,SendMessage(hwndEdit,SCI_GETCURRENTPOS,0,0),0);
    Md_ReplaceRangeUtf8(hwndEdit,bs,be,t,(int)outLen,FALSE);
    // keep the caret on the same table row
    {
      int ls = (int)SendMessage(hwndEdit,SCI_POSITIONFROMLINE,line,0);
      int le = (int)SendMessage(hwndEdit,SCI_GETLINEENDPOSITION,line,0);
      int p = (int)SendMessage(hwndEdit,SCI_FINDCOLUMN,line,col);
      SendMessage(hwndEdit,SCI_GOTOPOS,(p >= ls && p <= le) ? p : ls,0);
    }
  }
  Md_Free(t);
  LocalFree(u);
}

static void MdCmd_CsvToTable(HWND hwndParent,HWND hwndEdit)
{
  int s = (int)SendMessage(hwndEdit,SCI_GETSELECTIONSTART,0,0);
  int e = (int)SendMessage(hwndEdit,SCI_GETSELECTIONEND,0,0);
  int cb = 0;
  size_t outLen;
  char *u, *t;
  if (SendMessage(hwndEdit,SCI_SELECTIONISRECTANGLE,0,0)) {
    MsgBox(MBINFO,IDS_SELRECT);
    return;
  }
  if (s == e) {
    // no selection: the paragraph around the caret
    int line = (int)SendMessage(hwndEdit,SCI_LINEFROMPOSITION,s,0);
    int n = (int)SendMessage(hwndEdit,SCI_GETLINECOUNT,0,0);
    int a = line, b = line;
    while (a > 0 && SendMessage(hwndEdit,SCI_GETLINEENDPOSITION,a - 1,0) >
                    SendMessage(hwndEdit,SCI_GETLINEINDENTPOSITION,a - 1,0))
      a--;
    while (b + 1 < n && SendMessage(hwndEdit,SCI_GETLINEENDPOSITION,b + 1,0) >
                        SendMessage(hwndEdit,SCI_GETLINEINDENTPOSITION,b + 1,0))
      b++;
    s = (int)SendMessage(hwndEdit,SCI_POSITIONFROMLINE,a,0);
    e = (int)SendMessage(hwndEdit,SCI_GETLINEENDPOSITION,b,0);
  }
  if (s == e)
    return;
  u = Md_GetRangeUtf8(hwndEdit,s,e,&cb);
  if (!u)
    return;
  t = Md_CsvToTable(u,cb,0,&outLen);
  if (t) {
    Md_ReplaceRangeUtf8(hwndEdit,s,e,t,(int)outLen,TRUE);
    Md_Free(t);
  }
  else
    Md_Status(hwndParent,IDS_MD_NOCSV);
  LocalFree(u);
}

static void MdCmd_Toc(HWND hwndParent,HWND hwndEdit)
{
  int len = (int)SendMessage(hwndEdit,SCI_GETLENGTH,0,0);
  int cb = 0;
  size_t s, e, outLen;
  char *u = Md_GetRangeUtf8(hwndEdit,0,len,&cb);
  char *t;
  if (!u)
    return;
  t = Md_BuildToc(u,cb,&outLen);
  if (!t) {
    LocalFree(u);
    return;
  }
  if (Md_FindTocBlock(u,cb,&s,&e)) {
    int bs = Md_BufPosFromUtf8(hwndEdit,u,(int)s);
    int be = Md_BufPosFromUtf8(hwndEdit,u,(int)e);
    int cur = (int)SendMessage(hwndEdit,SCI_GETCURRENTPOS,0,0);
    if (outLen != e - s || memcmp(t,u + s,outLen) != 0) {
      int delta;
      Md_ReplaceRangeUtf8(hwndEdit,bs,be,t,(int)outLen,FALSE);
      delta = (int)SendMessage(hwndEdit,SCI_GETCURRENTPOS,0,0) - be;
      SendMessage(hwndEdit,SCI_GOTOPOS,cur > be ? cur + delta : (cur < bs ? cur : bs),0);
    }
  }
  else {
    // insert at the caret line start, surrounded by blank lines
    int cur = (int)SendMessage(hwndEdit,SCI_GETCURRENTPOS,0,0);
    int line = (int)SendMessage(hwndEdit,SCI_LINEFROMPOSITION,cur,0);
    int ls = (int)SendMessage(hwndEdit,SCI_POSITIONFROMLINE,line,0);
    const char *eol = (SendMessage(hwndEdit,SCI_GETEOLMODE,0,0) == SC_EOL_CRLF) ? "\r\n" :
                      (SendMessage(hwndEdit,SCI_GETEOLMODE,0,0) == SC_EOL_CR) ? "\r" : "\n";
    size_t el = strlen(eol);
    char *buf = LocalAlloc(LPTR,outLen + 2 * el + 1);
    if (buf) {
      size_t n = 0;
      memcpy(buf,t,outLen); n += outLen;
      memcpy(buf + n,eol,el); n += el;
      memcpy(buf + n,eol,el); n += el;
      Md_ReplaceRangeUtf8(hwndEdit,ls,ls,buf,(int)n,FALSE);
      LocalFree(buf);
    }
  }
  Md_Free(t);
  LocalFree(u);
  (void)hwndParent;
}

// Selection (or whole document) rendered as an HTML fragment.
static char* Md_RenderSelection(HWND hwndEdit,BOOL bFullPage)
{
  int s = (int)SendMessage(hwndEdit,SCI_GETSELECTIONSTART,0,0);
  int e = (int)SendMessage(hwndEdit,SCI_GETSELECTIONEND,0,0);
  int cb = 0;
  char *u, *html;
  if (s == e || bFullPage) {
    s = 0;
    e = (int)SendMessage(hwndEdit,SCI_GETLENGTH,0,0);
  }
  u = Md_GetRangeUtf8(hwndEdit,s,e,&cb);
  if (!u)
    return NULL;
  if (bFullPage) {
    // exported files are always light: dark mode is a screen preference
    int dark = g_bMarkdownDark;
    g_bMarkdownDark = 0;
    html = Markdown_RenderExN(u,cb,NULL,NULL);
    g_bMarkdownDark = dark;
  }
  else
    html = Markdown_RenderFragmentExN(u,cb,NULL,NULL);
  LocalFree(u);
  return html;
}

// Drops the code-block copy buttons, which make no sense outside the preview.
static void Md_StripCopyButtons(char *html)
{
  const char *open = "<button type=\"button\" class=\"codeblock-copy\"";
  char *p;
  while ((p = strstr(html,open)) != NULL) {
    char *q = strstr(p,"</button>");
    if (!q)
      break;
    q += 9;
    memmove(p,q,strlen(q) + 1);
  }
}

static BOOL Md_SetClipboard(HWND hwnd,UINT fmt,const void *data,size_t cb)
{
  HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE,cb);
  void *p;
  if (!h)
    return FALSE;
  p = GlobalLock(h);
  memcpy(p,data,cb);
  GlobalUnlock(h);
  if (!SetClipboardData(fmt,h)) {
    GlobalFree(h);
    return FALSE;
  }
  (void)hwnd;
  return TRUE;
}

static void MdCmd_CopyRich(HWND hwndParent,HWND hwndEdit)
{
  static UINT cfHtml = 0;
  char *frag = Md_RenderSelection(hwndEdit,FALSE);
  char *cf;
  size_t cfLen;
  if (!frag)
    return;
  Md_StripCopyButtons(frag);
  if (!cfHtml)
    cfHtml = RegisterClipboardFormat(L"HTML Format");
  cf = Md_BuildCfHtml(frag,strlen(frag),&cfLen);
  if (cf && OpenClipboard(hwndParent)) {
    int s = (int)SendMessage(hwndEdit,SCI_GETSELECTIONSTART,0,0);
    int e = (int)SendMessage(hwndEdit,SCI_GETSELECTIONEND,0,0);
    int cb = 0;
    char *u;
    EmptyClipboard();
    Md_SetClipboard(hwndParent,cfHtml,cf,cfLen + 1);
    // plain-text fallback: the Markdown source itself
    if (s == e) { s = 0; e = (int)SendMessage(hwndEdit,SCI_GETLENGTH,0,0); }
    u = Md_GetRangeUtf8(hwndEdit,s,e,&cb);
    if (u) {
      int cch = MultiByteToWideChar(CP_UTF8,0,u,cb,NULL,0);
      LPWSTR w = LocalAlloc(LPTR,(cch + 1) * sizeof(WCHAR));
      if (w) {
        MultiByteToWideChar(CP_UTF8,0,u,cb,w,cch);
        Md_SetClipboard(hwndParent,CF_UNICODETEXT,w,(cch + 1) * sizeof(WCHAR));
        LocalFree(w);
      }
      LocalFree(u);
    }
    CloseClipboard();
  }
  if (cf)
    Md_Free(cf);
  Markdown_FreeHtml(frag);
}

static void MdCmd_ExportHtml(HWND hwndParent,HWND hwndEdit,LPCWSTR pszCurFile)
{
  WCHAR szFile[MAX_PATH] = L"";
  WCHAR szFilter[128];
  OPENFILENAME ofn;
  char *html;
  HANDLE h;
  DWORD dw;
  int i;

  if (pszCurFile && *pszCurFile) {
    lstrcpyn(szFile,PathFindFileName(pszCurFile),COUNTOF(szFile));
    PathRenameExtension(szFile,L".html");
  }
  else
    lstrcpy(szFile,L"export.html");

  GetString(IDS_MD_HTMLFILTER,szFilter,COUNTOF(szFilter));
  for (i = 0; szFilter[i]; i++)
    if (szFilter[i] == L'|') szFilter[i] = 0;

  ZeroMemory(&ofn,sizeof(ofn));
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = hwndParent;
  ofn.lpstrFilter = szFilter;
  ofn.lpstrFile = szFile;
  ofn.nMaxFile = COUNTOF(szFile);
  ofn.lpstrDefExt = L"html";
  ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
  {
    WCHAR szDir[MAX_PATH];
    if (pszCurFile && *pszCurFile) {
      lstrcpyn(szDir,pszCurFile,COUNTOF(szDir));
      PathRemoveFileSpec(szDir);
      ofn.lpstrInitialDir = szDir;
    }
    if (!GetSaveFileName(&ofn))
      return;
  }

  html = Md_RenderSelection(hwndEdit,TRUE);
  if (!html)
    return;
  Md_StripCopyButtons(html);
  h = CreateFile(szFile,GENERIC_WRITE,0,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
  if (h == INVALID_HANDLE_VALUE || !WriteFile(h,html,(DWORD)strlen(html),&dw,NULL))
    MsgBox(MBWARN,IDS_EXPORT_FAIL,szFile);
  if (h != INVALID_HANDLE_VALUE)
    CloseHandle(h);
  Markdown_FreeHtml(html);
}

// --------------------------------------------------------------- paste

static BOOL Md_IsUrl(LPCWSTR w)
{
  static const WCHAR *schemes[] = { L"http://", L"https://", L"ftp://", L"mailto:", L"file://" };
  int i;
  if (StrChr(w,L' ') || StrChr(w,L'\n') || StrChr(w,L'\t') || StrChr(w,L'\r'))
    return FALSE;
  for (i = 0; i < COUNTOF(schemes); i++)
    if (StrCmpNI(w,schemes[i],lstrlen(schemes[i])) == 0 && lstrlen(w) > lstrlen(schemes[i]))
      return TRUE;
  return FALSE;
}

static LPWSTR Md_ClipboardText(HWND hwnd)
{
  LPWSTR out = NULL;
  HANDLE h;
  if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !OpenClipboard(hwnd))
    return NULL;
  if ((h = GetClipboardData(CF_UNICODETEXT)) != NULL) {
    LPCWSTR p = GlobalLock(h);
    if (p) {
      int n = lstrlen(p);
      out = LocalAlloc(LPTR,(n + 1) * sizeof(WCHAR));
      if (out)
        lstrcpy(out,p);
      GlobalUnlock(h);
    }
  }
  CloseClipboard();
  return out;
}

static char* Md_WideToUtf8(LPCWSTR w,int *pcb)
{
  int n = WideCharToMultiByte(CP_UTF8,0,w,-1,NULL,0,NULL,NULL);
  char *u = LocalAlloc(LPTR,n + 1);
  if (u)
    WideCharToMultiByte(CP_UTF8,0,w,-1,u,n,NULL,NULL);
  *pcb = n > 0 ? n - 1 : 0;
  return u;
}

// Selection + URL on the clipboard -> [selection](url). Returns FALSE when it
// does not apply, so the caller falls back to a normal paste.
BOOL MdCmd_PasteLink(HWND hwndEdit,BOOL bForce)
{
  int s = (int)SendMessage(hwndEdit,SCI_GETSELECTIONSTART,0,0);
  int e = (int)SendMessage(hwndEdit,SCI_GETSELECTIONEND,0,0);
  LPWSTR clip;
  BOOL ok = FALSE;

  if (SendMessage(hwndEdit,SCI_SELECTIONISRECTANGLE,0,0))
    return FALSE;
  clip = Md_ClipboardText(GetParent(hwndEdit));
  if (!clip)
    return FALSE;
  StrTrim(clip,L" \t\r\n");
  if (Md_IsUrl(clip)) {
    int cbSel = 0, cbUrl = 0;
    char *sel = (s < e) ? Md_GetRangeUtf8(hwndEdit,s,e,&cbSel) : NULL;
    char *url = Md_WideToUtf8(clip,&cbUrl);
    if (url && (sel || bForce)) {
      char *buf = LocalAlloc(LPTR,cbSel + cbUrl + 8);
      if (buf) {
        int n = 0;
        buf[n++] = '[';
        if (sel) { memcpy(buf + n,sel,cbSel); n += cbSel; }
        buf[n++] = ']';
        buf[n++] = '(';
        memcpy(buf + n,url,cbUrl); n += cbUrl;
        buf[n++] = ')';
        Md_ReplaceRangeUtf8(hwndEdit,s,e,buf,n,FALSE);
        if (!sel)   // empty link text: put the caret between the brackets
          SendMessage(hwndEdit,SCI_GOTOPOS,s + 1,0);
        LocalFree(buf);
        ok = TRUE;
      }
    }
    if (sel) LocalFree(sel);
    if (url) LocalFree(url);
  }
  LocalFree(clip);
  return ok;
}

// Saves the clipboard bitmap as PNG via WIC.
static BOOL Md_SaveClipboardPng(HWND hwnd,LPCWSTR pszPng)
{
  IWICImagingFactory *fac = NULL;
  IWICBitmap *bmp = NULL;
  IWICStream *stm = NULL;
  IWICBitmapEncoder *enc = NULL;
  IWICBitmapFrameEncode *frm = NULL;
  HBITMAP hbm;
  BOOL ok = FALSE, bInitCom;
  HRESULT hr;

  if (!OpenClipboard(hwnd))
    return FALSE;
  hbm = (HBITMAP)GetClipboardData(CF_BITMAP);
  if (!hbm) {
    CloseClipboard();
    return FALSE;
  }
  bInitCom = SUCCEEDED(CoInitializeEx(NULL,COINIT_APARTMENTTHREADED));
  hr = CoCreateInstance(&CLSID_WICImagingFactory,NULL,CLSCTX_INPROC_SERVER,
                        &IID_IWICImagingFactory,(void**)&fac);
  if (SUCCEEDED(hr))
    hr = fac->lpVtbl->CreateBitmapFromHBITMAP(fac,hbm,NULL,WICBitmapIgnoreAlpha,&bmp);
  CloseClipboard();   // the WIC bitmap holds its own copy now
  if (SUCCEEDED(hr))
    hr = fac->lpVtbl->CreateStream(fac,&stm);
  if (SUCCEEDED(hr))
    hr = stm->lpVtbl->InitializeFromFilename(stm,pszPng,GENERIC_WRITE);
  if (SUCCEEDED(hr))
    hr = fac->lpVtbl->CreateEncoder(fac,&GUID_ContainerFormatPng,NULL,&enc);
  if (SUCCEEDED(hr))
    hr = enc->lpVtbl->Initialize(enc,(IStream*)stm,WICBitmapEncoderNoCache);
  if (SUCCEEDED(hr))
    hr = enc->lpVtbl->CreateNewFrame(enc,&frm,NULL);
  if (SUCCEEDED(hr))
    hr = frm->lpVtbl->Initialize(frm,NULL);
  if (SUCCEEDED(hr)) {
    UINT w = 0, h = 0;
    WICPixelFormatGUID fmt = GUID_WICPixelFormat24bppBGR;
    bmp->lpVtbl->GetSize(bmp,&w,&h);
    hr = frm->lpVtbl->SetSize(frm,w,h);
    if (SUCCEEDED(hr))
      hr = frm->lpVtbl->SetPixelFormat(frm,&fmt);
    if (SUCCEEDED(hr))
      hr = frm->lpVtbl->WriteSource(frm,(IWICBitmapSource*)bmp,NULL);
  }
  if (SUCCEEDED(hr))
    hr = frm->lpVtbl->Commit(frm);
  if (SUCCEEDED(hr))
    hr = enc->lpVtbl->Commit(enc);
  ok = SUCCEEDED(hr);

  if (frm) frm->lpVtbl->Release(frm);
  if (enc) enc->lpVtbl->Release(enc);
  if (stm) stm->lpVtbl->Release(stm);
  if (bmp) bmp->lpVtbl->Release(bmp);
  if (fac) fac->lpVtbl->Release(fac);
  if (bInitCom)
    CoUninitialize();
  if (!ok)
    DeleteFile(pszPng);
  return ok;
}

BOOL MdCmd_CanPasteImage(void)
{
  return IsClipboardFormatAvailable(CF_BITMAP) || IsClipboardFormatAvailable(CF_DIB);
}

// Clipboard image -> <doc dir>\assets\<doc name>-yyyymmdd-hhmmss.png, then
// inserts ![](assets/…). The document must be saved first.
BOOL MdCmd_PasteImage(HWND hwndParent,HWND hwndEdit,LPCWSTR pszCurFile)
{
  WCHAR szDir[MAX_PATH], szName[MAX_PATH], szBase[MAX_PATH], szPng[MAX_PATH];
  SYSTEMTIME st;
  char link[MAX_PATH * 3 + 16];
  int i, n;

  if (!MdCmd_CanPasteImage())
    return FALSE;
  if (!pszCurFile || !*pszCurFile) {
    MsgBox(MBINFO,IDS_MD_SAVEFIRST);
    return TRUE;
  }
  lstrcpyn(szDir,pszCurFile,COUNTOF(szDir));
  PathRemoveFileSpec(szDir);
  PathAppend(szDir,L"assets");
  if (!PathIsDirectory(szDir) && !CreateDirectory(szDir,NULL)) {
    MsgBox(MBWARN,IDS_EXPORT_FAIL,szDir);
    return TRUE;
  }
  lstrcpyn(szBase,PathFindFileName(pszCurFile),COUNTOF(szBase));
  PathRemoveExtension(szBase);
  for (i = 0; szBase[i]; i++)   // keep the link free of spaces and brackets
    if (StrChr(L" ()[]#%",szBase[i]))
      szBase[i] = L'-';
  GetLocalTime(&st);
  for (i = 0; i < 100; i++) {
    wsprintf(szName,i ? L"%s-%04d%02d%02d-%02d%02d%02d-%d.png" : L"%s-%04d%02d%02d-%02d%02d%02d.png",
             szBase,st.wYear,st.wMonth,st.wDay,st.wHour,st.wMinute,st.wSecond,i);
    lstrcpy(szPng,szDir);
    PathAppend(szPng,szName);
    if (!PathFileExists(szPng))
      break;
  }
  if (!Md_SaveClipboardPng(hwndParent,szPng)) {
    MsgBox(MBWARN,IDS_EXPORT_FAIL,szPng);
    return TRUE;
  }
  lstrcpyA(link,"![](assets/");
  n = lstrlenA(link);
  n += WideCharToMultiByte(CP_UTF8,0,szName,-1,link + n,(int)sizeof(link) - n - 2,NULL,NULL) - 1;
  link[n++] = ')';
  link[n] = 0;
  {
    int s = (int)SendMessage(hwndEdit,SCI_GETSELECTIONSTART,0,0);
    int e = (int)SendMessage(hwndEdit,SCI_GETSELECTIONEND,0,0);
    Md_ReplaceRangeUtf8(hwndEdit,s,e,link,n,FALSE);
  }
  return TRUE;
}

void MdCmd_Run(HWND hwndParent,HWND hwndEdit,int iCmd)
{
  MdCmd_RunEx(hwndParent,hwndEdit,iCmd,NULL);
}

void MdCmd_RunEx(HWND hwndParent,HWND hwndEdit,int iCmd,LPCWSTR pszCurFile)
{
  switch (iCmd) {
    case IDM_MD_ALIGNTABLE:   MdCmd_AlignTable(hwndParent,hwndEdit); break;
    case IDM_MD_CSVTOTABLE:   MdCmd_CsvToTable(hwndParent,hwndEdit); break;
    case IDM_MD_TOC:          MdCmd_Toc(hwndParent,hwndEdit); break;
    case IDM_MD_LISTCONTINUE: bMdListContinue = !bMdListContinue; break;
    case IDM_MD_COPYRICH:     MdCmd_CopyRich(hwndParent,hwndEdit); break;
    case IDM_MD_EXPORTHTML:   MdCmd_ExportHtml(hwndParent,hwndEdit,pszCurFile); break;
    case IDM_MD_PASTELINK:
      if (!MdCmd_PasteLink(hwndEdit,TRUE))
        SendMessage(hwndEdit,SCI_PASTE,0,0);
      break;
    case IDM_MD_PASTEIMAGE:
      if (!MdCmd_PasteImage(hwndParent,hwndEdit,pszCurFile))
        MsgBox(MBINFO,IDS_MD_NOIMAGE);
      break;
  }
}

// Called from SCN_CHARADDED after Enter, before auto-indent. Returns TRUE if
// the list continuation handled the new line (auto-indent must be skipped).
BOOL MdCmd_OnNewLine(HWND hwndEdit)
{
  int cur, line, ps, pe, cb = 0, r;
  char prefix[128];
  char *u;

  if (!bMdListContinue)
    return FALSE;
  cur = (int)SendMessage(hwndEdit,SCI_GETCURRENTPOS,0,0);
  line = (int)SendMessage(hwndEdit,SCI_LINEFROMPOSITION,cur,0);
  if (line == 0)
    return FALSE;
  // only when Enter split at end of line: the new line must be empty
  if (SendMessage(hwndEdit,SCI_GETLINEENDPOSITION,line,0) != cur)
    return FALSE;
  ps = (int)SendMessage(hwndEdit,SCI_POSITIONFROMLINE,line - 1,0);
  pe = (int)SendMessage(hwndEdit,SCI_GETLINEENDPOSITION,line - 1,0);
  if (pe - ps > 4096 || Md_LineInFence(hwndEdit,line - 1))
    return FALSE;
  u = Md_GetRangeUtf8(hwndEdit,ps,pe,&cb);
  if (!u)
    return FALSE;
  r = Md_ListContinuation(u,cb,prefix,sizeof(prefix));
  LocalFree(u);

  if (r == MD_LIST_CONTINUE) {
    Md_ReplaceRangeUtf8(hwndEdit,cur,cur,prefix,lstrlenA(prefix),FALSE);
    return TRUE;
  }
  if (r == MD_LIST_EXIT) {
    // empty item: clear its marker, leaving a blank line; caret stays below
    SendMessage(hwndEdit,SCI_BEGINUNDOACTION,0,0);
    SendMessage(hwndEdit,SCI_SETTARGETSTART,ps,0);
    SendMessage(hwndEdit,SCI_SETTARGETEND,pe,0);
    SendMessage(hwndEdit,SCI_REPLACETARGET,0,(LPARAM)"");
    SendMessage(hwndEdit,SCI_ENDUNDOACTION,0,0);
    SendMessage(hwndEdit,SCI_GOTOPOS,SendMessage(hwndEdit,SCI_POSITIONFROMLINE,line,0),0);
    return TRUE;
  }
  return FALSE;
}
