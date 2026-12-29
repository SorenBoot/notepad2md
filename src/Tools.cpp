#define _WIN32_WINNT 0x0601
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <shlwapi.h>
#include <algorithm>
#include <array>
#include <new>
#include <string>
#include <vector>
#include "Scintilla.h"
#include "CharClassify.h"
#include "RESearch.h"
#include "resource.h"
#include "Tools.h"
extern "C" {
#include "Helpers.h"
#include "DocTabs.h"
#include "Encoding.h"
#include "MdTools.h"
}

static const size_t toolLimit = 16 * 1024 * 1024;

struct ToolSource {
  UINT_PTR id = 0;
  ULONGLONG revision = 0;
  int start = 0, end = 0;
  UINT codepage = CP_UTF8;
};

struct ToolHunk { int left, right, removed, added; };
struct ToolMatch { int start, end; };
struct ToolCommand { UINT id; std::wstring label, shortcut; };

struct ToolWindow {
  HWND window = nullptr, owner = nullptr, editor = nullptr;
  HWND left = nullptr, right = nullptr, grid = nullptr, reader = nullptr;
  HFONT font = nullptr;
  int command = 0, dpi = 96, current = -1;
  bool updating = true, dirty = false, valid = false;
  ToolSource source;
  MD_CSV csv = {};
  std::vector<ToolHunk> hunks;
  std::vector<ToolMatch> matches;
  std::vector<ToolCommand> commands;
  std::vector<size_t> filtered;
  ~ToolWindow() { Md_CsvFree(&csv); DeleteObject(font); }
};

static ToolWindow *toolWindows[4] = {};

static sptr_t ToolSci(HWND window, UINT message, uptr_t argument = 0, sptr_t value = 0)
{
  return SendMessageW(window,message,argument,value);
}

static std::wstring ToolText(UINT identifier)
{
  WCHAR text[768];
  LoadStringW(g_hInstance,identifier,text,COUNTOF(text));
  return text;
}

static std::wstring ToolWide(const std::string &text, UINT codepage = CP_UTF8)
{
  if (text.empty()) return {};
  const int length = MultiByteToWideChar(codepage,0,text.data(),(int)text.size(),nullptr,0);
  std::wstring result(length,L'\0');
  if (length) MultiByteToWideChar(codepage,0,text.data(),(int)text.size(),&result[0],length);
  return result;
}

static std::string ToolUtf8(const std::wstring &text)
{
  if (text.empty()) return {};
  const int length = WideCharToMultiByte(CP_UTF8,0,text.data(),(int)text.size(),nullptr,0,nullptr,nullptr);
  std::string result(length,'\0');
  if (length) WideCharToMultiByte(CP_UTF8,0,text.data(),(int)text.size(),&result[0],length,nullptr,nullptr);
  return result;
}

static std::wstring ToolNative(HWND window)
{
  std::wstring result(GetWindowTextLengthW(window)+1,L'\0');
  result.resize(GetWindowTextW(window,&result[0],(int)result.size()));
  return result;
}

static std::string ToolRead(HWND editor)
{
  const int length = (int)ToolSci(editor,SCI_GETLENGTH);
  std::string text(length+1,'\0');
  ToolSci(editor,SCI_GETTEXT,length+1,reinterpret_cast<sptr_t>(&text[0]));
  text.resize(length);
  return text;
}

static void ToolSet(HWND editor, const std::string &text)
{
  const bool readOnly = ToolSci(editor,SCI_GETREADONLY) != 0;
  ToolSci(editor,SCI_SETREADONLY,FALSE);
  ToolSci(editor,SCI_BEGINUNDOACTION);
  ToolSci(editor,SCI_SETTARGETSTART,0);
  ToolSci(editor,SCI_SETTARGETEND,ToolSci(editor,SCI_GETLENGTH));
  ToolSci(editor,SCI_REPLACETARGET,text.size(),reinterpret_cast<sptr_t>(text.data()));
  ToolSci(editor,SCI_ENDUNDOACTION);
  ToolSci(editor,SCI_SETREADONLY,readOnly);
}

static void ToolStatus(ToolWindow &tool, const std::wstring &text)
{
  SetDlgItemTextW(tool.window,IDU_STATUS,text.c_str());
}

static void ToolStatus(ToolWindow &tool, UINT identifier)
{
  ToolStatus(tool,ToolText(identifier));
}

static bool ToolClipboard(ToolWindow &tool, const std::string &text)
{
  const std::wstring wide = ToolWide(text);
  HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE,(wide.size()+1)*sizeof(WCHAR));
  if (!memory) { ToolStatus(tool,IDS_TOOL_NOMEM); return false; }
  void *target = GlobalLock(memory);
  if (!target) { GlobalFree(memory); ToolStatus(tool,IDS_TOOL_NOMEM); return false; }
  memcpy(target,wide.c_str(),(wide.size()+1)*sizeof(WCHAR));
  GlobalUnlock(memory);
  if (OpenClipboard(tool.window)) {
    EmptyClipboard();
    if (SetClipboardData(CF_UNICODETEXT,memory)) memory = nullptr;
    CloseClipboard();
  }
  if (memory) { GlobalFree(memory); ToolStatus(tool,IDS_TOOL_CLIPBOARD); return false; }
  ToolStatus(tool,IDS_TOOL_COPIED);
  return true;
}

static int ToolScale(const ToolWindow &tool, int pixels) { return MulDiv(pixels,tool.dpi,96); }

static HWND ToolControl(ToolWindow &tool, LPCWSTR type, DWORD style, int identifier, const std::wstring &text = L"")
{
  HWND control = CreateWindowExW(0,type,text.c_str(),WS_CHILD | WS_VISIBLE | style,0,0,0,0,
    tool.window,reinterpret_cast<HMENU>((INT_PTR)identifier),g_hInstance,nullptr);
  SendMessageW(control,WM_SETFONT,reinterpret_cast<WPARAM>(tool.font),FALSE);
  return control;
}

static void ToolButton(ToolWindow &tool, int identifier, UINT text = 0)
{
  ToolControl(tool,L"BUTTON",WS_TABSTOP | BS_PUSHBUTTON,identifier,ToolText(text ? text : identifier));
}

static HWND ToolEditor(ToolWindow &tool, int identifier, bool readOnly = false)
{
  HWND editor = ToolControl(tool,L"Scintilla",WS_TABSTOP | WS_BORDER,identifier);
  ToolSci(editor,SCI_SETCODEPAGE,CP_UTF8);
  ToolSci(editor,SCI_STYLESETFONT,STYLE_DEFAULT,reinterpret_cast<sptr_t>("Consolas"));
  ToolSci(editor,SCI_STYLESETSIZE,STYLE_DEFAULT,11);
  ToolSci(editor,SCI_STYLECLEARALL);
  ToolSci(editor,SCI_SETMARGINTYPEN,0,SC_MARGIN_NUMBER);
  ToolSci(editor,SCI_SETMARGINWIDTHN,0,ToolScale(tool,48));
  ToolSci(editor,SCI_SETMARGINWIDTHN,1,0);
  ToolSci(editor,SCI_SETMARGINWIDTHN,2,0);
  ToolSci(editor,SCI_SETMODEVENTMASK,SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT);
  ToolSci(editor,SCI_SETREADONLY,readOnly);
  ToolSci(editor,SCI_MARKERDEFINE,1,SC_MARK_BACKGROUND);
  ToolSci(editor,SCI_MARKERDEFINE,2,SC_MARK_BACKGROUND);
  ToolSci(editor,SCI_MARKERDEFINE,3,SC_MARK_BACKGROUND);
  ToolSci(editor,SCI_MARKERSETBACK,1,RGB(255,220,220));
  ToolSci(editor,SCI_MARKERSETBACK,2,RGB(215,245,220));
  ToolSci(editor,SCI_MARKERSETBACK,3,RGB(255,240,195));
  ToolSci(editor,SCI_INDICSETSTYLE,0,INDIC_ROUNDBOX);
  ToolSci(editor,SCI_INDICSETFORE,0,RGB(35,110,205));
  ToolSci(editor,SCI_INDICSETALPHA,0,65);
  return editor;
}

