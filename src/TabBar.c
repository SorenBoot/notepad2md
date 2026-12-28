#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shlwapi.h>
#include <stdlib.h>
#include "Scintilla.h"
#include "DocTabs.h"
#include "TabBar.h"
#include "resource.h"

typedef struct {
  UINT_PTR id;
  int left, right;
} TABITEM;

typedef enum { Empty, Body, Close, Add, List } TABPART;
typedef struct { UINT_PTR id; TABPART part; } HIT;

static HWND bar, tip;
static HFONT regular, strong;
static int dpi, count, start, end, plusLeft, listLeft, downX;
static TABITEM *tabs;
static HIT hover, pressed;
static BOOL dragging, menuOpen;
static WCHAR tipText[MAX_PATH+40];

static int Scale(int value)
{
  return MulDiv(value,dpi,96);
}

int TabBarHeight(void)
{
  return Scale(34);
}

static void Label(const DOCSTATE *doc,WCHAR *name)
{
  if (*doc->path) {
    lstrcpyW(name,PathFindFileNameW(doc->path));
    return;
  }
  LoadStringW(GetModuleHandle(NULL),IDS_UNTITLED,name,128);
  if (doc->number > 1) wsprintfW(name+lstrlenW(name),L" %u",doc->number);
}

static void Fill(HDC dc,RECT rect,COLORREF color)
{
  SetDCBrushColor(dc,color);
  FillRect(dc,&rect,GetStockObject(DC_BRUSH));
}

static void Dot(HDC dc,int center,int middle)
{
  int radius = Scale(3);
  SetDCBrushColor(dc,RGB(65,78,93));
  Ellipse(dc,center-radius,middle-radius,center+radius+1,middle+radius+1);
}

static void Stroke(HDC dc,int left,int top,int right,int bottom)
{
  MoveToEx(dc,left,top,NULL);
  LineTo(dc,right,bottom);
}

void TabBarRefresh(void)
{
  if (!bar) return;
  RECT bounds;
  GetClientRect(bar,&bounds);
  listLeft = bounds.right-Scale(36);
  int available = max(0,listLeft-Scale(40));
  int total = 0;
  for (DOCSTATE *doc = firstDoc; doc; doc = doc->next) ++total;
  if (total != count) {
    TABITEM *items = realloc(tabs,total*sizeof(*tabs));
    if (!items) return;
    tabs = items;
    count = total;
  }
  if (!count) {
    start = end = 0;
    plusLeft = Scale(4);
    InvalidateRect(bar,NULL,FALSE);
    return;
  }
  HDC dc = GetDC(bar);
  HFONT previous = SelectObject(dc,regular);
  int index = 0, selected = 0, width = 0;
  for (DOCSTATE *doc = firstDoc; doc; doc = doc->next,++index) {
    WCHAR name[MAX_PATH+40];
    SIZE size;
    Label(doc,name);
    GetTextExtentPoint32W(dc,name,lstrlenW(name),&size);
    int extent = min(available,min(Scale(166),max(Scale(90),size.cx+Scale(51))));
    tabs[index] = (TABITEM){doc->id,width,width+extent};
    width += extent;
    if (doc == activeDoc) selected = index;
  }
  SelectObject(dc,previous);
  ReleaseDC(bar,dc);
  start = min(start,selected);
  while (start < selected && tabs[selected].right-tabs[start].left > available) ++start;
  while (start && width-tabs[start-1].left <= available) --start;
  int shift = Scale(4)-tabs[start].left;
  plusLeft = Scale(4);
  for (end = start; end < count && tabs[end].right+shift <= listLeft-Scale(36); ++end) {
    tabs[end].left += shift;
    tabs[end].right += shift;
    plusLeft = tabs[end].right;
  }
  InvalidateRect(bar,NULL,FALSE);
}

static HIT Hit(int horizontal,int vertical)
{
  if (vertical < 0 || vertical >= TabBarHeight() || horizontal < 0) return (HIT){0};
  if (horizontal >= listLeft && horizontal < listLeft+Scale(36)) return (HIT){0,List};
  if (horizontal >= plusLeft && horizontal < plusLeft+Scale(36)) return (HIT){0,Add};
  for (int index = start; index < end; ++index) {
    TABITEM item = tabs[index];
    if (horizontal >= item.left && horizontal < item.right)
      return (HIT){item.id,horizontal >= item.right-Scale(26) ? Close : Body};
  }
  return (HIT){0};
}

static void Paint(HDC dc,RECT bounds)
{
  int middle = Scale(19);
  Fill(dc,bounds,RGB(237,240,243));
  Fill(dc,(RECT){0,0,bounds.right,1},RGB(214,220,226));
  Fill(dc,(RECT){0,bounds.bottom-1,bounds.right,bounds.bottom},RGB(205,212,219));
  SetBkMode(dc,TRANSPARENT);
  SelectObject(dc,GetStockObject(DC_BRUSH));
  SelectObject(dc,GetStockObject(DC_PEN));
  for (int index = start; index < end; ++index) {
    TABITEM item = tabs[index];
    DOCSTATE *doc = DocFind(item.id);
    if (!doc) continue;
    BOOL active = doc == activeDoc;
    BOOL hot = hover.id == item.id;
    RECT rect = {item.left,Scale(3),item.right,bounds.bottom};
    if (active || hot) {
      Fill(dc,rect,active ? RGB(255,255,255) : RGB(223,230,237));
    }
    if (active) {
      RECT line = {rect.left+Scale(3),rect.top,rect.right-Scale(3),rect.top+Scale(2)};
      Fill(dc,line,RGB(0,120,215));
    }
    if (!hot && !active && index+1 < end && tabs[index+1].id != activeDoc->id)
      Fill(dc,(RECT){rect.right-1,Scale(10),rect.right,Scale(25)},RGB(197,205,214));
    WCHAR name[MAX_PATH+40];
    Label(doc,name);
    SelectObject(dc,active ? strong : regular);
    SetTextColor(dc,active ? RGB(25,35,47) : RGB(63,77,93));
    rect.left += Scale(12);
    rect.right -= Scale(26);
    DrawTextW(dc,name,-1,&rect,DT_SINGLELINE|DT_VCENTER|DT_PATH_ELLIPSIS|DT_NOPREFIX);
    int center = item.right-Scale(15);
    if (DocDirty(doc) && !(hot && hover.part == Close)) {
      SetDCPenColor(dc,RGB(65,78,93));
      Dot(dc,center,middle);
      continue;
    }
    if (active || hot) {
      int arm = Scale(4);
      SetDCPenColor(dc,RGB(67,82,98));
      Stroke(dc,center-arm,middle-arm,center+arm+1,middle+arm+1);
      Stroke(dc,center-arm,middle+arm,center+arm+1,middle-arm-1);
    }
  }
  int plus = plusLeft+Scale(17), arrow = listLeft+Scale(17), arm = Scale(5);
  if (hover.part == Add || hover.part == List || menuOpen) {
    int center = menuOpen || hover.part == List ? arrow : plus;
    Fill(dc,(RECT){center-Scale(14),Scale(4),center+Scale(14),bounds.bottom-Scale(2)},RGB(212,224,235));
  }
  HPEN pen = CreatePen(PS_SOLID,Scale(1),RGB(40,56,73));
  HPEN old = SelectObject(dc,pen);
  Stroke(dc,plus-arm,middle,plus+arm+1,middle);
  Stroke(dc,plus,middle-arm,plus,middle+arm+1);
  Stroke(dc,arrow-arm,middle-Scale(2),arrow,middle+Scale(2));
  LineTo(dc,arrow+arm,middle-Scale(2));
  SelectObject(dc,old);
  DeleteObject(pen);
}