static void ToolColumn(HWND grid, int index, const std::wstring &title, int width)
{
  LVCOLUMNW column = {};
  column.mask = LVCF_TEXT | LVCF_WIDTH;
  column.pszText = const_cast<LPWSTR>(title.c_str());
  column.cx = width;
  ListView_InsertColumn(grid,index,&column);
}

static bool ToolImport(ToolWindow &tool, HWND target, UINT_PTR identifier, bool remember)
{
  if (!tool.updating && ToolSci(target,SCI_GETMODIFY) && MessageBoxW(tool.window,ToolText(IDS_TOOL_REPLACE).c_str(),
      ToolNative(tool.window).c_str(),MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return false;
  DOCSTATE *document = identifier ? DocFind(identifier) : activeDoc;
  if (!document) { ToolStatus(tool,IDS_TOOL_STALE); return false; }
  const bool current = document == activeDoc;
  const HWND reader = current ? tool.editor : tool.reader;
  if (!current) ToolSci(reader,SCI_SETDOCPOINTER,0,document->pointer);
  int start = current ? (int)ToolSci(reader,SCI_GETSELECTIONSTART) : 0;
  int end = current ? (int)ToolSci(reader,SCI_GETSELECTIONEND) : 0;
  const bool selection = end > start;
  if (!selection) { start = 0; end = (int)ToolSci(reader,SCI_GETLENGTH); }
  if (selection && (ToolSci(reader,SCI_GETSELECTIONMODE) != SC_SEL_STREAM || ToolSci(reader,SCI_GETSELECTIONS) != 1)) {
    ToolStatus(tool,IDS_JSON_RANGE);
    return false;
  }
  if ((size_t)(end-start) > toolLimit) { ToolStatus(tool,IDS_TOOL_TOO_BIG); return false; }
  std::string bytes(end-start+1,'\0');
  TextRange range = {{start,end},&bytes[0]};
  ToolSci(reader,SCI_GETTEXTRANGE,0,reinterpret_cast<sptr_t>(&range));
  bytes.resize(end-start);
  const UINT codepage = (UINT)ToolSci(reader,SCI_GETCODEPAGE);
  const std::string text = codepage == CP_UTF8 ? bytes : ToolUtf8(ToolWide(bytes,codepage));
  if (text.size() > toolLimit || Enc_FindInvalidUtf8(reinterpret_cast<const BYTE *>(text.data()),text.size(),0) >= 0) {
    ToolStatus(tool,IDS_TC_ERR_INVALID_SEQ);
    return false;
  }
  const bool updating = tool.updating;
  tool.updating = true;
  ToolSet(target,text);
  ToolSci(target,SCI_SETSAVEPOINT);
  tool.updating = updating;
  if (remember) tool.source = {document->id,document->revision,start,end,codepage};
  return true;
}

static void ToolSources(ToolWindow &tool, int identifier)
{
  HWND combo = ToolControl(tool,L"COMBOBOX",WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,identifier);
  SendMessageW(combo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(ToolText(IDS_TOOL_CURRENT).c_str()));
  SendMessageW(combo,CB_SETITEMDATA,0,0);
  for (DOCSTATE *document = firstDoc; document; document = document->next) {
    const std::wstring label = *document->path ? std::wstring(document->path) :
      ToolText(IDS_UNTITLED)+(document->number > 1 ? L" "+std::to_wstring(document->number) : std::wstring());
    const LRESULT index = SendMessageW(combo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
    SendMessageW(combo,CB_SETITEMDATA,index,document->id);
  }
  SendMessageW(combo,CB_SETCURSEL,0,0);
}

static void ToolPaste(ToolWindow &tool, HWND editor)
{
  if (ToolSci(editor,SCI_GETMODIFY) && MessageBoxW(tool.window,ToolText(IDS_TOOL_REPLACE).c_str(),
      ToolNative(tool.window).c_str(),MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return;
  if (!OpenClipboard(tool.window)) { ToolStatus(tool,IDS_TOOL_CLIPBOARD); return; }
  HANDLE memory = GetClipboardData(CF_UNICODETEXT);
  const WCHAR *text = memory ? static_cast<const WCHAR *>(GlobalLock(memory)) : nullptr;
  std::wstring wide;
  bool available = false;
  if (text) {
    const size_t capacity = GlobalSize(memory)/sizeof(WCHAR);
    const WCHAR *end = std::find(text,text+capacity,L'\0');
    if (end != text+capacity && (size_t)(end-text) <= toolLimit/sizeof(WCHAR)) { wide.assign(text,end); available = true; }
    GlobalUnlock(memory);
  }
  CloseClipboard();
  if (!available) { ToolStatus(tool,IDS_TOOL_CLIPBOARD); return; }
  const std::string bytes = ToolUtf8(wide);
  if (bytes.size() > toolLimit) { ToolStatus(tool,IDS_TOOL_TOO_BIG); return; }
  ToolSet(editor,bytes);
  if (tool.command == IDM_TOOL_REGEX) tool.source.id = 0;
}

static void ToolLayout(ToolWindow &tool)
{
  RECT bounds;
  GetClientRect(tool.window,&bounds);
  const int gap = ToolScale(tool,8), row = ToolScale(tool,29), footer = ToolScale(tool,26);
  const int width = bounds.right, height = bounds.bottom;
  const int half = (width-3*gap)/2;
  const auto place = [&](int identifier, int left, int top, int span, int tall) {
    MoveWindow(GetDlgItem(tool.window,identifier),left,top,std::max(1,span),std::max(1,tall),TRUE);
  };
  place(IDU_STATUS,gap,height-footer,width-2*gap,footer);
  if (tool.command == IDM_TOOL_COMMANDS) {
    place(IDU_SEARCH,gap,gap,width-2*gap,row);
    place(IDU_GRID,gap,2*gap+row,width-2*gap,height-row-footer-3*gap);
    place(IDU_EXECUTE,width-gap-ToolScale(tool,76),height-footer,ToolScale(tool,76),footer-2);
    place(IDU_STATUS,gap,height-footer,width-ToolScale(tool,100),footer);
    ListView_SetColumnWidth(tool.grid,0,std::max(ToolScale(tool,150),width-ToolScale(tool,145)));
    return;
  }
  if (tool.command == IDM_TOOL_DIFF) {
    place(IDU_SOURCE_LEFT,gap,gap,half-ToolScale(tool,70),ToolScale(tool,220));
    place(IDU_LOAD_LEFT,gap+half-ToolScale(tool,64),gap,ToolScale(tool,64),row);
    place(IDU_SOURCE_RIGHT,2*gap+half,gap,half-ToolScale(tool,70),ToolScale(tool,220));
    place(IDU_LOAD_RIGHT,width-gap-ToolScale(tool,64),gap,ToolScale(tool,64),row);
    place(IDU_PASTE,gap,gap*2+row,ToolScale(tool,125),row);
    place(IDU_RUN,gap+ToolScale(tool,134),gap*2+row,ToolScale(tool,80),row);
    place(IDU_PREVIOUS,gap+ToolScale(tool,222),gap*2+row,ToolScale(tool,85),row);
    place(IDU_NEXT,gap+ToolScale(tool,315),gap*2+row,ToolScale(tool,85),row);
    const int top = gap*3+row*2;
    place(IDU_LEFT,gap,top,half,height-top-footer-gap);
    place(IDU_RIGHT,2*gap+half,top,half,height-top-footer-gap);
    return;
  }
  if (tool.command == IDM_TOOL_CSV) {
    place(IDU_LOAD_LEFT,gap,gap,ToolScale(tool,178),row);
    place(IDU_PASTE,gap+ToolScale(tool,186),gap,ToolScale(tool,126),row);
    place(IDU_DELIMITER,gap+ToolScale(tool,320),gap,ToolScale(tool,138),ToolScale(tool,180));
    place(IDU_HEADER,gap+ToolScale(tool,468),gap,ToolScale(tool,190),row);
    place(IDU_COLUMN,gap,gap*2+row,ToolScale(tool,260),ToolScale(tool,220));
    place(IDU_COPY,gap+ToolScale(tool,268),gap*2+row,ToolScale(tool,78),row);
    place(IDU_RUN,gap+ToolScale(tool,354),gap*2+row,ToolScale(tool,80),row);
    const int top = gap*3+row*2, raw = std::max(row*2,(height-top-footer)/3);
    place(IDU_LEFT,gap,top,width-2*gap,raw);
    place(IDU_GRID,gap,top+raw+gap,width-2*gap,height-top-raw-footer-2*gap);
    return;
  }
  place(IDU_LABEL_PATTERN,gap,gap,ToolScale(tool,84),row);
  place(IDU_PATTERN,gap+ToolScale(tool,88),gap,width-ToolScale(tool,236)-2*gap,row);
  place(IDU_CASE,width-ToolScale(tool,140)-gap,gap,ToolScale(tool,140),row);
  place(IDU_LABEL_REPLACEMENT,gap,gap*2+row,ToolScale(tool,84),row);
  place(IDU_REPLACEMENT,gap+ToolScale(tool,88),gap*2+row,width-ToolScale(tool,88)-2*gap,row);
  const int toolbar = gap*3+row*2;
  place(IDU_LOAD_LEFT,gap,toolbar,ToolScale(tool,178),row);
  place(IDU_RUN,gap+ToolScale(tool,186),toolbar,ToolScale(tool,80),row);
  place(IDU_APPLY,gap+ToolScale(tool,274),toolbar,ToolScale(tool,150),row);
  place(IDU_COPY,gap+ToolScale(tool,432),toolbar,ToolScale(tool,78),row);
  const int labels = toolbar+row+gap, top = labels+ToolScale(tool,22);
  const int captures = ToolScale(tool,150), pane = height-top-footer-captures-2*gap;
  place(IDU_LABEL_LEFT,gap,labels,half,ToolScale(tool,22));
  place(IDU_LABEL_RIGHT,half+2*gap,labels,half,ToolScale(tool,22));
  place(IDU_LEFT,gap,top,half,pane);
  place(IDU_RIGHT,half+2*gap,top,half,pane);
  place(IDU_GRID,gap,top+pane+gap,width-2*gap,captures);
  ListView_SetColumnWidth(tool.grid,2,std::max(ToolScale(tool,200),width-ToolScale(tool,200)));
}

static std::vector<std::string> ToolLines(HWND editor)
{
  const int count = (int)ToolSci(editor,SCI_GETLINECOUNT);
  std::vector<std::string> lines;
  lines.reserve(count);
  for (int line = 0; line < count; ++line) {
    const int length = (int)ToolSci(editor,SCI_LINELENGTH,line);
    std::string text(length+1,'\0');
    ToolSci(editor,SCI_GETLINE,line,reinterpret_cast<sptr_t>(&text[0]));
    text.resize(length);
    lines.push_back(std::move(text));
  }
  return lines;
}

static bool ToolDiff(ToolWindow &tool)
{
  if ((size_t)ToolSci(tool.left,SCI_GETLENGTH) > toolLimit || (size_t)ToolSci(tool.right,SCI_GETLENGTH) > toolLimit) {
    ToolStatus(tool,IDS_TOOL_TOO_BIG);
    return false;
  }
  tool.valid = false;
  EnableWindow(GetDlgItem(tool.window,IDU_PREVIOUS),FALSE);
  EnableWindow(GetDlgItem(tool.window,IDU_NEXT),FALSE);
  ToolSci(tool.left,SCI_MARKERDELETEALL,-1);
  ToolSci(tool.right,SCI_MARKERDELETEALL,-1);
  tool.hunks.clear();
  tool.current = -1;
  const auto left = ToolLines(tool.left), right = ToolLines(tool.right);
  const int leftCount = (int)left.size(), rightCount = (int)right.size();
  std::vector<std::vector<int>> trace;
  std::vector<char> operations;
  bool found = false;
  for (int distance = 0; distance <= leftCount+rightCount; ++distance) {
    if ((size_t)(distance+1)*(distance+1) > toolLimit) {
      ToolStatus(tool,IDS_TOOL_COMPLEX);
      return false;
    }
    std::vector<int> frontier(distance*2+1,0);
    const auto previous = [&](int diagonal) { return trace.back()[diagonal+distance-1]; };
    for (int diagonal = -distance; diagonal <= distance; diagonal += 2) {
      int horizontal = distance == 0 ? 0 : diagonal == -distance ? previous(diagonal+1) :
        diagonal == distance ? previous(diagonal-1)+1 :
        previous(diagonal-1) < previous(diagonal+1) ? previous(diagonal+1) : previous(diagonal-1)+1;
      int vertical = horizontal-diagonal;
      while (horizontal < leftCount && vertical < rightCount && left[horizontal] == right[vertical]) { ++horizontal; ++vertical; }
      frontier[diagonal+distance] = horizontal;
      if (horizontal >= leftCount && vertical >= rightCount) { found = true; break; }
    }
    trace.push_back(std::move(frontier));
    if (found) break;
  }
  int horizontal = leftCount, vertical = rightCount;
  for (int distance = (int)trace.size()-1; distance > 0; --distance) {
    const int diagonal = horizontal-vertical;
    const auto &frontier = trace[distance-1];
    const auto previous = [&](int slot) { return frontier[slot+distance-1]; };
    const int last = diagonal == -distance || (diagonal != distance && previous(diagonal-1) < previous(diagonal+1)) ? diagonal+1 : diagonal-1;
    const int priorHorizontal = previous(last), priorVertical = priorHorizontal-last;
    while (horizontal > priorHorizontal && vertical > priorVertical) { operations.push_back('='); --horizontal; --vertical; }
    operations.push_back(horizontal == priorHorizontal ? '+' : '-');
    if (horizontal == priorHorizontal) --vertical;
    if (horizontal != priorHorizontal) --horizontal;
  }
  while (horizontal > 0 && vertical > 0) { operations.push_back('='); --horizontal; --vertical; }
  std::reverse(operations.begin(),operations.end());
  int leftLine = 0, rightLine = 0;
  for (size_t index = 0; index < operations.size();) {
    if (operations[index] == '=') { ++leftLine; ++rightLine; ++index; continue; }
    ToolHunk hunk = {leftLine,rightLine,0,0};
    while (index < operations.size() && operations[index] != '=') {
      if (operations[index] == '-') { ++hunk.removed; ++leftLine; }
      if (operations[index] == '+') { ++hunk.added; ++rightLine; }
      ++index;
    }
    tool.hunks.push_back(hunk);
    for (int offset = 0; offset < hunk.removed; ++offset) ToolSci(tool.left,SCI_MARKERADD,hunk.left+offset,hunk.added ? 3 : 1);
    for (int offset = 0; offset < hunk.added; ++offset) ToolSci(tool.right,SCI_MARKERADD,hunk.right+offset,hunk.removed ? 3 : 2);
  }
  EnableWindow(GetDlgItem(tool.window,IDU_PREVIOUS),!tool.hunks.empty());
  EnableWindow(GetDlgItem(tool.window,IDU_NEXT),!tool.hunks.empty());
  tool.valid = true;
  return true;
}

static void ToolDifference(ToolWindow &tool, int direction)
{
  if (!tool.valid) { ToolStatus(tool,IDS_TOOL_CHANGED); return; }
  if (tool.hunks.empty()) { ToolStatus(tool,IDS_TOOL_SAME); return; }
  tool.current = (tool.current+direction+(int)tool.hunks.size())%(int)tool.hunks.size();
  const ToolHunk &hunk = tool.hunks[tool.current];
  for (const bool left : {true,false}) {
    const HWND editor = left ? tool.left : tool.right;
    const int line = std::min(left ? hunk.left : hunk.right,(int)ToolSci(editor,SCI_GETLINECOUNT)-1);
    ToolSci(editor,SCI_GOTOLINE,line);
    ToolSci(editor,SCI_SCROLLCARET);
  }
  WCHAR status[128];
  _snwprintf(status,COUNTOF(status),ToolText(IDS_TOOL_DIFF_COUNT).c_str(),(int)tool.hunks.size(),tool.current+1,(int)tool.hunks.size());
  ToolStatus(tool,status);
}

static std::wstring ToolDisplay(const std::string &text)
{
  std::wstring display;
  for (const WCHAR character : ToolWide(text)) {
    if (character == L'\r') continue;
    if (character == L'\n') { display += L" \u23ce "; continue; }
    if (character == L'\t') { display += L" \u21e5 "; continue; }
    display += character;
    if (display.size() > 700) { display += L"..."; break; }
  }
  return display;
}

static void ToolRegex(ToolWindow &tool)
{
  tool.valid = false;
  tool.matches.clear();
  ListView_DeleteAllItems(tool.grid);
  EnableWindow(GetDlgItem(tool.window,IDU_APPLY),FALSE);
  ToolSci(tool.left,SCI_SETINDICATORCURRENT,0);
  ToolSci(tool.left,SCI_INDICATORCLEARRANGE,0,ToolSci(tool.left,SCI_GETLENGTH));
  tool.updating = true;
  ToolSet(tool.right,"");
  tool.updating = false;
  const std::string pattern = ToolUtf8(ToolNative(GetDlgItem(tool.window,IDU_PATTERN)));
  if (pattern.empty()) { ToolStatus(tool,IDS_TOOL_PATTERN_EMPTY); return; }
  const bool matchCase = IsDlgButtonChecked(tool.window,IDU_CASE) == BST_CHECKED;
  CharClassify classes;
  RESearch expression(&classes);
  const char *error = expression.Compile(pattern.data(),(int)pattern.size(),matchCase,true);
  if (error) {
    WCHAR status[768];
    _snwprintf(status,COUNTOF(status),ToolText(IDS_TOOL_PATTERN_ERROR).c_str(),ToolWide(error).c_str());
    ToolStatus(tool,status);
    return;
  }
  int groups = 0;
  int classStart = -1;
  for (size_t index = 0; index < pattern.size(); ++index) {
    if (pattern[index] == '\\') { ++index; continue; }
    if (classStart >= 0) {
      const size_t first = (size_t)classStart+1+(pattern[classStart+1] == '^' ? 1 : 0);
      if (pattern[index] == ']' && index > first) classStart = -1;
      continue;
    }
    if (pattern[index] == '[') { classStart = (int)index; continue; }
    if (pattern[index] == '(') ++groups;
  }
  const std::string replacement = ToolUtf8(ToolNative(GetDlgItem(tool.window,IDU_REPLACEMENT)));
  const std::string input = ToolRead(tool.left);
  if (input.size() > toolLimit) { ToolStatus(tool,IDS_TOOL_TOO_BIG); return; }
  ToolSci(tool.left,SCI_SETSEARCHFLAGS,SCFIND_REGEXP | SCFIND_POSIX | (matchCase ? SCFIND_MATCHCASE : 0));
  std::string output;
  int position = 0, copied = 0;
  while (position <= (int)input.size()) {
    ToolSci(tool.left,SCI_SETTARGETSTART,position);
    ToolSci(tool.left,SCI_SETTARGETEND,input.size());
    const int start = (int)ToolSci(tool.left,SCI_SEARCHINTARGET,pattern.size(),reinterpret_cast<sptr_t>(pattern.data()));
    if (start < 0) break;
    const int end = (int)ToolSci(tool.left,SCI_GETTARGETEND);
    if (tool.matches.size() == 10000) { ToolStatus(tool,IDS_TOOL_TOO_MANY); return; }
    std::array<std::string,10> captures;
    captures[0] = input.substr(start,end-start);
    for (int group = 1; group <= groups; ++group) {
      const int length = (int)ToolSci(tool.left,SCI_GETTAG,group);
      captures[group].resize(length+1);
      ToolSci(tool.left,SCI_GETTAG,group,reinterpret_cast<sptr_t>(&captures[group][0]));
      captures[group].resize(length);
    }
    std::string expanded;
    for (size_t index = 0; index < replacement.size(); ++index) {
      if (replacement[index] != '\\' || index+1 == replacement.size()) { expanded += replacement[index]; continue; }
      const char next = replacement[index+1];
      if (next >= '1' && next <= '9') { expanded += captures[next-'0']; ++index; continue; }
      const std::string letters = "abfnrtv\\", controls = "\a\b\f\n\r\t\v\\";
      const size_t escaped = letters.find(next);
      if (escaped != std::string::npos) { expanded += controls[escaped]; ++index; continue; }
      expanded += '\\';
    }
    if (output.size()+(size_t)(start-copied)+expanded.size()+input.size()-end > toolLimit) { ToolStatus(tool,IDS_TOOL_TOO_MANY); return; }
    output.append(input,copied,start-copied);
    output += expanded;
    copied = end;
    ToolSci(tool.left,SCI_INDICATORFILLRANGE,start,end-start);
    const int row = (int)tool.matches.size();
    const std::wstring number = std::to_wstring(row+1);
    LVITEMW entry = {};
    entry.mask = LVIF_TEXT;
    entry.iItem = row;
    entry.pszText = const_cast<LPWSTR>(number.c_str());
    ListView_InsertItem(tool.grid,&entry);
    const std::wstring location = std::to_wstring(ToolSci(tool.left,SCI_LINEFROMPOSITION,start)+1)+L":"+
      std::to_wstring(ToolSci(tool.left,SCI_GETCOLUMN,start)+1);
    ListView_SetItemText(tool.grid,row,1,const_cast<LPWSTR>(location.c_str()));
    std::wstring values = L"0: "+ToolDisplay(captures[0]);
    for (int group = 1; group <= groups; ++group) values += L"  |  "+std::to_wstring(group)+L": "+ToolDisplay(captures[group]);
    ListView_SetItemText(tool.grid,row,2,const_cast<LPWSTR>(values.c_str()));
    tool.matches.push_back({start,end});
    position = end > start ? end : (int)ToolSci(tool.left,SCI_POSITIONAFTER,end);
    if (end == start && (position <= end || end == (int)input.size())) break;
  }
  output.append(input,copied,std::string::npos);
  tool.updating = true;
  ToolSet(tool.right,output);
  tool.updating = false;
  tool.valid = true;
  EnableWindow(GetDlgItem(tool.window,IDU_APPLY),tool.source.id != 0);
  WCHAR status[1024];
  _snwprintf(status,COUNTOF(status),ToolText(IDS_TOOL_MATCH_COUNT).c_str(),(int)tool.matches.size(),ToolText(IDS_TOOL_REGEX_HINT).c_str());
  ToolStatus(tool,status);
}

static void ToolApply(ToolWindow &tool)
{
  ToolRegex(tool);
  if (!tool.valid) return;
  DOCSTATE *document = DocFind(tool.source.id);
  if (docBusy || docFailed || !document || document->revision != tool.source.revision || document->readOnly) { ToolStatus(tool,IDS_TOOL_STALE); return; }
  const std::string preview = ToolRead(tool.right);
  const std::wstring wide = ToolWide(preview);
  BOOL lost = FALSE;
  const UINT codepage = tool.source.codepage;
  const int length = preview.empty() ? 0 : WideCharToMultiByte(codepage,0,wide.data(),(int)wide.size(),nullptr,0,nullptr,codepage == CP_UTF8 ? nullptr : &lost);
  if (lost || (!preview.empty() && !length)) { ToolStatus(tool,IDS_JSON_ENCODING); return; }
  std::string bytes(length,'\0');
  if (length) WideCharToMultiByte(codepage,0,wide.data(),(int)wide.size(),&bytes[0],length,nullptr,nullptr);
  docBusy = TRUE;
  const int decision = MessageBoxW(tool.window,ToolText(IDS_TOOL_APPLY).c_str(),ToolNative(tool.window).c_str(),MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2);
  if (decision != IDYES) { docBusy = FALSE; return; }
  if (!DocActivate(tool.source.id) || document->revision != tool.source.revision || ToolSci(tool.editor,SCI_GETREADONLY)) {
    docBusy = FALSE;
    ToolStatus(tool,IDS_TOOL_STALE);
    return;
  }
  ToolSci(tool.editor,SCI_BEGINUNDOACTION);
  ToolSci(tool.editor,SCI_SETTARGETSTART,tool.source.start);
  ToolSci(tool.editor,SCI_SETTARGETEND,tool.source.end);
  ToolSci(tool.editor,SCI_REPLACETARGET,bytes.size(),reinterpret_cast<sptr_t>(bytes.data()));
  ToolSci(tool.editor,SCI_SETSEL,tool.source.start,tool.source.start+bytes.size());
  ToolSci(tool.editor,SCI_ENDUNDOACTION);
  tool.source.end = tool.source.start+(int)bytes.size();
  tool.source.revision = document->revision;
  docBusy = FALSE;
  DocRefresh();
  ToolStatus(tool,IDS_TOOL_APPLIED);
}

static std::string ToolCell(const ToolWindow &tool, size_t row, size_t column)
{
  if (column >= tool.csv.count[row]) return {};
  const MD_CSV_CELL &cell = tool.csv.cells[tool.csv.first[row]+column];
  return std::string(tool.csv.text+cell.off,cell.len);
}

static void ToolCsv(ToolWindow &tool)
{
  ListView_SetItemCountEx(tool.grid,0,0);
  while (ListView_DeleteColumn(tool.grid,0)) {}
  SendDlgItemMessageW(tool.window,IDU_COLUMN,CB_RESETCONTENT,0,0);
  SendDlgItemMessageW(tool.window,IDU_COLUMN,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(ToolText(IDS_TOOL_ALL_COLUMNS).c_str()));
  SendDlgItemMessageW(tool.window,IDU_COLUMN,CB_SETCURSEL,0,0);
  Md_CsvFree(&tool.csv);
  const std::string input = ToolRead(tool.left);
  if (input.empty()) { ToolStatus(tool,IDS_TOOL_SOURCE); return; }
  if (input.size() > toolLimit) { ToolStatus(tool,IDS_TOOL_TOO_BIG); return; }
  const int choice = (int)SendDlgItemMessageW(tool.window,IDU_DELIMITER,CB_GETCURSEL,0,0);
  const char delimiters[] = {0,',','\t',';','|'};
  if (!Md_CsvParse(input.data(),input.size(),delimiters[choice],&tool.csv)) { ToolStatus(tool,IDS_TOOL_CSV_ERROR); return; }
  const bool header = IsDlgButtonChecked(tool.window,IDU_HEADER) == BST_CHECKED;
  const int rows = (int)tool.csv.rows-(header ? 1 : 0);
  for (size_t column = 0; column < tool.csv.columns; ++column) {
    WCHAR label[64];
    _snwprintf(label,COUNTOF(label),ToolText(IDS_TOOL_COLUMN).c_str(),(int)column+1);
    const std::wstring title = header && !ToolCell(tool,0,column).empty() ? ToolDisplay(ToolCell(tool,0,column)) : std::wstring(label);
    ToolColumn(tool.grid,(int)column,title,ToolScale(tool,170));
    SendDlgItemMessageW(tool.window,IDU_COLUMN,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(title.c_str()));
  }
  ListView_SetItemCountEx(tool.grid,rows,LVSICF_NOSCROLL);
  WCHAR status[160];
  _snwprintf(status,COUNTOF(status),ToolText(IDS_TOOL_CSV_COUNT).c_str(),rows,(int)tool.csv.columns);
  ToolStatus(tool,status);
}

static void ToolCopyCsv(ToolWindow &tool)
{
  if (ListView_GetSelectedCount(tool.grid) == 0) { ToolStatus(tool,IDS_TOOL_SELECT_ROWS); return; }
  const int choice = (int)SendDlgItemMessageW(tool.window,IDU_COLUMN,CB_GETCURSEL,0,0);
  const bool header = IsDlgButtonChecked(tool.window,IDU_HEADER) == BST_CHECKED;
  std::string text;
  bool firstRow = true;
  for (int row = ListView_GetNextItem(tool.grid,-1,LVNI_SELECTED); row >= 0; row = ListView_GetNextItem(tool.grid,row,LVNI_SELECTED)) {
    if (!firstRow) text += "\r\n";
    firstRow = false;
    const size_t start = choice > 0 ? (size_t)choice-1 : 0;
    const size_t end = choice > 0 ? (size_t)choice : tool.csv.columns;
    for (size_t column = start; column < end; ++column) {
      if (column != start) text += '\t';
      const std::string cell = ToolCell(tool,row+(header ? 1 : 0),column);
      const bool quote = cell.find_first_of("\t\r\n\"") != std::string::npos;
      if (quote) text += '"';
      for (const char character : cell) { text += character; if (character == '"') text += '"'; }
      if (quote) text += '"';
    }
  }
  ToolClipboard(tool,text);
}

static std::wstring ToolMenuLabel(std::wstring label)
{
  const size_t mnemonic = label.find(L"(&");
  if (mnemonic != std::wstring::npos && mnemonic+3 < label.size() && label[mnemonic+3] == ')') label.erase(mnemonic,4);
  std::wstring result;
  for (size_t index = 0; index < label.size(); ++index) {
    if (label[index] != '&') { result += label[index]; continue; }
    if (index+1 < label.size() && label[index+1] == '&') { result += '&'; ++index; }
  }
  return result;
}

static void ToolCollect(ToolWindow &tool, HMENU menu, const std::wstring &path, bool enabled)
{
  for (int index = 0; index < GetMenuItemCount(menu); ++index) {
    WCHAR label[512];
    MENUITEMINFOW item = {};
    item.cbSize = sizeof(item);
    item.fMask = MIIM_ID | MIIM_SUBMENU | MIIM_STATE | MIIM_FTYPE | MIIM_STRING;
    item.dwTypeData = label;
    item.cch = COUNTOF(label);
    GetMenuItemInfoW(menu,index,TRUE,&item);
    if (item.fType & MFT_SEPARATOR) continue;
    const bool available = enabled && !(item.fState & (MFS_DISABLED | MFS_GRAYED));
    std::wstring text = ToolMenuLabel(label), shortcut;
    const size_t tab = text.find(L'\t');
    if (tab != std::wstring::npos) { shortcut = text.substr(tab+1); text.resize(tab); }
    const std::wstring name = path.empty() ? text : path+L" > "+text;
    if (item.hSubMenu) { ToolCollect(tool,item.hSubMenu,name,available); continue; }
    if (available && item.wID != IDM_TOOL_COMMANDS) tool.commands.push_back({item.wID,name,shortcut});
  }
}

static void ToolFilter(ToolWindow &tool)
{
  const std::wstring query = ToolNative(GetDlgItem(tool.window,IDU_SEARCH));
  tool.filtered.clear();
  ListView_DeleteAllItems(tool.grid);
  for (size_t index = 0; index < tool.commands.size(); ++index) {
    const ToolCommand &command = tool.commands[index];
    bool matches = true;
    for (size_t start = 0; start < query.size();) {
      const size_t word = query.find_first_not_of(L" \t",start);
      if (word == std::wstring::npos) break;
      const size_t end = query.find_first_of(L" \t",word);
      const std::wstring term = query.substr(word,end == std::wstring::npos ? end : end-word);
      if (!StrStrIW(command.label.c_str(),term.c_str()) && !StrStrIW(command.shortcut.c_str(),term.c_str())) { matches = false; break; }
      if (end == std::wstring::npos) break;
      start = end;
    }
    if (!matches) continue;
    LVITEMW item = {};
    item.mask = LVIF_TEXT;
    item.iItem = (int)tool.filtered.size();
    item.pszText = const_cast<LPWSTR>(command.label.c_str());
    ListView_InsertItem(tool.grid,&item);
    ListView_SetItemText(tool.grid,item.iItem,1,const_cast<LPWSTR>(command.shortcut.c_str()));
    tool.filtered.push_back(index);
  }
  if (!tool.filtered.empty()) ListView_SetItemState(tool.grid,0,LVIS_SELECTED | LVIS_FOCUSED,LVIS_SELECTED | LVIS_FOCUSED);
  EnableWindow(GetDlgItem(tool.window,IDU_EXECUTE),!tool.filtered.empty());
  WCHAR status[96];
  _snwprintf(status,COUNTOF(status),ToolText(IDS_TOOL_COMMAND_COUNT).c_str(),(int)tool.filtered.size());
  ToolStatus(tool,tool.filtered.empty() ? ToolText(IDS_TOOL_NO_COMMAND) : std::wstring(status));
}

static void ToolExecute(ToolWindow &tool)
{
  const int selected = ListView_GetNextItem(tool.grid,-1,LVNI_SELECTED);
  if (selected < 0) return;
  const UINT command = tool.commands[tool.filtered[selected]].id;
  const HWND owner = tool.owner;
  const UINT state = GetMenuState(GetMenu(owner),command,MF_BYCOMMAND);
  if (state == (UINT)-1 || (state & (MF_DISABLED | MF_GRAYED))) { ToolStatus(tool,IDS_TOOL_NO_COMMAND); return; }
  DestroyWindow(tool.window);
  PostMessageW(owner,WM_COMMAND,command,0);
}

static void ToolRun(ToolWindow &tool)
{
  KillTimer(tool.window,1);
  if (tool.command == IDM_TOOL_DIFF) {
    if (!ToolDiff(tool)) return;
    ToolDifference(tool,1);
    return;
  }
  if (tool.command == IDM_TOOL_REGEX) { ToolRegex(tool); return; }
  if (tool.command == IDM_TOOL_CSV) { ToolCsv(tool); return; }
  ToolExecute(tool);
}

static void ToolInitialize(ToolWindow &tool)
{
  HDC dc = GetDC(tool.window);
  tool.dpi = GetDeviceCaps(dc,LOGPIXELSX);
  ReleaseDC(tool.window,dc);
  LOGFONTW font;
  GetObjectW(reinterpret_cast<HFONT>(SendMessageW(tool.window,WM_GETFONT,0,0)),sizeof(font),&font);
  tool.font = CreateFontIndirectW(&font);
  ToolControl(tool,L"STATIC",SS_LEFT | SS_CENTERIMAGE | SS_ENDELLIPSIS,IDU_STATUS);
  if (tool.command == IDM_TOOL_COMMANDS) {
    ToolControl(tool,L"EDIT",WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL,IDU_SEARCH);
    ToolButton(tool,IDU_EXECUTE);
    tool.grid = ToolControl(tool,WC_LISTVIEWW,WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,IDU_GRID);
    ListView_SetExtendedListViewStyle(tool.grid,LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    ToolColumn(tool.grid,0,ToolText(IDS_TOOL_COMMAND),ToolScale(tool,520));
    ToolColumn(tool.grid,1,ToolText(IDS_TOOL_SHORTCUT),ToolScale(tool,120));
    ToolCollect(tool,GetMenu(tool.owner),L"",true);
    ToolFilter(tool);
    tool.updating = false;
    return;
  }
  tool.left = ToolEditor(tool,IDU_LEFT);
  tool.reader = CreateWindowExW(0,L"Scintilla",L"",WS_CHILD,0,0,0,0,tool.window,nullptr,g_hInstance,nullptr);
  ToolButton(tool,IDU_RUN,tool.command == IDM_TOOL_DIFF ? IDU_RUN : IDS_TOOL_PREVIEW);
  ToolButton(tool,IDU_LOAD_LEFT,tool.command == IDM_TOOL_DIFF ? IDU_LOAD_RIGHT : IDU_LOAD_LEFT);
  if (tool.command == IDM_TOOL_DIFF) {
    tool.right = ToolEditor(tool,IDU_RIGHT);
    ToolSources(tool,IDU_SOURCE_LEFT);
    ToolSources(tool,IDU_SOURCE_RIGHT);
    ToolButton(tool,IDU_LOAD_RIGHT);
    ToolButton(tool,IDU_PASTE);
    ToolButton(tool,IDU_PREVIOUS);
    ToolButton(tool,IDU_NEXT);
    ToolImport(tool,tool.left,0,false);
    DOCSTATE *other = firstDoc;
    while (other && other == activeDoc) other = other->next;
    if (other) {
      ToolImport(tool,tool.right,other->id,false);
      HWND combo = GetDlgItem(tool.window,IDU_SOURCE_RIGHT);
      for (int index = 1; index < SendMessageW(combo,CB_GETCOUNT,0,0); ++index)
        if ((UINT_PTR)SendMessageW(combo,CB_GETITEMDATA,index,0) == other->id) SendMessageW(combo,CB_SETCURSEL,index,0);
    }
  }
  if (tool.command == IDM_TOOL_REGEX) {
    tool.right = ToolEditor(tool,IDU_RIGHT,true);
    ToolControl(tool,L"STATIC",SS_CENTERIMAGE,IDU_LABEL_PATTERN,L"Regex");
    ToolControl(tool,L"STATIC",SS_CENTERIMAGE,IDU_LABEL_REPLACEMENT,ToolText(IDS_TOOL_REPLACEMENT));
    ToolControl(tool,L"STATIC",SS_CENTERIMAGE,IDU_LABEL_LEFT,ToolText(IDS_TOOL_INPUT));
    ToolControl(tool,L"STATIC",SS_CENTERIMAGE,IDU_LABEL_RIGHT,ToolText(IDS_TOOL_RESULT));
    ToolControl(tool,L"EDIT",WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL,IDU_PATTERN);
    ToolControl(tool,L"EDIT",WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL,IDU_REPLACEMENT);
    ToolControl(tool,L"BUTTON",WS_TABSTOP | BS_AUTOCHECKBOX,IDU_CASE,ToolText(IDU_CASE));
    CheckDlgButton(tool.window,IDU_CASE,BST_CHECKED);
    ToolButton(tool,IDU_APPLY);
    ToolButton(tool,IDU_COPY);
    tool.grid = ToolControl(tool,WC_LISTVIEWW,WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,IDU_GRID);
    ListView_SetExtendedListViewStyle(tool.grid,LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    ToolColumn(tool.grid,0,L"#",ToolScale(tool,45));
    ToolColumn(tool.grid,1,ToolText(IDS_TOOL_LINE_COLUMN),ToolScale(tool,120));
    ToolColumn(tool.grid,2,ToolText(IDS_TOOL_MATCH),ToolScale(tool,650));
    ToolImport(tool,tool.left,0,true);
  }
  if (tool.command == IDM_TOOL_CSV) {
    ToolButton(tool,IDU_PASTE);
    ToolButton(tool,IDU_COPY);
    ToolControl(tool,L"COMBOBOX",WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,IDU_DELIMITER);
    for (const std::wstring &label : {ToolText(IDS_TOOL_AUTO),std::wstring(L","),std::wstring(L"Tab"),std::wstring(L";"),std::wstring(L"|")})
      SendDlgItemMessageW(tool.window,IDU_DELIMITER,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
    SendDlgItemMessageW(tool.window,IDU_DELIMITER,CB_SETCURSEL,0,0);
    ToolControl(tool,L"BUTTON",WS_TABSTOP | BS_AUTOCHECKBOX,IDU_HEADER,ToolText(IDU_HEADER));
    CheckDlgButton(tool.window,IDU_HEADER,BST_CHECKED);
    ToolControl(tool,L"COMBOBOX",WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,IDU_COLUMN);
    tool.grid = ToolControl(tool,WC_LISTVIEWW,WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_OWNERDATA | LVS_SHOWSELALWAYS,IDU_GRID);
    ListView_SetExtendedListViewStyle(tool.grid,LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
    ToolImport(tool,tool.left,0,false);
  }
  tool.updating = false;
  ToolRun(tool);
  ToolSci(tool.left,SCI_EMPTYUNDOBUFFER);
}

static INT_PTR ToolDispatch(ToolWindow &tool, UINT message, WPARAM wParam, LPARAM lParam)
{
  switch (message) {
    case WM_INITDIALOG:
      ToolInitialize(tool);
      ToolLayout(tool);
      CenterDlgInParent(tool.window);
      return TRUE;
    case WM_SIZE:
      if (wParam != SIZE_MINIMIZED && GetDlgItem(tool.window,IDU_STATUS)) ToolLayout(tool);
      return TRUE;
    case WM_GETMINMAXINFO: {
      MINMAXINFO *limits = reinterpret_cast<MINMAXINFO *>(lParam);
      limits->ptMinTrackSize.x = ToolScale(tool,tool.command == IDM_TOOL_COMMANDS ? 540 : 780);
      limits->ptMinTrackSize.y = ToolScale(tool,tool.command == IDM_TOOL_COMMANDS ? 320 : 560);
      return TRUE;
    }
    case WM_TIMER:
      ToolRun(tool);
      return TRUE;
    case WM_COMMAND: {
      const int identifier = LOWORD(wParam), notification = HIWORD(wParam);
      if (identifier == IDCANCEL) { SendMessageW(tool.window,WM_CLOSE,0,0); return TRUE; }
      if (tool.updating) return TRUE;
      if (identifier == IDU_SEARCH && notification == EN_CHANGE) { ToolFilter(tool); return TRUE; }
      if ((identifier == IDU_PATTERN || identifier == IDU_REPLACEMENT) && notification == EN_CHANGE) {
        tool.dirty = true;
        tool.valid = false;
        EnableWindow(GetDlgItem(tool.window,IDU_APPLY),FALSE);
        SetTimer(tool.window,1,200,nullptr);
        return TRUE;
      }
      if (notification == CBN_SELCHANGE && (identifier == IDU_DELIMITER || identifier == IDU_COLUMN)) {
        if (identifier == IDU_DELIMITER) ToolRun(tool);
        return TRUE;
      }
      if (notification != BN_CLICKED) return FALSE;
      if (identifier == IDU_PREVIOUS || identifier == IDU_NEXT) { ToolDifference(tool,identifier == IDU_NEXT ? 1 : -1); return TRUE; }
      if (identifier == IDU_RUN || identifier == IDOK) { ToolRun(tool); return TRUE; }
      if (identifier == IDU_EXECUTE) { ToolExecute(tool); return TRUE; }
      if (identifier == IDU_CASE || identifier == IDU_HEADER) { ToolRun(tool); return TRUE; }
      if (identifier == IDU_APPLY) { ToolApply(tool); return TRUE; }
      if (identifier == IDU_COPY) {
        if (tool.command == IDM_TOOL_CSV) { ToolCopyCsv(tool); return TRUE; }
        if (tool.valid) ToolClipboard(tool,ToolRead(tool.right));
        return TRUE;
      }
      if (identifier == IDU_LOAD_LEFT || identifier == IDU_LOAD_RIGHT) {
        const bool right = identifier == IDU_LOAD_RIGHT;
        UINT_PTR source = 0;
        if (tool.command == IDM_TOOL_DIFF) {
          HWND combo = GetDlgItem(tool.window,right ? IDU_SOURCE_RIGHT : IDU_SOURCE_LEFT);
          source = (UINT_PTR)SendMessageW(combo,CB_GETITEMDATA,SendMessageW(combo,CB_GETCURSEL,0,0),0);
        }
        if (ToolImport(tool,right ? tool.right : tool.left,source,tool.command == IDM_TOOL_REGEX)) ToolRun(tool);
        return TRUE;
      }
      if (identifier == IDU_PASTE) { ToolPaste(tool,tool.command == IDM_TOOL_DIFF ? tool.right : tool.left); ToolRun(tool); return TRUE; }
      return FALSE;
    }
    case WM_NOTIFY: {
      NMHDR *event = reinterpret_cast<NMHDR *>(lParam);
      if (event->hwndFrom == tool.grid) {
        if (tool.command == IDM_TOOL_COMMANDS && event->code == NM_DBLCLK) { ToolExecute(tool); return TRUE; }
        if (tool.command == IDM_TOOL_CSV && event->code == LVN_GETDISPINFOW) {
          NMLVDISPINFOW *request = reinterpret_cast<NMLVDISPINFOW *>(lParam);
          const bool header = IsDlgButtonChecked(tool.window,IDU_HEADER) == BST_CHECKED;
          const std::wstring text = ToolDisplay(ToolCell(tool,request->item.iItem+(header ? 1 : 0),request->item.iSubItem));
          if (request->item.mask & LVIF_TEXT) lstrcpynW(request->item.pszText,text.c_str(),request->item.cchTextMax);
          return TRUE;
        }
        if (tool.command == IDM_TOOL_REGEX && event->code == LVN_ITEMCHANGED) {
          const NMLISTVIEW *change = reinterpret_cast<NMLISTVIEW *>(lParam);
          if ((change->uChanged & LVIF_STATE) && (change->uNewState & LVIS_SELECTED)) {
            const ToolMatch &match = tool.matches[change->iItem];
            ToolSci(tool.left,SCI_SETSEL,match.start,match.end);
            ToolSci(tool.left,SCI_SCROLLCARET);
          }
          return TRUE;
        }
        return FALSE;
      }
      if (tool.updating || (event->hwndFrom != tool.left && event->hwndFrom != tool.right)) return FALSE;
      if (event->code != SCN_MODIFIED) return FALSE;
      tool.dirty = true;
      tool.valid = false;
      if (tool.command == IDM_TOOL_DIFF) {
        ToolSci(tool.left,SCI_MARKERDELETEALL,-1);
        ToolSci(tool.right,SCI_MARKERDELETEALL,-1);
        EnableWindow(GetDlgItem(tool.window,IDU_PREVIOUS),FALSE);
        EnableWindow(GetDlgItem(tool.window,IDU_NEXT),FALSE);
        ToolStatus(tool,IDS_TOOL_CHANGED);
        return FALSE;
      }
      EnableWindow(GetDlgItem(tool.window,IDU_APPLY),FALSE);
      SetTimer(tool.window,1,200,nullptr);
      return FALSE;
    }
    case WM_CLOSE:
      if (tool.dirty && MessageBoxW(tool.window,ToolText(IDS_TOOL_DISCARD).c_str(),ToolNative(tool.window).c_str(),
          MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return TRUE;
      DestroyWindow(tool.window);
      return TRUE;
    case WM_NCDESTROY:
      toolWindows[tool.command-IDM_TOOL_DIFF] = nullptr;
      SetWindowLongPtrW(tool.window,DWLP_USER,0);
      delete &tool;
      return FALSE;
  }
  return FALSE;
}

static INT_PTR CALLBACK ToolProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
  ToolWindow *tool = message == WM_INITDIALOG ? reinterpret_cast<ToolWindow *>(lParam) :
    reinterpret_cast<ToolWindow *>(GetWindowLongPtrW(window,DWLP_USER));
  if (!tool) return FALSE;
  if (message == WM_INITDIALOG) {
    tool->window = window;
    SetWindowLongPtrW(window,DWLP_USER,reinterpret_cast<LONG_PTR>(tool));
  }
  try {
    return ToolDispatch(*tool,message,wParam,lParam);
  } catch (const std::bad_alloc &) {
    EnableWindow(GetDlgItem(window,IDU_APPLY),FALSE);
    WCHAR text[256];
    LoadStringW(g_hInstance,IDS_TOOL_NOMEM,text,COUNTOF(text));
    SetDlgItemTextW(window,IDU_STATUS,text);
    if (message == WM_INITDIALOG) DestroyWindow(window);
    return TRUE;
  }
}

void ToolsShow(HWND owner, HWND editor, int command)
{
  ToolWindow *&existing = toolWindows[command-IDM_TOOL_DIFF];
  if (existing) { ShowWindow(existing->window,SW_RESTORE); SetForegroundWindow(existing->window); return; }
  ToolWindow *tool = new(std::nothrow) ToolWindow;
  if (!tool) { MessageBoxW(owner,ToolText(IDS_TOOL_NOMEM).c_str(),L"notepad2md",MB_OK | MB_ICONINFORMATION); return; }
  tool->owner = owner;
  tool->editor = editor;
  tool->command = command;
  existing = tool;
  const HWND window = CreateThemedDialogParam(g_hInstance,MAKEINTRESOURCEW(IDD_TOOL_DIFF+command-IDM_TOOL_DIFF),owner,ToolProc,reinterpret_cast<LPARAM>(tool));
  if (!window || !existing) { delete existing; existing = nullptr; return; }
  RECT work;
  SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
  const int width = std::min(ToolScale(*tool,command == IDM_TOOL_COMMANDS ? 760 : 1080),(int)(work.right-work.left));
  const int height = std::min(ToolScale(*tool,command == IDM_TOOL_COMMANDS ? 490 : 740),(int)(work.bottom-work.top));
  SetWindowPos(window,nullptr,work.left+((work.right-work.left)-width)/2,work.top+((work.bottom-work.top)-height)/2,width,height,SWP_NOZORDER);
  ShowWindow(window,SW_SHOW);
  SetFocus(command == IDM_TOOL_COMMANDS ? GetDlgItem(window,IDU_SEARCH) : command == IDM_TOOL_REGEX ? GetDlgItem(window,IDU_PATTERN) : tool->left);
}

BOOL ToolsClose(void)
{
  for (int index = 0; index < 4; ++index) {
    if (!toolWindows[index]) continue;
    SendMessageW(toolWindows[index]->window,WM_CLOSE,0,0);
    if (toolWindows[index]) return FALSE;
  }
  return TRUE;
}

BOOL ToolsMessage(MSG *message)
{
  for (ToolWindow *tool : toolWindows) {
    if (!tool || (message->hwnd != tool->window && !IsChild(tool->window,message->hwnd))) continue;
    if (message->message == WM_KEYDOWN) {
      if (message->wParam == VK_ESCAPE) { SendMessageW(tool->window,WM_CLOSE,0,0); return TRUE; }
      if (tool->command == IDM_TOOL_COMMANDS && message->wParam == VK_RETURN) { ToolExecute(*tool); return TRUE; }
      if (tool->command == IDM_TOOL_COMMANDS && message->hwnd == GetDlgItem(tool->window,IDU_SEARCH) &&
          (message->wParam == VK_DOWN || message->wParam == VK_UP) && !tool->filtered.empty()) {
        const int selected = ListView_GetNextItem(tool->grid,-1,LVNI_SELECTED);
        const int target = std::max(0,std::min((int)tool->filtered.size()-1,selected+(message->wParam == VK_DOWN ? 1 : -1)));
        ListView_SetItemState(tool->grid,-1,0,LVIS_SELECTED | LVIS_FOCUSED);
        ListView_SetItemState(tool->grid,target,LVIS_SELECTED | LVIS_FOCUSED,LVIS_SELECTED | LVIS_FOCUSED);
        ListView_EnsureVisible(tool->grid,target,FALSE);
        return TRUE;
      }
      if (tool->command == IDM_TOOL_DIFF && message->wParam == VK_F3) { ToolDifference(*tool,GetKeyState(VK_SHIFT) < 0 ? -1 : 1); return TRUE; }
    }
    if (message->hwnd == tool->left || message->hwnd == tool->right) {
      TranslateMessage(message);
      DispatchMessageW(message);
      return TRUE;
    }
    if (!IsDialogMessageW(tool->window,message)) { TranslateMessage(message); DispatchMessageW(message); }
    return TRUE;
  }
  return FALSE;
}