static void DrawEntry(DRAWITEMSTRUCT *entry)
{
  DOCSTATE *doc = DocFind(entry->itemData);
  if (!doc) return;
  HDC dc = entry->hDC;
  int saved = SaveDC(dc);
  RECT rect = entry->rcItem;
  int middle = (rect.top+rect.bottom)/2;
  BOOL active = doc == activeDoc;
  Fill(dc,rect,active || (entry->itemState & ODS_SELECTED) ? RGB(230,242,255) : RGB(255,255,255));
  SetBkMode(dc,TRANSPARENT);
  SelectObject(dc,GetStockObject(DC_PEN));
  SelectObject(dc,GetStockObject(DC_BRUSH));
  if (active) {
    SetDCPenColor(dc,RGB(0,110,205));
    Stroke(dc,rect.left+Scale(8),middle,rect.left+Scale(12),middle+Scale(4));
    LineTo(dc,rect.left+Scale(19),middle-Scale(4));
  }
  if (DocDirty(doc)) {
    SetDCPenColor(dc,RGB(65,78,93));
    Dot(dc,rect.right-Scale(15),middle);
  }
  WCHAR name[MAX_PATH+40];
  Label(doc,name);
  rect.left += Scale(30);
  rect.right -= Scale(29);
  if (*doc->path) {
    WCHAR directory[MAX_PATH];
    lstrcpyW(directory,doc->path);
    PathRemoveFileSpecW(directory);
    BOOL duplicate = FALSE, sameParent = FALSE;
    for (DOCSTATE *other = firstDoc; other; other = other->next) {
      if (other == doc || lstrcmpiW(PathFindFileNameW(other->path),name)) continue;
      duplicate = TRUE;
      WCHAR parent[MAX_PATH];
      lstrcpyW(parent,other->path);
      PathRemoveFileSpecW(parent);
      if (!lstrcmpiW(PathFindFileNameW(parent),PathFindFileNameW(directory))) sameParent = TRUE;
    }
    if (duplicate) {
      RECT column = rect;
      column.left = column.right-Scale(110);
      SelectObject(dc,regular);
      SetTextColor(dc,RGB(96,113,133));
      DrawTextW(dc,sameParent ? directory : PathFindFileNameW(directory),-1,&column,
                DT_RIGHT|DT_SINGLELINE|DT_VCENTER|DT_PATH_ELLIPSIS|DT_NOPREFIX);
      rect.right = column.left-Scale(6);
    }
  }
  SelectObject(dc,active ? strong : regular);
  SetTextColor(dc,active ? RGB(17,72,123) : RGB(36,50,65));
  DrawTextW(dc,name,-1,&rect,DT_SINGLELINE|DT_VCENTER|DT_PATH_ELLIPSIS|DT_NOPREFIX);
  RestoreDC(dc,saved);
}

void TabBarMenu(void)
{
  if (!bar || menuOpen) return;
  HMENU menu = CreatePopupMenu();
  UINT number = 0;
  for (DOCSTATE *doc = firstDoc; doc; doc = doc->next)
    AppendMenuW(menu,MF_OWNERDRAW,++number,(LPCWSTR)doc->id);
  RECT rect;
  GetWindowRect(bar,&rect);
  menuOpen = TRUE;
  InvalidateRect(bar,NULL,FALSE);
  UINT choice = TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTALIGN|TPM_NONOTIFY,
                              rect.right-Scale(6),rect.bottom-Scale(2),0,bar,NULL);
  MENUITEMINFOW item = { .cbSize = sizeof(item), .fMask = MIIM_DATA };
  if (choice) GetMenuItemInfoW(menu,choice,FALSE,&item);
  DestroyMenu(menu);
  menuOpen = FALSE;
  InvalidateRect(bar,NULL,FALSE);
  if (choice) SendMessage(GetParent(bar),WM_TAB_ACTIVATE,item.dwItemData,0);
}

static LRESULT CALLBACK BarProc(HWND hwnd,UINT message,WPARAM param,LPARAM data)
{
  int horizontal = GET_X_LPARAM(data);
  switch (message) {
    case WM_SIZE:
      TabBarRefresh();
      return 0;
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT: {
      PAINTSTRUCT paint;
      HDC target = BeginPaint(hwnd,&paint);
      RECT bounds;
      GetClientRect(hwnd,&bounds);
      HDC dc = CreateCompatibleDC(target);
      HBITMAP bitmap = CreateCompatibleBitmap(target,bounds.right,bounds.bottom);
      HBITMAP old = SelectObject(dc,bitmap);
      Paint(dc,bounds);
      BitBlt(target,0,0,bounds.right,bounds.bottom,dc,0,0,SRCCOPY);
      SelectObject(dc,old);
      DeleteObject(bitmap);
      DeleteDC(dc);
      EndPaint(hwnd,&paint);
      return 0;
    }
    case WM_MEASUREITEM: {
      MEASUREITEMSTRUCT *entry = (MEASUREITEMSTRUCT*)data;
      entry->itemWidth = Scale(268);
      entry->itemHeight = Scale(30);
      return TRUE;
    }
    case WM_DRAWITEM:
      DrawEntry((DRAWITEMSTRUCT*)data);
      return TRUE;
    case WM_MOUSEMOVE: {
      HIT hit = Hit(horizontal,GET_Y_LPARAM(data));
      TRACKMOUSEEVENT track = {sizeof(track),TME_LEAVE,hwnd,0};
      TrackMouseEvent(&track);
      if (pressed.part == Body && abs(horizontal-downX) >= GetSystemMetrics(SM_CXDRAG)) dragging = TRUE;
      if (dragging && hit.id && hit.id != pressed.id) {
        SendMessage(GetParent(hwnd),WM_TAB_MOVE,pressed.id,hit.id);
        hit = Hit(horizontal,GET_Y_LPARAM(data));
      }
      if (hit.id == hover.id && hit.part == hover.part) return 0;
      hover = hit;
      DOCSTATE *doc = DocFind(hit.id);
      tipText[0] = 0;
      if (doc) lstrcpyW(tipText,doc->path);
      TOOLINFOW tool = { .cbSize = sizeof(tool), .uFlags = TTF_IDISHWND|TTF_SUBCLASS,
        .hwnd = hwnd, .uId = (UINT_PTR)hwnd, .lpszText = tipText };
      SendMessage(tip,TTM_UPDATETIPTEXTW,0,(LPARAM)&tool);
      InvalidateRect(hwnd,NULL,FALSE);
      return 0;
    }
    case WM_MOUSELEAVE:
      hover = (HIT){0};
      InvalidateRect(hwnd,NULL,FALSE);
      return 0;
    case WM_CAPTURECHANGED:
      pressed = (HIT){0};
      dragging = FALSE;
      return 0;
    case WM_LBUTTONDOWN:
    case WM_MBUTTONDOWN:
      if (docBusy || docFailed) return 0;
      pressed = Hit(horizontal,GET_Y_LPARAM(data));
      downX = horizontal;
      if (message == WM_MBUTTONDOWN) pressed.part = Close;
      SetCapture(hwnd);
      if (pressed.part == Body) SendMessage(GetParent(hwnd),WM_TAB_ACTIVATE,pressed.id,0);
      return 0;
    case WM_MBUTTONUP:
    case WM_LBUTTONUP: {
      if (GetCapture() != hwnd) return 0;
      HIT hit = Hit(horizontal,GET_Y_LPARAM(data));
      HIT origin = pressed;
      BOOL moved = dragging;
      ReleaseCapture();
      if (moved || hit.id != origin.id || docBusy || docFailed) return 0;
      if (message == WM_MBUTTONUP) {
        if (hit.id) SendMessage(GetParent(hwnd),WM_TAB_CLOSE,hit.id,0);
        return 0;
      }
      if (hit.part != origin.part) return 0;
      if (hit.part == Close) SendMessage(GetParent(hwnd),WM_TAB_CLOSE,hit.id,0);
      if (hit.part == Add) SendMessage(GetParent(hwnd),WM_COMMAND,IDM_FILE_NEW,0);
      if (hit.part == List) TabBarMenu();
      return 0;
    }
    case WM_DESTROY:
      DestroyWindow(tip);
      DeleteObject(regular);
      DeleteObject(strong);
      free(tabs);
      bar = NULL;
      return 0;
  }
  return DefWindowProc(hwnd,message,param,data);
}

HWND TabBarCreate(HWND parent,HINSTANCE instance)
{
  WNDCLASSW type = { .lpfnWndProc = BarProc, .hInstance = instance,
    .hCursor = LoadCursor(NULL,IDC_ARROW), .lpszClassName = L"notepad2mdTabs" };
  RegisterClassW(&type);
  HDC dc = GetDC(parent);
  dpi = GetDeviceCaps(dc,LOGPIXELSX);
  ReleaseDC(parent,dc);
  NONCLIENTMETRICSW metrics = { .cbSize = sizeof(metrics) };
  SystemParametersInfoW(SPI_GETNONCLIENTMETRICS,sizeof(metrics),&metrics,0);
  regular = CreateFontIndirectW(&metrics.lfMessageFont);
  metrics.lfMessageFont.lfWeight = FW_SEMIBOLD;
  strong = CreateFontIndirectW(&metrics.lfMessageFont);
  bar = CreateWindowExW(0,type.lpszClassName,NULL,WS_CHILD|WS_VISIBLE|WS_CLIPSIBLINGS,
                       0,0,0,0,parent,NULL,instance,NULL);
  tip = CreateWindowExW(WS_EX_TOPMOST,TOOLTIPS_CLASSW,NULL,WS_POPUP|TTS_ALWAYSTIP|TTS_NOPREFIX,
                       0,0,0,0,bar,NULL,instance,NULL);
  TOOLINFOW tool = { .cbSize = sizeof(tool), .uFlags = TTF_IDISHWND|TTF_SUBCLASS,
    .hwnd = bar, .uId = (UINT_PTR)bar, .lpszText = tipText };
  SendMessage(tip,TTM_ADDTOOLW,0,(LPARAM)&tool);
  return bar;
}
